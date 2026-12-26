#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
# build_d5.sh -- host build of the PicoFaceD5 engine checks.
# Pins the PCM pitch law, the TVF base cutoff and the pulse width; no ROM, no audio device.
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
ROOT="$REPO/instruments/PicoFaceD5"
CXX="${CXX:-c++}"
# The D-50's parameter tables come from a ROM; these tests use stand-ins.
python3 "$REPO/tools/d5_extract/d5_make_tables.py" --stand-in "$HERE/gen"
for t in pcm_pitch tvf_cutoff pulse_width; do
    OUT="$HERE/${t}_host_test"
    "$CXX" -std=c++17 -O2 -Wall -DD5_HOST_BUILD -I"$ROOT/include" -I"$REPO/core/include" -I"$HERE/gen" \
        "$HERE/${t}_host_test.cpp" -o "$OUT"
    echo "[ok]   $OUT"
    "$OUT"
done
