#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""Keeps ROM images, sample recordings and other third-party data out of git.

    rom_guard.py                      check every file tracked in the checkout
    rom_guard.py --commits REV...     check every file version those commits
                                      add or change (arguments of git log,
                                      e.g. origin/main..HEAD)
    rom_guard.py --self-test          check the rules themselves
    rom_guard.py --hash FILE...       print known_roms.txt lines for local ROMs

--commits looks at each commit, not only at the result: a file that one commit
adds and the next one deletes is still published by the push.

What is reported:

  * anything inside a roms/ directory
  * file types ROMs, recordings, banks, archives and plugins come in
  * any other binary file
  * text that is mostly data: long number tables, hex dumps, base64
  * a file whose checksum is in known_roms.txt, whatever its name

allowed.txt lists the exceptions. A small table typed into a source file is
below the threshold and stays a matter for review.
"""
import argparse
import hashlib
import itertools
import os
import re
import subprocess
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ALLOWED = os.path.join(HERE, "allowed.txt")
KNOWN = os.path.join(HERE, "known_roms.txt")

# Numbers in one text file before it counts as data.
MAX_NUMBERS = 2000

BAD_TYPE = re.compile(
    r"\.(bin|rom|ic\d+|img|hex|uf2|elf|dat|raw|pcm|rdp|syx|mid|midi"
    r"|wav|flac|aiff?|mp3|ogg|m4a|sf2|sf3|sfz"
    r"|zip|7z|rar|gz|bz2|xz|zst|tar|tgz"
    r"|dll|exe|so|dylib|vst|vst3|component)$", re.I)
NUMBER = re.compile(
    rb"0x[0-9a-f]+|\\x[0-9a-f]{2}|(?<![0-9a-z_])(?:[0-9a-f]{2}|\d+)(?![0-9a-z_])",
    re.I)
LONG_RUN = re.compile(rb"[0-9A-Za-z+/]{400,}")
WRAPPED = re.compile(rb"(?:^[ \t\"']*[0-9A-Za-z+/]{56,}={0,2}[\"',; \t\\n]*\r?\n){16,}", re.M)


def git(*args):
    return subprocess.run(("git", "-c", "core.quotePath=off") + args,
                          check=True, stdout=subprocess.PIPE).stdout


def rows(path):
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.split("#", 1)[0].split()
            if line:
                yield line


def load_allowed(path=ALLOWED):
    """path -> set of permitted blob ids; an empty set permits any content."""
    allowed, unpinned = {}, set()
    for row in rows(path):
        ids = allowed.setdefault(row[0], set())
        if len(row) > 1:
            ids.add(row[1])
        else:
            unpinned.add(row[0])
    for name in unpinned:
        allowed[name] = set()
    return allowed


def load_known(path=KNOWN):
    return {(r[0], r[1].lower()): " ".join(r[2:]) for r in rows(path)}


def blob_id(data):
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def reason(path, data, allowed, known):
    """Why this file must not be committed, or None."""
    for kind, digest in (("sha1", hashlib.sha1(data).hexdigest()),
                         ("crc32", "%08x" % zlib.crc32(data))):
        if (kind, digest) in known:
            return "is a known ROM image: " + known[kind, digest]
    if "roms" in path.lower().split("/")[:-1]:
        return "lies in a roms/ directory"
    if path in allowed:
        ids = allowed[path]
        if not ids or blob_id(data) in ids:
            return None
        return "is pinned in allowed.txt and its content changed"
    # Any directory too: a VST3 plugin is a folder.
    for part in path.split("/"):
        if BAD_TYPE.search(part):
            return "has a file type that is not accepted"
    if b"\0" in data:
        return "is a binary file"
    if next(itertools.islice(NUMBER.finditer(data), MAX_NUMBERS, None), None):
        return "holds more than %d numbers" % MAX_NUMBERS
    if LONG_RUN.search(data) or WRAPPED.search(data):
        return "holds encoded data"
    return None


class Blobs:
    """One git cat-file for all files instead of one process each."""

    def __init__(self):
        self.proc = subprocess.Popen(("git", "cat-file", "--batch"),
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def read(self, oid):
        self.proc.stdin.write(oid.encode() + b"\n")
        self.proc.stdin.flush()
        header = self.proc.stdout.readline().split()
        if len(header) != 3 or header[1] != b"blob":
            sys.exit("rom_guard: cannot read object " + oid)
        data = self.proc.stdout.read(int(header[2]))
        self.proc.stdout.read(1)
        return data


def tracked():
    """(where, path, blob id) of every file in the index."""
    for entry in git("ls-files", "-s", "-z").split(b"\0"):
        if entry:
            meta, path = entry.split(b"\t", 1)
            mode, oid, _ = meta.split()
            if mode != b"160000":
                yield "", path.decode("utf-8", "replace"), oid.decode()


def committed(revs):
    """The same for every file version the given commits introduce."""
    out = git("log", "-m", "--raw", "--no-abbrev", "--no-renames", "-z",
              "--diff-filter=AMT", "--format=%x01%H", *revs, "--")
    commit, meta = "", None
    for field in out.split(b"\0"):
        field = field.strip(b"\n")
        if meta is not None:
            _, mode, _, oid, _ = meta.split()
            if mode != b"160000":
                yield commit[:9], field.decode("utf-8", "replace"), oid.decode()
            meta = None
        elif field.startswith(b"\x01"):
            commit = field[1:].decode()
        elif field.startswith(b":"):
            meta = field


def check(files):
    allowed, known = load_allowed(), load_known()
    blobs, seen, bad = Blobs(), set(), 0
    for where, path, oid in files:
        if (path, oid) in seen:
            continue
        seen.add((path, oid))
        why = reason(path, blobs.read(oid), allowed, known)
        if why:
            bad += 1
            print("rom_guard: %s%s %s" % (where + ": " if where else "", path, why))
    if bad:
        print("rom_guard: %d file version(s) refused. Do not push them; see "
              "tools/rom_guard/README.md." % bad)
        return 1
    print("rom_guard: %d file version(s) checked, nothing to report" % len(seen))
    return 0


def self_test():
    ok = b"int main() { return 0; }\n"
    table = b"const int16_t t[] = {\n" + b" -12, 345, 0x1f,\n" * 1000 + b"};\n"
    dump = b"".join(b"%04x: " % (i * 16) + b"a0 b1 0c 7f " * 4 + b"\n" for i in range(300))
    base64 = (b"QUJD" * 19 + b"\n") * 40
    fake = b"not a ROM, only a checksum to find"
    known = {("sha1", hashlib.sha1(fake).hexdigest()): "test entry",
             ("crc32", "%08x" % zlib.crc32(ok + ok)): "test entry"}
    allowed = {"a/samples.h": {blob_id(table)}, "a/free.h": set()}
    refused = [
        ("instruments/X/roms/readme.txt", ok), ("ROMS/a.c", ok),
        ("IC36.BIN", ok), ("a/dump.ic30", ok), ("bank.syx", ok), ("a.WAV", ok),
        ("a/plug.vst3/Contents/info.txt", ok), ("a/blob", b"\0\1\2"),
        ("a/table.h", table), ("a/dump.txt", dump), ("a/enc.py", base64),
        ("a/enc2.py", b"x = '" + b"ab12" * 200 + b"'\n"),
        ("a/renamed.txt", fake), ("a/renamed2.txt", ok + ok),
        ("a/free.h", fake), ("a/samples.h", table + b"\n"),
    ]
    accepted = [("a/main.c", ok), ("a/samples.h", table), ("a/free.h", table),
                ("docs/roms.md", ok), ("tools/bin/x.py", ok)]
    failed = [p for p, d in refused if not reason(p, d, allowed, known)]
    failed += [p for p, d in accepted if reason(p, d, allowed, known)]
    for path in failed:
        print("rom_guard self-test: wrong verdict for " + path)
    if not failed:
        print("rom_guard self-test: %d cases passed" % (len(refused) + len(accepted)))
    return 1 if failed else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--commits", nargs=argparse.REMAINDER, metavar="REV")
    mode.add_argument("--self-test", action="store_true")
    mode.add_argument("--hash", nargs="+", metavar="FILE")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    if args.hash:
        for name in args.hash:
            with open(name, "rb") as f:
                print("sha1 %s %s" % (hashlib.sha1(f.read()).hexdigest(),
                                      os.path.basename(name)))
        return 0
    if args.commits is not None:
        if not args.commits:
            ap.error("--commits needs a revision range")
        return check(committed(args.commits))
    return check(tracked())


if __name__ == "__main__":
    sys.exit(main())
