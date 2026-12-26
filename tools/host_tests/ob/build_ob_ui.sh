#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
#
# build_ob_ui.sh -- host build of the PicoFaceOB panel test: the unmodified
# instrument behind picoface::Instrument, from encoder and CC to the parameter
# set, with its screens rendered to PBM.
#
# Needs the u8g2 archive from ../ui/build_ui_kit.sh.
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
ROOT="$REPO/instruments/PicoFaceOB"
U8G2="${U8G2_PATH:-$REPO/lib/u8g2/u8g2}/csrc"
LIB="$HERE/../ui/.u8g2_host"
OUT="$HERE/ob_ui_test"

if [ ! -f "$LIB/u8g2.a" ]; then
    echo "u8g2 archive missing - run ../ui/build_ui_kit.sh first" >&2
    exit 1
fi

"${CXX:-c++}" -std=c++17 -O2 -Wall \
    -I"$HERE/stub" -I"$ROOT/include" -I"$REPO/core/include" \
    -I"$U8G2" -I"$REPO/tools/host_tests/ui" \
    "$HERE/ob_ui_test.cpp" \
    "$ROOT/src/OB_Instrument.cpp" \
    "$ROOT/src/OB_Engine.cpp" \
    "$ROOT/src/OB_Ui.cpp" \
    "$ROOT/src/OB_Vary.cpp" \
    "$REPO/core/src/ui/kit.cpp" \
    "$REPO/core/src/ui/display.cpp" \
    "$REPO/core/src/ui/list_view.cpp" \
    "$LIB/u8g2.a" \
    -o "$OUT"
echo "[ok]   $OUT"
