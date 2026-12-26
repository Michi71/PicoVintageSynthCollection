#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""Write a stand-in sample table and patch bank for the PicoFaceD5 store test.

    make_stand_ins.py <outdir>

Both use the headers of the real converters. The sample is one invented cycle,
and the 128 patches (two banks) are counting patterns: no Roland data.
"""
import os
import sys

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../d5_extract")
sys.path.insert(0, TOOLS)
import d5_make_blob  # noqa: E402
import d5_syx_to_patches  # noqa: E402

COUNT = 128


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "d5_pcm_table.h"), "w") as f:
        f.write(d5_make_blob.HEADER.format(
            rate=32000, words=128, count=1,
            rows='    {0, 128, true, 250.0f, "TEST"},'))
    names = ",\n".join(f'    "Built in {i}"' for i in range(COUNT))
    # Every value is small enough for any parameter's range.
    data = ",\n".join(
        "    {" + ",".join(str((i + b) % 3) for b in range(448)) + "}"
        for i in range(COUNT))
    with open(os.path.join(out, "d5_patch_data.h"), "w") as f:
        f.write(d5_syx_to_patches.HEADER.format(
            count=COUNT, source="make_stand_ins.py", names=names, data=data))


if __name__ == "__main__":
    main()
