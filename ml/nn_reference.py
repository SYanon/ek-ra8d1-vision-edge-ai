"""Integer reference implementation of the layer arithmetic, in plain Python.

It follows the TensorFlow Lite reference kernels (double rounding mode) step
by step and is the specification for common/nn/nn.c. The converters use it to compute the
expected outputs that are stored next to a model, and the firmware checks
itself against those numbers at start-up.

Images and feature maps are flat lists in row, column, channel order.
"""
import math
import struct
from operator import mul

INT32_MIN = -(1 << 31)
INT32_MAX = (1 << 31) - 1


def as_float32(x):
    """Rounds a Python float (double) to the nearest 32 bit float."""
    return struct.unpack('<f', struct.pack('<f', x))[0]


def quantize_multiplier(real):
    """Splits a positive real factor into a 31 bit mantissa and a power of two.

    real = mantissa / 2^31 * 2^shift with mantissa in [2^30, 2^31).
    Same result as QuantizeMultiplier() in TensorFlow Lite.
    """
    if real == 0.0:
        return 0, 0
    fraction, shift = math.frexp(real)                 # real = fraction * 2^shift, 0.5 <= fraction < 1
    mantissa = int(math.floor(fraction * (1 << 31) + 0.5))
    if mantissa == (1 << 31):
        mantissa //= 2
        shift += 1
    if shift < -31:
        return 0, 0
    return mantissa, shift


def requantize(acc, multiplier, shift):
    """acc * multiplier / 2^31 * 2^shift, with the two rounding steps of TensorFlow Lite's double rounding.

    Step 1 rounds to nearest with ties going up (-1.5 becomes -1), step 2 with ties going away from zero.
    """
    left = shift if shift > 0 else 0
    right = -shift if shift < 0 else 0
    x = acc * (1 << left)

    # Saturating rounding doubling high multiply: round(x * multiplier / 2^31). The nudge looks like "ties
    # away from zero", but the truncating division brings a negative tie back up.
    if x == INT32_MIN and multiplier == INT32_MIN:
        high = INT32_MAX
    else:
        product = x * multiplier
        nudge = (1 << 30) if product >= 0 else (1 - (1 << 30))
        total = product + nudge
        high = total // (1 << 31) if total >= 0 else -((-total) // (1 << 31))      # C division truncates

    # Rounding divide by a power of two, ties away from zero.
    if right == 0:
        return high
    mask = (1 << right) - 1
    remainder = high & mask
    threshold = (mask >> 1) + (1 if high < 0 else 0)
    return (high >> right) + (1 if remainder > threshold else 0)


def _finish(acc, layer, channel):
    value = requantize(acc, layer['multiplier'][channel], layer['shift'][channel]) + layer['out_offset']
    return min(max(value, layer['act_min']), layer['act_max'])


def conv(layer, x):
    """Convolution, weights [out_c][kh][kw][in_c]. Also used for 1x1 and dense layers."""
    in_h, in_w, in_c = layer['in_h'], layer['in_w'], layer['in_c']
    out_h, out_w, out_c = layer['out_h'], layer['out_w'], layer['out_c']
    kh, kw = layer['kernel_h'], layer['kernel_w']
    row = kw * in_c
    xo = [v + layer['in_offset'] for v in x]
    w = layer['weights']
    # weight rows: rows[oc][ky] = the kw * in_c weights of one kernel row
    rows = [[w[(oc * kh + ky) * row:(oc * kh + ky + 1) * row] for ky in range(kh)] for oc in range(out_c)]
    bias = layer['bias']
    out = []
    for oy in range(out_h):
        y0 = oy * layer['stride_h'] - layer['pad_top']
        ky0, ky1 = max(0, -y0), min(kh, in_h - y0)
        for ox in range(out_w):
            x0 = ox * layer['stride_w'] - layer['pad_left']
            kx0, kx1 = max(0, -x0), min(kw, in_w - x0)
            # the part of each input row that lies under the kernel (taps outside the image are skipped)
            segments = [xo[((y0 + ky) * in_w + x0 + kx0) * in_c:((y0 + ky) * in_w + x0 + kx1) * in_c]
                        for ky in range(ky0, ky1)]
            for oc in range(out_c):
                acc = bias[oc]
                wr = rows[oc]
                for i, ky in enumerate(range(ky0, ky1)):
                    acc += sum(map(mul, segments[i], wr[ky][kx0 * in_c:kx1 * in_c]))
                out.append(_finish(acc, layer, oc))
    return out


def depthwise(layer, x):
    """Depthwise convolution with depth multiplier 1, weights [kh][kw][channels]."""
    in_h, in_w, c = layer['in_h'], layer['in_w'], layer['in_c']
    kh, kw = layer['kernel_h'], layer['kernel_w']
    xo = [v + layer['in_offset'] for v in x]
    w = layer['weights']
    taps = [[w[(ky * kw + kx) * c:(ky * kw + kx + 1) * c] for kx in range(kw)] for ky in range(kh)]
    out = []
    for oy in range(layer['out_h']):
        y0 = oy * layer['stride_h'] - layer['pad_top']
        for ox in range(layer['out_w']):
            x0 = ox * layer['stride_w'] - layer['pad_left']
            acc = list(layer['bias'])
            for ky in range(max(0, -y0), min(kh, in_h - y0)):
                for kx in range(max(0, -x0), min(kw, in_w - x0)):
                    pos = ((y0 + ky) * in_w + x0 + kx) * c
                    acc = [a + p * q for a, p, q in zip(acc, xo[pos:pos + c], taps[ky][kx])]
            out.extend(_finish(acc[ch], layer, ch) for ch in range(c))
    return out


def pool(layer, x, average):
    in_h, in_w, c = layer['in_h'], layer['in_w'], layer['in_c']
    kh, kw = layer['kernel_h'], layer['kernel_w']
    out = []
    for oy in range(layer['out_h']):
        y0 = oy * layer['stride_h'] - layer['pad_top']
        for ox in range(layer['out_w']):
            x0 = ox * layer['stride_w'] - layer['pad_left']
            cells = [((y0 + ky) * in_w + x0 + kx) * c
                     for ky in range(max(0, -y0), min(kh, in_h - y0))
                     for kx in range(max(0, -x0), min(kw, in_w - x0))]
            for ch in range(c):
                values = [x[p + ch] for p in cells]
                if average:
                    total, count = sum(values), len(values)
                    # round to nearest, ties away from zero (C division truncates toward zero)
                    v = (total + count // 2) // count if total > 0 else -((-total + count // 2) // count)
                else:
                    v = max(values)
                out.append(min(max(v, layer['act_min']), layer['act_max']))
    return out


def run(layers, x, keep=None):
    """Runs all layers. If keep is a list, the output of every layer is appended to it."""
    for layer in layers:
        op = layer['op']
        if op in ('CONV', 'CONV_1X1', 'DENSE'):
            x = conv(layer, x)
        elif op == 'DEPTHWISE':
            x = depthwise(layer, x)
        elif op == 'AVG_POOL':
            x = pool(layer, x, True)
        elif op == 'MAX_POOL':
            x = pool(layer, x, False)
        else:
            raise ValueError('unknown layer type %s' % op)
        if keep is not None:
            keep.append(x)
    return x
