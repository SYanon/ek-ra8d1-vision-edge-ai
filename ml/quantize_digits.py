#!/usr/bin/env python3
"""Turns the float digit network from mnist_train into an 8 bit model for the engine in common/nn.

    python3 ml/quantize_digits.py FLOAT_MODEL MNIST_FOLDER OUT_DIR [--int8-accuracy PERCENT]

The optional number is the accuracy of the finished 8 bit model as ml/eval_digits.c measures it. It is only
stored in the header, so that the firmware can show it next to the accuracy of the float model.

This is post-training quantisation in the scheme TensorFlow Lite uses:

  activations  8 bit, real = (q - zero) * scale. After a ReLU the range is 0 .. max, so zero = -128 and
               scale = max / 255, with max measured by the trainer on real pictures.
  weights      8 bit, one scale per output channel, symmetric (zero = 0): scale = largest |weight| / 127.
  bias         32 bit, scale = input scale * weight scale, so that it adds directly to the sum of products.
  rescaling    the factor input scale * weight scale / output scale turns the 32 bit sum into the 8 bit
               output. It is stored as a 31 bit integer multiplier and a shift (nn_reference.py).

Ten pictures of the MNIST test set (one per digit) are stored with the model together with the outputs the
integer arithmetic must give. The firmware checks itself against them at start-up.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nn_emit                  # noqa: E402
import nn_reference as ref      # noqa: E402


def read_float_model(path):
    with open(path) as f:
        tokens = f.read().split()
    pos = [2]                                           # skip "digits-float-model 1"

    def take(count=1):
        values = tokens[pos[0]:pos[0] + count]
        pos[0] += count
        return values

    layers = []
    for _ in range(3):
        kind = take()[0]
        if kind == 'conv':
            out_c, kh, kw, in_c = (int(v) for v in take(4))
        else:
            out_c, in_c = (int(v) for v in take(2))
            kh = kw = 1
        weights = [float(v) for v in take(out_c * kh * kw * in_c)]
        bias = [float(v) for v in take(out_c)]
        layers.append({'kind': kind, 'out_c': out_c, 'kh': kh, 'kw': kw, 'in_c': in_c,
                       'weights': weights, 'bias': bias})
    assert take()[0] == 'ranges'
    ranges = [float(v) for v in take(4)]
    assert take()[0] == 'accuracy'
    return layers, ranges, float(take()[0])


def quantize_layer(fl, in_scale, out_scale):
    """Weights, bias and rescaling factors of one layer as integers."""
    per = len(fl['weights']) // fl['out_c']
    weights, bias, multiplier, shift = [], [], [], []
    for oc in range(fl['out_c']):
        w = fl['weights'][oc * per:(oc + 1) * per]
        w_scale = max(max(abs(v) for v in w), 1e-9) / 127.0
        weights += [max(-127, min(127, int(math.floor(v / w_scale + 0.5)))) for v in w]
        bias.append(int(math.floor(fl['bias'][oc] / (in_scale * w_scale) + 0.5)))
        m, s = ref.quantize_multiplier(in_scale * w_scale / out_scale)
        multiplier.append(m)
        shift.append(s)
    return {'weights': weights, 'bias': bias, 'multiplier': multiplier, 'shift': shift}


def conv_layer(fl, in_size, in_scale, in_zero, out_scale, out_zero):
    out_size = in_size - fl['kh'] + 1
    layer = {'op': 'CONV', 'in_h': in_size, 'in_w': in_size, 'in_c': fl['in_c'],
             'out_h': out_size, 'out_w': out_size, 'out_c': fl['out_c'],
             'kernel_h': fl['kh'], 'kernel_w': fl['kw'], 'stride_h': 1, 'stride_w': 1, 'pad_top': 0, 'pad_left': 0,
             'in_offset': -in_zero, 'out_offset': out_zero, 'act_min': out_zero, 'act_max': 127}   # ReLU
    layer.update(quantize_layer(fl, in_scale, out_scale))
    return layer


def pool_layer(in_size, channels):
    return {'op': 'MAX_POOL', 'in_h': in_size, 'in_w': in_size, 'in_c': channels,
            'out_h': in_size // 2, 'out_w': in_size // 2, 'out_c': channels,
            'kernel_h': 2, 'kernel_w': 2, 'stride_h': 2, 'stride_w': 2, 'pad_top': 0, 'pad_left': 0,
            'in_offset': 0, 'out_offset': 0, 'act_min': -128, 'act_max': 127}


def main(argv):
    int8_accuracy = 0.0
    if '--int8-accuracy' in argv:
        at = argv.index('--int8-accuracy')
        int8_accuracy = float(argv[at + 1])
        argv = argv[:at] + argv[at + 2:]
    if len(argv) != 4:
        print(__doc__)
        return 2
    floats, (a1_max, a2_max, logit_min, logit_max), accuracy = read_float_model(argv[1])

    in_scale, in_zero = 1.0 / 255.0, -128                # pixel 0..255 is real 0..1, q = pixel - 128
    s1, s2 = a1_max / 255.0, a2_max / 255.0
    logit_min, logit_max = min(logit_min, 0.0), max(logit_max, 0.0)
    s3 = (logit_max - logit_min) / 255.0
    z3 = max(-128, min(127, int(math.floor(-128 - logit_min / s3 + 0.5))))

    layers = [conv_layer(floats[0], 28, in_scale, in_zero, s1, -128), pool_layer(26, floats[0]['out_c']),
              conv_layer(floats[1], 13, s1, -128, s2, -128), pool_layer(11, floats[1]['out_c'])]
    dense = {'op': 'DENSE', 'in_h': 1, 'in_w': 1, 'in_c': floats[2]['in_c'], 'out_h': 1, 'out_w': 1,
             'out_c': floats[2]['out_c'], 'kernel_h': 1, 'kernel_w': 1, 'stride_h': 1, 'stride_w': 1,
             'pad_top': 0, 'pad_left': 0, 'in_offset': 128, 'out_offset': z3, 'act_min': -128, 'act_max': 127}
    dense.update(quantize_layer(floats[2], s2, s3))
    layers.append(dense)
    nn_emit.print_summary(layers)

    # One picture per digit from the test set: the first 0, the first 1, ...
    with open(os.path.join(argv[2], 't10k-images-idx3-ubyte'), 'rb') as f:
        images = f.read()[16:]
    with open(os.path.join(argv[2], 't10k-labels-idx1-ubyte'), 'rb') as f:
        labels = f.read()[8:]
    tests, right = [], 0
    for digit in range(10):
        n = labels.index(digit)
        x = [p - 128 for p in images[n * 784:(n + 1) * 784]]
        y = ref.run(layers, x)
        right += (y.index(max(y)) == digit)
        tests.append(('digit %d (test picture %d)' % (digit, n), x, y))
        print('digit %d -> %s' % (digit, y))
    print('%d of 10 stored pictures recognised' % right)

    info = {'title': 'digit CNN 12-24-10, 28x28 gray', 'in_h': 28, 'in_w': 28, 'in_c': 1,
            'in_scale': in_scale, 'in_zero': in_zero, 'out_scale': s3, 'out_zero': z3}
    note = ['Digit recogniser trained on MNIST by ml/mnist_train.c (float test accuracy %.2f %%),' % accuracy,
            'quantised to 8 bit by ml/quantize_digits.py for the engine in common/nn.',
            '',
            'The weights were trained on the MNIST database of handwritten digits by Yann LeCun,',
            'Corinna Cortes and Christopher J. C. Burges, and the ten stored test inputs are pictures',
            'from its test set. See LICENSES/NOTICE.md.']
    params = nn_emit.write_model(argv[3], 'digits', layers, info, tests, note,
                                 {'FLOAT_ACCURACY_X100': int(round(accuracy * 100)),
                                  'INT8_ACCURACY_X100': int(round(int8_accuracy * 100))})
    print('wrote model_digits.c and .h to %s: %d bytes of parameters' % (argv[3], params))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
