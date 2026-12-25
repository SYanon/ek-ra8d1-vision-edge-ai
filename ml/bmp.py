"""Reads an uncompressed BMP picture as gray values, in plain Python."""
import struct


def read_gray(path):
    """Returns (width, height, pixels): pixels is a list of 0..255 values, top row first."""
    with open(path, 'rb') as f:
        d = f.read()
    if d[0:2] != b'BM':
        raise ValueError('%s is not a BMP file' % path)
    data_offset = struct.unpack_from('<I', d, 10)[0]
    header_size, width, height = struct.unpack_from('<Iii', d, 14)
    bits, compression = struct.unpack_from('<HI', d, 28)
    if compression != 0 or bits not in (8, 24, 32):
        raise ValueError('%s: only uncompressed 8, 24 or 32 bit BMP files are supported' % path)
    bottom_up = height > 0
    height = abs(height)
    step = bits // 8
    row_bytes = (width * step + 3) // 4 * 4            # rows are padded to a multiple of four bytes
    palette = d[14 + header_size:data_offset]
    pixels = []
    for y in range(height):
        row = (height - 1 - y) if bottom_up else y
        start = data_offset + row * row_bytes
        for x in range(width):
            p = start + x * step
            if bits == 8:
                b, g, r = palette[d[p] * 4], palette[d[p] * 4 + 1], palette[d[p] * 4 + 2]
            else:
                b, g, r = d[p], d[p + 1], d[p + 2]
            # ITU-R 601 luma, the weights most image libraries use for "convert to gray"
            pixels.append(r if (r == g == b) else (r * 299 + g * 587 + b * 114 + 500) // 1000)
    return width, height, pixels
