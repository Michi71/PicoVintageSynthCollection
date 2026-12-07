#!/usr/bin/env python3
"""Reverb calibration: PicoFaceJV's engine against Nuked-SC55.

    python3 -I tools/jv_extract/jv_reverb_cal.py --emu <nuked_hl> \
        --engine <jv_engine_test> --roms <romdir> --work <dir> [options]

<nuked_hl> comes from build_nuked_hl.sh, <jv_engine_test> from
tools/host_tests/jv_engine_test. For every patch x reverb type x time the
same patch bytes are rendered four times -- emulator and engine, reverb level
127 and 0 -- with every tone's reverb send at 127 and the chorus off. Both
renderers are deterministic, so 127 minus 0 is the reverb's output and
nothing else (it starts 4 ms after the note on the emulator).

Measured on that difference:
  gain   reverb energy over the dry render's energy, dB
  rt60   Schroeder backward integral, line fit from -5 to -25 dB (T20 x 3)
Both are independent of the two renderers' output scaling.

Prints the comparison, then the JV_REVERB_TIME_MS / JV_REVERB_LEVEL rows that
would close it; --apply writes them into jv_calibration.h. The rows scale the CURRENT tables by the measured ratio, so
the network's own departures from its target are carried along; run it again
after applying them to see what is left.
"""
import argparse
import concurrent.futures as cf
import math
import os
import re
import subprocess
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
TYPES = ["ROOM1", "ROOM2", "STAGE1", "STAGE2", "HALL1", "HALL2"]
BANK_OFF = (0x008CE0, 0x010CE0, 0x018CE0)


def load(fn):
    w = wave.open(fn)
    sr = w.getframerate()
    x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(float)
    return x[0::2], x[1::2], sr


def rt60(mono, sr):
    e = mono ** 2
    edc = np.cumsum(e[::-1])[::-1]
    if edc[0] <= 0:
        return math.nan
    db = 10 * np.log10(edc / edc[0] + 1e-30)
    i5 = np.argmax(db <= -5)
    i25 = np.argmax(db <= -25)
    if i25 <= i5 or db[i25] > -25:
        return math.nan
    t = np.arange(i5, i25) / sr
    slope = np.polyfit(t, db[i5:i25], 1)[0]
    return -60.0 / slope if slope < 0 else math.nan


def measure(wet, dry):
    l1, r1, sr = load(wet)
    l0, r0, _ = load(dry)
    n = min(len(l1), len(l0))
    rl, rr = l1[:n] - l0[:n], r1[:n] - r0[:n]
    rev = 0.5 * (rl + rr)
    d = 0.5 * (l0[:n] + r0[:n])
    gain = 10 * math.log10((rev ** 2).sum() / max((d ** 2).sum(), 1e-30) + 1e-30)
    return gain, rt60(rev, sr) * 1000.0


def patch_byte12(roms, bank, idx):
    with open(os.path.join(roms, "jv880_rom2.bin"), "rb") as f:
        rom = f.read()
    return rom[BANK_OFF[bank] + idx * 362 + 12]


def render(args, who, bank, idx, mods, tail, out):
    if os.path.exists(out):
        return out
    if who == "emu":
        env = dict(os.environ, HL_NVRAM=os.path.join(args.roms, "jv880_nvram.bin"),
                   HL_ROM2=os.path.join(args.roms, "jv880_rom2.bin"),
                   HL_BANK=str(bank), HL_PATCH=str(idx), HL_NOTE=str(args.note),
                   HL_VEL="100", HL_HOLD=str(args.hold), HL_TAIL=str(tail),
                   HL_BOOT=str(args.boot), HL_SET=",".join(mods), HL_OUT=out)
        subprocess.run([args.emu, "-jv880"], env=env, cwd=os.path.dirname(args.emu),
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    else:
        cmd = [args.engine, args.roms, str(bank), str(idx), str(args.note), "100", out,
               "--hold", str(args.hold), "--tail", str(tail)]
        for m in mods:
            cmd += ["--set", m]
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    return out


def current_tables():
    text = open(os.path.join(HERE, "jv_calibration.h")).read()

    def table(name):
        body = re.search(name + r"\[6\]\[[^\]]+\] = \{(.*?)\};", text, re.S).group(1)
        return [[float(v) for v in re.findall(r"([\d.]+)f", row)]
                for row in re.findall(r"\{([^{}]*)\}", body)]
    pts = re.search(r"JV_REVERB_TIME_POINTS\[[^\]]+\] = \{([^}]*)\}", text).group(1)
    return ([int(v) for v in re.findall(r"\d+", pts)],
            table("JV_REVERB_TIME_MS"), table("JV_REVERB_LEVEL"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--emu", required=True)
    ap.add_argument("--engine", required=True)
    ap.add_argument("--roms", required=True)
    ap.add_argument("--work", required=True)
    # Short-release patches, so the measured decay is the reverb's and not the
    # note's: E.Organ 1, Jazz Organ 1, Clav 1, Brass Sect 2, Square Lead, SAW Lead.
    ap.add_argument("--patches", default="1:27,1:29,1:16,2:30,2:53,0:21",
                    help="bank:index list")
    ap.add_argument("--times", default=None,
                    help="reverb time values (default: the table's own points)")
    ap.add_argument("--note", type=int, default=60)
    ap.add_argument("--hold", type=float, default=0.1)
    ap.add_argument("--boot", type=float, default=8.0)
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--apply", action="store_true",
                    help="write the suggested rows into jv_calibration.h")
    args = ap.parse_args()
    args.emu = os.path.abspath(args.emu)
    args.roms = os.path.abspath(args.roms)
    os.makedirs(args.work, exist_ok=True)

    patches = [tuple(int(v) for v in p.split(":")) for p in args.patches.split(",")]
    pts, rt_tab, lvl_tab = current_tables()
    times = [int(t) for t in args.times.split(",")] if args.times else pts
    jobs, cells = [], {}
    with cf.ThreadPoolExecutor(args.jobs) as ex:
        for bank, idx in patches:
            base12 = patch_byte12(args.roms, bank, idx) & 0xF8
            for ty in range(6):
                for tm in times:
                    tail = 9.0 if tm >= 96 else 5.0
                    sends = [f"{t}:82:127" for t in range(4)]
                    common = [f"-1:16:0", f"-1:12:{base12 | ty}", f"-1:14:{tm}"]
                    key = (bank, idx, ty, tm)
                    for who in ("emu", "eng"):
                        for lvl in (127, 0):
                            out = os.path.join(args.work, f"{who}_b{bank}p{idx}_t{ty}_m{tm}_l{lvl}.wav")
                            jobs.append(ex.submit(render, args, who, bank, idx,
                                                  sends + common + [f"-1:13:{lvl}"], tail, out))
                            cells.setdefault(key, {})[(who, lvl)] = out
        for j in cf.as_completed(jobs):
            j.result()

    res = {}
    print(f"{'type':7s} {'time':>4s}  {'RT60 emu':>9s} {'eng':>7s}  {'gain emu':>9s} {'eng':>7s} {'diff':>6s}")
    for ty in range(6):
        for tm in times:
            ge, gg, re_, rg = [], [], [], []
            for bank, idx in patches:
                c = cells[(bank, idx, ty, tm)]
                g1, r1 = measure(c[("emu", 127)], c[("emu", 0)])
                g2, r2 = measure(c[("eng", 127)], c[("eng", 0)])
                ge.append(g1); gg.append(g2); re_.append(r1); rg.append(r2)
            res[(ty, tm)] = (np.nanmean(re_), np.nanmean(rg), np.mean(ge), np.mean(gg))
            r1, r2, g1, g2 = res[(ty, tm)]
            print(f"{TYPES[ty]:7s} {tm:4d}  {r1:8.0f}ms {r2:6.0f}ms  {g1:8.1f}dB {g2:6.1f}dB {g1 - g2:+6.1f}")

    def interp(row, pts, t):
        return float(np.interp(t, pts, row))

    rt_rows, lvl_rows = [], []
    for ty in range(6):
        rrow, lrow = [], []
        for tm in times:
            r1, r2, g1, g2 = res[(ty, tm)]
            cur = interp(rt_tab[ty], pts, tm)
            rrow.append(cur * r1 / r2 if r2 > 0 and not math.isnan(r1 / r2) else cur)
            lrow.append(interp(lvl_tab[ty], pts, tm) * 10 ** ((g1 - g2) / 20))
        rt_rows.append("    { " + ", ".join(f"{v:7.1f}f" for v in rrow) + " },   // " + TYPES[ty])
        lvl_rows.append("    { " + ", ".join(f"{v:.4f}f" for v in lrow) + " },   // " + TYPES[ty])
    print("\n// JV_REVERB_TIME_MS rows (current x emu/eng):")
    print("\n".join(rt_rows))
    print("\n// JV_REVERB_LEVEL rows (current x 10^(diff/20)):")
    print("\n".join(lvl_rows))

    if args.apply:
        if times != pts:
            raise SystemExit("--apply needs the table's own time points")
        path = os.path.join(HERE, "jv_calibration.h")
        text = open(path).read()
        for name, rows in (("JV_REVERB_TIME_MS", rt_rows), ("JV_REVERB_LEVEL", lvl_rows)):
            pat = re.compile(r"(static const float " + name + r"\[6\]\[[^\]]+\] = \{\n).*?(\};)", re.S)
            text, n = pat.subn(lambda m: m.group(1) + "\n".join(rows) + "\n" + m.group(2), text)
            if n != 1:
                raise SystemExit(f"{name} not found once in {path}")
        open(path, "w").write(text)
        print(f"\napplied to {path}")


if __name__ == "__main__":
    main()
