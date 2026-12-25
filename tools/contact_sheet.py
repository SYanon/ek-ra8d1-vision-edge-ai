#!/usr/bin/env python3
"""Puts several PPM screenshots of the host simulator side by side into one PNG.

Usage:
    python3 tools/contact_sheet.py <out.png> <in1.ppm> <in2.ppm> ...

Python standard library only. The README pictures are made with it.
"""
import struct
import sys
import zlib

GAP = 12                    # pixels between two screens
GAP_COLOR = bytes([255, 255, 255])


def read_ppm(path):
    data = open(path, "rb").read()
    fields, pos = [], 0
    while len(fields) < 4:
        end = pos
        while data[end] not in b" \n\r\t":
            end += 1
        fields.append(data[pos:end])
        pos = end + 1
    if fields[0] != b"P6" or fields[3] != b"255":
        sys.exit("not a binary 8 bit PPM file: " + path)
    return int(fields[1]), int(fields[2]), data[pos:]


def chunk(kind, payload):
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    tiles = [read_ppm(path) for path in argv[2:]]
    width = sum(t[0] for t in tiles) + GAP * (len(tiles) - 1)
    height = max(t[1] for t in tiles)
    raw = bytearray()
    for y in range(height):
        raw.append(0)                                   # PNG filter type "none" for this row
        for i, (w, h, rgb) in enumerate(tiles):
            raw += rgb[y * w * 3:(y + 1) * w * 3] if y < h else GAP_COLOR * w
            if i < len(tiles) - 1:
                raw += GAP_COLOR * GAP
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))
    with open(argv[1], "wb") as f:
        f.write(png)
    print("%s: %d x %d, %d bytes" % (argv[1], width, height, len(png)))


if __name__ == "__main__":
    main(sys.argv)
