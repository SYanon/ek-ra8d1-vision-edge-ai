#!/usr/bin/env python3
"""Converts an int8 TensorFlow Lite CNN into C tables for the engine in common/nn.

    python3 ml/convert_tflite.py MODEL.tflite NAME OUT_DIR [--title TEXT] [--notice TEXT ...]
                                 [--test LABEL=PICTURE.bmp ...] [--test-int8 LABEL=PICTURE.bmp ...]

Supported: a straight chain of CONV_2D, DEPTHWISE_CONV_2D (depth multiplier 1, or one input channel), AVERAGE_POOL_2D, MAX_POOL_2D
and FULLY_CONNECTED layers, all int8 with per channel weights. RESHAPE is dropped (the data does not change)
and a final SOFTMAX is left to the application, which gets the values in front of it (the logits).

For every test picture the script runs the model with the Python reference in nn_reference.py and stores
input and expected output in the generated file. The firmware repeats these runs at start-up.

  --test       an ordinary gray picture. Model input = pixel - 128.
  --test-int8  a picture whose bytes already are the int8 model input. The two pictures that come with the
               TensorFlow Lite Micro person detection example are of this kind (the example copies them into
               the input tensor unchanged), which is why they look odd in an image viewer.
  --notice     one more line for the comment at the top of the generated files, for example the origin and
               the licence of the model. May be given several times.
  --dump       folder that receives the output of every layer for every test picture, for comparisons.

Needs only Python 3, no packages.
"""
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bmp                      # noqa: E402
import nn_emit                  # noqa: E402
import nn_reference as ref      # noqa: E402
import tflite_reader as tfl     # noqa: E402


def activation_range(activation, scale, zero):
    """Clamp limits of a fused activation in the int8 domain (CalculateActivationRangeQuantized in TFLite)."""
    def q(real):
        return zero + int(ref.math.floor(real / scale + 0.5))
    low, high = -128, 127
    if activation == tfl.ACT_RELU:
        low = max(low, q(0.0))
    elif activation == tfl.ACT_RELU6:
        low, high = max(low, q(0.0)), min(high, q(6.0))
    elif activation == tfl.ACT_RELU_N1_TO_1:
        low, high = max(low, q(-1.0)), min(high, q(1.0))
    return low, high


def padding(pad_mode, in_size, kernel, stride):
    """Output size and the padding in front, as TensorFlow defines SAME and VALID."""
    if pad_mode == tfl.PADDING_SAME:
        out = (in_size + stride - 1) // stride
        total = max((out - 1) * stride + kernel - in_size, 0)
        return out, total // 2
    return (in_size - kernel) // stride + 1, 0


def int8_list(data):
    return [b - 256 if b > 127 else b for b in data]


def int32_list(data):
    return list(ref.struct.unpack('<%di' % (len(data) // 4), data))


def build_layers(model):
    tensors = model['tensors']
    current = model['inputs'][0]
    shape = tensors[current]['shape']                   # [1, h, w, c]
    h, w, c = shape[1], shape[2], shape[3]
    layers = []
    softmax = False

    for op in model['operators']:
        if softmax:
            raise ValueError('operators after SOFTMAX are not supported')
        if op['inputs'][0] != current:
            raise ValueError('the model is not a straight chain of layers')
        t_in, t_out = tensors[current], tensors[op['outputs'][0]]
        code = op['code']

        if code == tfl.OP_RESHAPE:
            pass                                        # same bytes, new shape
        elif code == tfl.OP_SOFTMAX:
            softmax = True
        elif code in (tfl.OP_CONV_2D, tfl.OP_DEPTHWISE_CONV_2D, tfl.OP_FULLY_CONNECTED):
            t_w = tensors[op['inputs'][1]]
            has_bias = len(op['inputs']) > 2 and op['inputs'][2] >= 0
            if t_in['type'] != tfl.TYPE_INT8 or t_w['type'] != tfl.TYPE_INT8 or t_out['type'] != tfl.TYPE_INT8:
                raise ValueError('only int8 models are supported')
            in_scale, in_zero = t_in['scale'][0], t_in['zero_point'][0]
            out_scale, out_zero = t_out['scale'][0], t_out['zero_point'][0]
            layer = {'in_offset': -in_zero, 'out_offset': out_zero, 'weights': int8_list(t_w['data'])}
            layer['act_min'], layer['act_max'] = activation_range(op['activation'], out_scale, out_zero)

            if code == tfl.OP_FULLY_CONNECTED:
                out_c, in_n = t_w['shape']
                if in_n != h * w * c:
                    raise ValueError('FULLY_CONNECTED input size does not match')
                layer.update(op='DENSE', in_h=1, in_w=1, in_c=in_n, out_h=1, out_w=1, out_c=out_c,
                             kernel_h=1, kernel_w=1, stride_h=1, stride_w=1, pad_top=0, pad_left=0)
            else:
                if op['dilation_w'] != 1 or op['dilation_h'] != 1:
                    raise ValueError('dilated convolutions are not supported')
                if code == tfl.OP_CONV_2D:
                    out_c, kh, kw, in_c = t_w['shape']
                    one = (kh == 1 and kw == 1 and op['stride_h'] == 1 and op['stride_w'] == 1)
                    kind = 'CONV_1X1' if one else 'CONV'
                else:
                    _, kh, kw, out_c = t_w['shape']
                    in_c = c
                    if c == 1 and op['depth_multiplier'] == out_c:
                        # One input channel spread over several outputs is an ordinary convolution with
                        # in_c = 1. Only the weight order differs: [kh][kw][out_c] becomes [out_c][kh][kw][1].
                        # The person detection model starts with such a layer.
                        dw = layer['weights']
                        layer['weights'] = [dw[tap * out_c + oc] for oc in range(out_c) for tap in range(kh * kw)]
                        kind = 'CONV'
                    elif op['depth_multiplier'] == 1 and out_c == c:
                        kind = 'DEPTHWISE'
                    else:
                        raise ValueError('depth multiplier %d with %d input channels is not supported'
                                         % (op['depth_multiplier'], c))
                if in_c != c:
                    raise ValueError('channel count does not match')
                out_h, pad_top = padding(op['padding'], h, kh, op['stride_h'])
                out_w, pad_left = padding(op['padding'], w, kw, op['stride_w'])
                layer.update(op=kind, in_h=h, in_w=w, in_c=c, out_h=out_h, out_w=out_w, out_c=out_c,
                             kernel_h=kh, kernel_w=kw, stride_h=op['stride_h'], stride_w=op['stride_w'],
                             pad_top=pad_top, pad_left=pad_left)

            n = layer['out_c']
            layer['bias'] = int32_list(tensors[op['inputs'][2]]['data']) if has_bias else [0] * n
            if any(z != 0 for z in t_w['zero_point']):
                raise ValueError('weights with a zero point are not supported')
            scales = t_w['scale'] if len(t_w['scale']) == n else [t_w['scale'][0]] * n
            layer['multiplier'], layer['shift'] = [], []
            for s in scales:
                if code == tfl.OP_FULLY_CONNECTED:
                    # TensorFlow Lite multiplies these two as 32 bit floats for dense layers
                    real = ref.as_float32(in_scale * s) / out_scale
                else:
                    real = in_scale * s / out_scale
                m, sh = ref.quantize_multiplier(real)
                layer['multiplier'].append(m)
                layer['shift'].append(sh)
            layers.append(layer)
            h, w, c = layer['out_h'], layer['out_w'], layer['out_c']
        elif code in (tfl.OP_AVERAGE_POOL_2D, tfl.OP_MAX_POOL_2D):
            out_h, pad_top = padding(op['padding'], h, op['filter_h'], op['stride_h'])
            out_w, pad_left = padding(op['padding'], w, op['filter_w'], op['stride_w'])
            low, high = activation_range(op['activation'], t_out['scale'][0], t_out['zero_point'][0])
            layers.append({'op': 'AVG_POOL' if code == tfl.OP_AVERAGE_POOL_2D else 'MAX_POOL',
                           'in_h': h, 'in_w': w, 'in_c': c, 'out_h': out_h, 'out_w': out_w, 'out_c': c,
                           'kernel_h': op['filter_h'], 'kernel_w': op['filter_w'],
                           'stride_h': op['stride_h'], 'stride_w': op['stride_w'],
                           'pad_top': pad_top, 'pad_left': pad_left, 'in_offset': 0, 'out_offset': 0,
                           'act_min': low, 'act_max': high})
            h, w = out_h, out_w
        else:
            raise ValueError('%s is not supported' % op['name'])

        if not softmax:
            last_tensor = op['outputs'][0]
        current = op['outputs'][0]

    t_first, t_last = tensors[model['inputs'][0]], tensors[last_tensor]
    info = {'in_h': shape[1], 'in_w': shape[2], 'in_c': shape[3],
            'in_scale': t_first['scale'][0], 'in_zero': t_first['zero_point'][0],
            'out_scale': t_last['scale'][0], 'out_zero': t_last['zero_point'][0], 'softmax': softmax}
    return layers, info


def main(argv):
    if len(argv) < 4:
        print(__doc__)
        return 2
    path, name, out_dir = argv[1], argv[2], argv[3]
    title, tests, dump, notices = name, [], None, []
    i = 4
    while i < len(argv):
        if argv[i] == '--title':
            title = argv[i + 1]
        elif argv[i] == '--notice':
            notices.append(argv[i + 1])
        elif argv[i] in ('--test', '--test-int8'):
            tests.append(argv[i + 1].split('=', 1) + [argv[i] == '--test-int8'])
        elif argv[i] == '--dump':
            dump = argv[i + 1]
        else:
            print('unknown option %s' % argv[i])
            return 2
        i += 2

    model = tfl.load(path)
    layers, info = build_layers(model)
    info['title'] = title
    nn_emit.print_summary(layers)
    print('input scale %g zero %d, output scale %g zero %d%s' % (
        info['in_scale'], info['in_zero'], info['out_scale'], info['out_zero'],
        ', SOFTMAX left to the application' if info['softmax'] else ''))

    vectors = []
    for label, picture, is_int8 in tests:
        width, height, pixels = bmp.read_gray(picture)
        if (height, width, 1) != (info['in_h'], info['in_w'], info['in_c']):
            raise ValueError('%s is %dx%d, the model wants %dx%d gray' % (picture, width, height, info['in_w'],
                                                                         info['in_h']))
        if is_int8:
            x = [p - 256 if p > 127 else p for p in pixels]
        else:
            # The model was trained on pixels scaled to -1 .. +1. With its input scale of 1/127.5 and zero
            # point -1 that is simply q = pixel - 128.
            x = [p - 128 for p in pixels]
        keep = []
        y = ref.run(layers, x, keep)
        print('test %-12s -> %s' % (label, y))
        vectors.append((label, x, y))
        if dump:
            os.makedirs(dump, exist_ok=True)
            for n, values in enumerate(keep):
                with open(os.path.join(dump, '%s_layer_%02d.bin' % (label, n)), 'wb') as f:
                    f.write(bytes((v + 256) % 256 for v in values))

    note = ['Model: %s (%d bytes)' % (os.path.basename(path), model['file_bytes']),
            'Converted by ml/convert_tflite.py for the engine in common/nn.']
    if notices:
        note += [''] + notices
    params = nn_emit.write_model(out_dir, name, layers, info, vectors, note)
    print('wrote model_%s.c and .h to %s: %d layers, %d bytes of parameters' % (name, out_dir, len(layers), params))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
