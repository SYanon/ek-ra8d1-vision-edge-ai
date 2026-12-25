#!/usr/bin/env python3
"""Converts three sizes of the Spleen bitmap font (BDF files) into C arrays.

Usage:
    python3 tools/gen_fonts.py <path to a clone of https://github.com/fcambus/spleen>

Output:
    common/gfx/font_data.c   glyphs for the printable ASCII range 32..126

Spleen is Copyright (c) 2018-2026 Frederic Cambus, BSD 2-Clause licence
(LICENSES/BSD-2-Clause-Spleen.txt).
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIRST, LAST = 32, 126
SIZES = [("8x16", "gfx_font_small"), ("12x24", "gfx_font_medium"), ("16x32", "gfx_font_large")]


def parse_bdf(path):
    """Returns (cell width, cell height, {code: [row bit strings]})."""
    glyphs = {}
    fbb = None
    code = bbx = rows = None
    for line in open(path, encoding="latin-1"):
        parts = line.split()
        if not parts:
            continue
        key = parts[0]
        if key == "FONTBOUNDINGBOX":
            fbb = [int(v) for v in parts[1:5]]
        elif key == "ENCODING":
            code = int(parts[1])
        elif key == "BBX":
            bbx = [int(v) for v in parts[1:5]]
        elif key == "BITMAP":
            rows = []
        elif key == "ENDCHAR":
            if FIRST <= code <= LAST:
                glyphs[code] = place(rows, bbx, fbb)
            code = bbx = rows = None
        elif rows is not None:
            rows.append(parts[0])
    return fbb[0], fbb[1], glyphs


def place(rows, bbx, fbb):
    """Puts a glyph bitmap into the full character cell."""
    cell_w, cell_h, cell_x, cell_y = fbb
    w, h, x_off, y_off = bbx
    cell = [["0"] * cell_w for _ in range(cell_h)]
    top = (cell_h + cell_y) - (h + y_off)          # rows between the cell top and the glyph top
    left = x_off - cell_x
    for r, hexrow in enumerate(rows):
        bits = bin(int(hexrow, 16))[2:].zfill(len(hexrow) * 4)
        for c in range(w):
            if bits[c] == "1" and 0 <= top + r < cell_h and 0 <= left + c < cell_w:
                cell[top + r][left + c] = "1"
    return ["".join(row) for row in cell]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    src = sys.argv[1]
    out = ["/*",
           " * GENERATED FILE, DO NOT EDIT. Regenerate with tools/gen_fonts.py.",
           " *",
           " * Glyphs of the Spleen bitmap font, https://github.com/fcambus/spleen",
           " * Copyright (c) 2018-2026, Frederic Cambus. BSD 2-Clause licence,",
           " * see LICENSES/BSD-2-Clause-Spleen.txt",
           " *",
           " * One glyph is height rows of ((width + 7) / 8) bytes, most significant bit on the left.",
           " */",
           '#include "gfx/gfx.h"',
           ""]
    for size, name in SIZES:
        w, h, glyphs = parse_bdf(os.path.join(src, "spleen-%s.bdf" % size))
        missing = [c for c in range(FIRST, LAST + 1) if c not in glyphs]
        if missing:
            sys.exit("font %s lacks characters %s" % (size, missing))
        row_bytes = (w + 7) // 8
        out.append("static const uint8_t s_%s_bits[] =" % name)
        out.append("{")
        for code in range(FIRST, LAST + 1):
            data = []
            for row in glyphs[code]:
                padded = row.ljust(row_bytes * 8, "0")
                data += [int(padded[i:i + 8], 2) for i in range(0, len(padded), 8)]
            label = chr(code) if code not in (ord("\\"), ord("*"), ord("/")) else "0x%02X" % code
            out.append("    /* '%s' */" % label)
            for i in range(0, len(data), 16):
                out.append("    " + " ".join("0x%02X," % b for b in data[i:i + 16]))
        out.append("};")
        out.append("")
        out.append("const gfx_font_t %s =" % name)
        out.append("{")
        out.append("    .bits      = s_%s_bits," % name)
        out.append("    .width     = %d," % w)
        out.append("    .height    = %d," % h)
        out.append("    .row_bytes = %d," % row_bytes)
        out.append("    .first     = %d," % FIRST)
        out.append("    .count     = %d," % (LAST - FIRST + 1))
        out.append("};")
        out.append("")
        print("%s: %d x %d, %d glyphs" % (name, w, h, LAST - FIRST + 1))
    path = os.path.join(ROOT, "common", "gfx", "font_data.c")
    open(path, "w", newline="\n").write("\n".join(out))


if __name__ == "__main__":
    main()
