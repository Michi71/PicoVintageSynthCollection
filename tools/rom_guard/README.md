# rom_guard: no ROMs, recordings or other third-party data in git

`rom_guard.py` refuses files that must not enter the repository. Python 3 and
git are all it needs.

```bash
git config core.hooksPath tools/rom_guard/hooks    # once per clone
```

With that, every `git push` checks the commits it is about to publish. This is
the check that matters most: CI runs only after a push, when the data is
already public. (`core.hooksPath` replaces `.git/hooks`; move hooks of your own
over.)

| Where | What is checked |
|---|---|
| `hooks/pre-push` | every commit that is not on the remote yet |
| CI, job `ROM guard` | all tracked files, and each commit of the pull request or push; no firmware is built or released until it passes |
| `tools/host_tests/run_all.sh` | the rules themselves and all tracked files |

It looks for `roms/` directories, the file types ROMs, banks, recordings,
archives and plugins come in, any other binary file, long number tables, hex
dumps and base64, and the checksums in `known_roms.txt`.

**What it does not find:** a small table typed into a source file, data
scrambled on purpose, and a changed ROM image under a harmless name if it
passes for text. The question in the pull request template stays.

## When it refuses something

- **It is a ROM, a recording or somebody else's data:** take it out of the
  commit that added it, not only out of the next one. A deletion on top still
  publishes the file.
- **It is ours, or its licence allows it:** add it to `allowed.txt` with its
  blob id (`git hash-object <file>`) in the same pull request, and say there
  where it comes from.

## Adding checksums

`rom_guard.py --hash <files>` prints lines for `known_roms.txt` from local ROM
files. Only the checksum goes into the repository. The list holds the
MT-32 / CM-32L and D-50 images so far.
