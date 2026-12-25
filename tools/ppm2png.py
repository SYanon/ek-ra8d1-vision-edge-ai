#!/usr/bin/env python3
"""Converts the PPM screenshots of the host simulator to PNG (Python standard library only).

Usage:
    python3 tools/ppm2png.py <in.ppm> <out.png> [scale divisor, default 1]
"""
import struct
import sys
import zlib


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


def shrink(w, h, rgb, div):
    """Box filter by an integer factor."""
    ow, oh = w // div, h // div
    out = bytearray(ow * oh * 3)
    for y in range(oh):
        for x in range(ow):
            acc = [0, 0, 0]
            for j in range(div):
                base = ((y * div + j) * w + x * div) * 3
                for i in range(div):
                    acc[0] += rgb[base + i * 3]
                    acc[1] += rgb[base + i * 3 + 1]
                    acc[2] += rgb[base + i * 3 + 2]
            o = (y * ow + x) * 3
            n = div * div
            out[o:o + 3] = bytes((acc[0] // n, acc[1] // n, acc[2] // n))
    return ow, oh, bytes(out)


def write_png(path, w, h, rgb):
    def chunk(kind, payload):
        body = kind + payload
        return struct.pack(">I", len(payload)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    rows = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    w, h, rgb = read_ppm(sys.argv[1])
    div = int(sys.argv[3]) if len(sys.argv) == 4 else 1
    if div > 1:
        w, h, rgb = shrink(w, h, rgb, div)
    write_png(sys.argv[2], w, h, rgb)


if __name__ == "__main__":
    main()
