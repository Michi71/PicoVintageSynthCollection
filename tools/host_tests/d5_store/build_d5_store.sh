#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
#
# build_d5_store.sh -- host build of the PicoFaceD5 patch memory test: the
# unmodified instrument from SysEx to panel, on a simulated flash and with
# stand-ins for everything that comes from a ROM or a patch dump.
#
# Needs Python 3 and the u8g2 archive from ../ui/build_ui_kit.sh.
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
ROOT="$REPO/instruments/PicoFaceD5"
U8G2="${U8G2_PATH:-$REPO/lib/u8g2/u8g2}/csrc"
LIB="$HERE/../ui/.u8g2_host"
GEN="$HERE/gen"
OUT="$HERE/d5_store_test"

if [ ! -f "$LIB/u8g2.a" ]; then
    echo "u8g2 archive missing - run ../ui/build_ui_kit.sh first" >&2
    exit 1
fi

python3 "$REPO/tools/d5_extract/d5_make_tables.py" --stand-in "$GEN"
python3 "$HERE/make_stand_ins.py" "$GEN"

"${CXX:-c++}" -std=c++17 -O2 -Wall -DD5_HOST_BUILD -DD5_STORE_HOST_TEST -DVEEPROM_HOST_TEST \
    -I"$HERE/stub" -I"$GEN" -I"$ROOT/include" -I"$ROOT/src" -I"$REPO/core/include" \
    -I"$U8G2" -I"$REPO/tools/host_tests/ui" \
    "$HERE/d5_store_test.cpp" \
    "$ROOT/src/D5_Bridge.cpp" \
    "$ROOT/src/D5_Controller.cpp" \
    "$ROOT/src/D5_Midi.cpp" \
    "$ROOT/src/D5_PatchStore.cpp" \
    "$REPO/core/src/veeprom.cpp" \
    "$REPO/core/src/ui/kit.cpp" \
    "$REPO/core/src/ui/display.cpp" \
    "$LIB/u8g2.a" \
    -o "$OUT"
echo "[ok]   $OUT"
