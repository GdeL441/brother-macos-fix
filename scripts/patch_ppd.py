#!/usr/bin/env python3
"""
patch_ppd.py

Generates a patched Brother MFC-295CN Fast PPD (plain and .gz) from an
existing installed Brother MFC-295CN PPD without redistributing Brother's
copyrighted PPD in this repository.

Usage:
    patch_ppd.py <input_ppd_or_gz> <output_ppd> <output_ppd_gz>
"""

import gzip
import os
import sys


def read_ppd(path: str) -> str:
    if path.endswith(".gz"):
        with gzip.open(path, "rt", encoding="latin1") as f:
            return f.read()
    with open(path, "r", encoding="latin1") as f:
        return f.read()


def patch_ppd(text: str) -> str:
    replacements = [
        ('*PCFileName: "MFC295CN.PPD"', '*PCFileName: "MFC295F.PPD"'),
        ('*ModelName: "Brother MFC-295CN"', '*ModelName: "Brother MFC-295CN Fast"'),
        ('*ShortNickName: "MFC-295CN"', '*ShortNickName: "MFC-295CN Fast"'),
        ('*NickName: "Brother MFC-295CN CUPS"', '*NickName: "Brother MFC-295CN Fast CUPS"'),
        (
            '*cupsFilter: "application/vnd.cups-raster 0 /Library/Printers/Brother/Filter/rastertobrother145.bundle/Contents/MacOS/rastertobrother145"',
            '*cupsFilter: "application/vnd.cups-raster 0 /Library/Printers/Brother/Filter/rastertobrother145-fast.bundle/Contents/MacOS/rastertobrother145-fast"',
        ),
        ("*DefaultOutputOrder: Reverse", "*DefaultOutputOrder: Normal"),
    ]
    for old, new in replacements:
        text = text.replace(old, new)

    drop_prefixes = (
        '*cupsFilter: "application/vnd.cups-command ',
        '*cupsCommands: ',
        '*APDialogExtension: "/Library/Printers/Brother/PDEs/BRSendFax.bundle"',
        "*cupsUIConstraints HagakiAtena1200x2400dpi:",
        "*cupsUIConstraints HagakiAtena1200x6000dpi:",
        "*cupsUIConstraints HagakiUra150x150dpi:",
        "*cupsUIConstraints HagakiUra300x300dpi:",
        "*cupsUIConstraints HagakiUra600x600dpi:",
        "*cupsUIResolver HagakiAtena1200x2400dpi:",
        "*cupsUIResolver HagakiAtena1200x6000dpi:",
        "*cupsUIResolver HagakiUra150x150dpi:",
        "*cupsUIResolver HagakiUra300x300dpi:",
        "*cupsUIResolver HagakiUra600x600dpi:",
    )

    out_lines = []
    for line in text.splitlines(keepends=True):
        if line.startswith(drop_prefixes):
            continue
        out_lines.append(line)

    return "".join(out_lines)


def main() -> int:
    if len(sys.argv) != 4:
        print(f"Usage: {sys.argv[0]} <input_ppd_or_gz> <output_ppd> <output_ppd_gz>", file=sys.stderr)
        return 2

    in_path, out_ppd, out_gz = sys.argv[1], sys.argv[2], sys.argv[3]
    if not os.path.exists(in_path):
        print(f"ERROR: Base Brother PPD not found at: {in_path}", file=sys.stderr)
        print("Install Brother_PrinterDrivers_Inkjet09_1_5_0.dmg first, or pass ORIG_PPD=/path/to/ppd.", file=sys.stderr)
        return 1

    patched = patch_ppd(read_ppd(in_path))

    os.makedirs(os.path.dirname(os.path.abspath(out_ppd)), exist_ok=True)
    with open(out_ppd, "w", encoding="latin1") as f:
        f.write(patched)

    os.makedirs(os.path.dirname(os.path.abspath(out_gz)), exist_ok=True)
    with gzip.open(out_gz, "wt", encoding="latin1") as f:
        f.write(patched)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
