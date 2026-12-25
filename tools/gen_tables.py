#!/usr/bin/env python3
"""Copies the LCD and camera register tables out of the Renesas example
projects into two C headers, so that no value is ever typed by hand.

Usage:
    python3 tools/gen_tables.py <path to ra-fsp-examples/example_projects/ek_ra8d1>

Sources (FSP examples v6.3.0, BSD-3-Clause, Renesas Electronics):
    mipi_dsi/mipi_dsi_ek_ra8d1_ep/e2studio/src/mipi_dsi_ep.c   table g_lcd_init_focuslcd
    ceu/ceu_ek_ra8d1_ep/e2studio/src/ov3640.c                  tables g_ov3640_*

Outputs:
    common/board/lcd_init_table.h
    common/board/ov3640_tables.h
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

NOTICE = """/*
 * GENERATED FILE, DO NOT EDIT. Regenerate with tools/gen_tables.py.
 *
 * The values in this file are copied from
 *   %s
 * of the Renesas FSP example projects (tag v6.3.0.example.1).
 *
 * Copyright (c) 2023 - 2024 Renesas Electronics Corporation and/or its affiliates
 * SPDX-License-Identifier: BSD-3-Clause
 * The licence text is in LICENSES/BSD-3-Clause-Renesas.txt
 */
"""


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def array_body(text, name):
    """Returns the initialiser text of the array `name`."""
    m = re.search(r"\b%s\s*\[\s*\]\s*=\s*\{" % re.escape(name), text)
    if not m:
        sys.exit("array %s not found" % name)
    depth, i = 1, m.end()
    while depth:
        c = text[i]
        depth += (c == "{") - (c == "}")
        i += 1
    return text[m.end():i - 1]


def drop_conditional(body, macro):
    """Removes '#if (macro) ... #endif' blocks and returns (body, removed text)."""
    removed = []

    def repl(m):
        removed.append(m.group(1))
        return ""

    body = re.sub(r"#if\s*\(?\s*%s\s*\)?(.*?)#endif" % re.escape(macro), repl, body, flags=re.S)
    return body, "".join(removed)


def gen_lcd(examples):
    rel = "mipi_dsi/mipi_dsi_ek_ra8d1_ep/e2studio/src/mipi_dsi_ep.c"
    text = strip_comments(open(os.path.join(examples, rel), encoding="utf-8", errors="replace").read())
    body = array_body(text, "g_lcd_init_focuslcd")
    entry = re.compile(r"\{\s*(\w+)\s*,\s*\{([^}]*)\}\s*,\s*(\w+)\s*,\s*([^}]*?)\}")
    kinds = {
        "MIPI_DSI_CMD_ID_DCS_SHORT_WRITE_0_PARAM": "LCD_STEP_DCS_SHORT_0",
        "MIPI_DSI_CMD_ID_DCS_SHORT_WRITE_1_PARAM": "LCD_STEP_DCS_SHORT_1",
        "MIPI_DSI_CMD_ID_DCS_LONG_WRITE": "LCD_STEP_DCS_LONG",
        "MIPI_DSI_DISPLAY_CONFIG_DATA_DELAY_FLAG": "LCD_STEP_DELAY_MS",
        "MIPI_DSI_DISPLAY_CONFIG_DATA_END_OF_TABLE": "LCD_STEP_END",
    }
    rows = []
    for size, data, cmd, flags in entry.findall(body):
        if cmd not in kinds:
            sys.exit("unknown LCD command id %s" % cmd)
        size = int(size, 0)
        data = [int(x, 0) for x in re.findall(r"0[xX][0-9A-Fa-f]+|\b\d+\b", data)]
        kind = kinds[cmd]
        if kind in ("LCD_STEP_DELAY_MS", "LCD_STEP_END"):
            data = []
        else:
            if "MIPI_DSI_CMD_FLAG_LOW_POWER" not in flags:
                sys.exit("LCD command without the low power flag: the driver code assumes it")
            if size > 6 or len(data) < size:
                sys.exit("unexpected LCD command size %d" % size)
            data = data[:size]
        rows.append((kind, size, data))
    if not rows or rows[-1][0] != "LCD_STEP_END":
        sys.exit("LCD table does not end with the end marker")
    if sum(1 for r in rows if r[0] == "LCD_STEP_END") != 1:
        sys.exit("LCD table has more than one end marker")

    out = [NOTICE % rel]
    out.append("/* ILI9806E set-up for the 4.5 inch 480 x 854 panel of the EK-RA8D1 kit.")
    out.append(" * Renesas adapted it from sample code of the panel maker FocusLCD (E45RA-MW276-C).")
    out.append(" * Each row is {kind, length or delay in ms, payload}. */")
    for kind, size, data in rows:
        payload = ", ".join("0x%02X" % b for b in data) if data else "0x00"
        out.append("    {%-20s, %3d, {%s}}," % (kind, size, payload))
    path = os.path.join(ROOT, "common", "board", "lcd_init_table.h")
    open(path, "w", newline="\n").write("\n".join(out) + "\n")
    cmds = sum(1 for r in rows if r[0].startswith("LCD_STEP_DCS"))
    print("lcd_init_table.h: %d rows (%d commands, %d delays)" %
          (len(rows), cmds, sum(1 for r in rows if r[0] == "LCD_STEP_DELAY_MS")))


def reg_pairs(body):
    return [(int(a, 16), int(b, 16)) for a, b in
            re.findall(r"\{\s*0[xX]([0-9A-Fa-f]+)\s*,\s*0[xX]([0-9A-Fa-f]+)\s*\}", body)]


def gen_camera(examples):
    rel = "ceu/ceu_ek_ra8d1_ep/e2studio/src/ov3640.c"
    text = strip_comments(open(os.path.join(examples, rel), encoding="utf-8", errors="replace").read())

    fmt_body, pattern_body = drop_conditional(array_body(text, "g_ov3640_fmt_yuv422"), "OV3640_TEST_PATTERN")
    tables = [
        ("s_ov3640_fmt_yuv422", "YCbCr 4:2:2 output format and image tuning", reg_pairs(fmt_body)),
        ("s_ov3640_qxga", "full resolution timing, written before the VGA table as in the example",
         reg_pairs(array_body(text, "g_ov3640_qxga"))),
        ("s_ov3640_vga", "640 x 480 output window and scaling", reg_pairs(array_body(text, "g_ov3640_vga"))),
        ("s_ov3640_test_pattern", "switches the built-in colour bar generator on", reg_pairs(pattern_body)),
    ]
    for name, _, regs in tables:
        if not regs:
            sys.exit("camera table %s is empty" % name)

    # One line of the colour bar image as captured by Renesas (32 bit words, little endian in memory).
    words = [int(w, 16) for w in re.findall(r"0[xX]([0-9A-Fa-f]{8})", array_body(text, "g_ov3640_vga_color_one_line"))]
    line = bytearray()
    for w in words:
        line += w.to_bytes(4, "little")
    if len(line) != 640 * 2:
        sys.exit("colour bar line has %d bytes, expected 1280" % len(line))
    bars = []
    for i in range(8):
        x = i * 80 + 40                       # centre of the bar, an even pixel
        cb, y0, cr, y1 = line[2 * x:2 * x + 4]
        if y0 != y1:
            sys.exit("colour bar %d is not flat at its centre" % i)
        bars.append((y0, cb, cr))

    out = [NOTICE % rel]
    out.append("/* OV3640 register settings. Each row is {16 bit register address, value}. */")
    for name, what, regs in tables:
        out.append("")
        out.append("/* %s (%d registers) */" % (what, len(regs)))
        out.append("static const ov3640_reg_t %s[] =" % name)
        out.append("{")
        for i in range(0, len(regs), 4):
            out.append("    " + " ".join("{0x%04X, 0x%02X}," % r for r in regs[i:i + 4]))
        out.append("};")
    out.append("")
    out.append("/* Colour of the eight test pattern bars from left to right as {Y, Cb, Cr},")
    out.append(" * sampled at the centre of each 80 pixel wide bar of the line Renesas captured. */")
    out.append("static const uint8_t s_ov3640_bar_ycbcr[8][3] =")
    out.append("{")
    for y, cb, cr in bars:
        out.append("    {%3d, %3d, %3d}," % (y, cb, cr))
    out.append("};")
    path = os.path.join(ROOT, "common", "board", "ov3640_tables.h")
    open(path, "w", newline="\n").write("\n".join(out) + "\n")
    print("ov3640_tables.h: " + ", ".join("%s %d" % (n, len(r)) for n, _, r in tables))
    print("colour bars (Y, Cb, Cr): " + " ".join(str(b) for b in bars))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    examples = sys.argv[1]
    gen_lcd(examples)
    gen_camera(examples)


if __name__ == "__main__":
    main()
