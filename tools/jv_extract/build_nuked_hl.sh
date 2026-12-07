#!/usr/bin/env bash
# build_nuked_hl.sh -- build an offline JV-880 renderer on Nuked-SC55.
#
#   tools/jv_extract/build_nuked_hl.sh <Nuked-SC55 checkout> <romdir> [builddir]
#
# Like build_fx_taps.sh, this generates a patched COPY of one emulator file --
# here src/mcu.cpp, with the SDL start-up and run loop swapped for
# nuked_hl_harness.inc -- into the build directory and compiles that. Nothing of
# Nuked-SC55 is checked into this repository.
#
# <romdir> needs jv880_rom1.bin, jv880_rom2.bin, jv880_waverom1.bin and
# jv880_waverom2.bin; they are linked next to the binary, which is where Nuked
# looks for them. Needs SDL2 headers and library (lcd.cpp still links them).
# Prints the path of the binary; run it with -jv880 and the HL_* environment
# described in nuked_hl_harness.inc.
set -euo pipefail

NUKED=${1:?usage: build_nuked_hl.sh <Nuked-SC55 checkout> <romdir> [builddir]}
ROMS=${2:?usage: build_nuked_hl.sh <Nuked-SC55 checkout> <romdir> [builddir]}
OUT=${3:-$(mktemp -d)}
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$NUKED/src"

mkdir -p "$OUT"
python3 -I - "$SRC/mcu.cpp" "$HERE/nuked_hl_harness.inc" "$OUT/mcu_hl.cpp" <<'EOF'
import sys
src, inc, out = sys.argv[1:4]
text = open(src).read()
# Drop SDL/audio/MIDI/LCD start-up; keep ROM loading and the MCU/PCM resets.
start = text.index("    if (SDL_Init(SDL_INIT_AUDIO")
end = text.index("    MCU_Init();", start)
text = text[:start] + "    if (!hl_prepare(argc, argv)) return 1;\n" + text[end:]
# Replace the real-time run and the teardown with the offline render.
run = text.index("    if (resetType != ResetType::NONE) MIDI_Reset(resetType);")
ret = text.index("    return 0;\n}", run)
text = text[:run] + "    return hl_run(argc, argv);\n" + text[ret:]
main = text.index("int main(int argc, char *argv[])")
text = text[:main] + open(inc).read() + "\n" + text[main:]
open(out, "w").write(text)
EOF

SDL_CFLAGS=$(pkg-config --cflags sdl2 2>/dev/null || sdl2-config --cflags)
SDL_LIBS=$(pkg-config --libs sdl2 2>/dev/null || sdl2-config --libs)
SOURCES=()
for f in "$SRC"/*.cpp "$SRC"/utils/*.cpp; do
    case "$(basename "$f")" in mcu.cpp|midi_*.cpp) ;; *) SOURCES+=("$f") ;; esac
done
# shellcheck disable=SC2086
c++ -O2 -std=c++17 -w -I"$SRC" -I"$SRC/utils" -I"$NUKED/3rdparty/Utf8Main" $SDL_CFLAGS \
    -o "$OUT/nuked_hl" "$OUT/mcu_hl.cpp" "${SOURCES[@]}" $SDL_LIBS

for f in jv880_rom1.bin jv880_rom2.bin jv880_waverom1.bin jv880_waverom2.bin; do
    ln -sf "$(cd "$ROMS" && pwd)/$f" "$OUT/$f"
done
echo "$OUT/nuked_hl"
