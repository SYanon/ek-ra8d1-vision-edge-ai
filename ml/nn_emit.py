"""Writes a model as C source for the engine in common/nn."""
import os

OPS = ['CONV', 'CONV_1X1', 'DEPTHWISE', 'AVG_POOL', 'MAX_POOL', 'DENSE']


def _array(f, ctype, name, values, per_line=16):
    f.write('static const %s %s[%d] =\n{\n' % (ctype, name, len(values)))
    for i in range(0, len(values), per_line):
        f.write('    ' + ', '.join(str(v) for v in values[i:i + per_line]) + ',\n')
    f.write('};\n\n')


def folded_bias(layer):
    """bias + in_offset * sum(weights) per output channel.

    sum((x + offset) * w) equals sum(x * w) + offset * sum(w). For layers without padding the second term is
    a constant, so it can be added to the bias once, here. The Helium kernel then multiplies raw int8 values.
    """
    n = len(layer['weights']) // layer['out_c']
    w = layer['weights']
    return [layer['bias'][oc] + layer['in_offset'] * sum(w[oc * n:(oc + 1) * n]) for oc in range(layer['out_c'])]


def macs(layer):
    """Multiply-accumulate operations of one layer (taps that fall into the padding included)."""
    outputs = layer['out_h'] * layer['out_w'] * layer['out_c']
    if layer['op'] == 'DEPTHWISE':
        return outputs * layer['kernel_h'] * layer['kernel_w']
    if layer['op'] in ('CONV', 'CONV_1X1', 'DENSE'):
        return outputs * layer['kernel_h'] * layer['kernel_w'] * layer['in_c']
    return 0


def arena_bytes(layers):
    """The engine alternates between two buffers, each as large as the largest layer output."""
    largest = max(l['out_h'] * l['out_w'] * l['out_c'] for l in layers)
    return 2 * ((largest + 15) // 16 * 16)


def write_model(out_dir, name, layers, info, tests, source_note, defines=None):
    """name: C identifier part, info: dict with scales and zero points, tests: list of (label, input, output)."""
    upper = name.upper()
    params = 0
    with open(os.path.join(out_dir, 'model_%s.c' % name), 'w') as f:
        f.write('/*\n * model_%s.c - GENERATED FILE, do not edit\n *\n' % name)
        for line in source_note:
            f.write((' * %s' % line).rstrip() + '\n')
        f.write(' */\n#include "model_%s.h"\n\n' % name)

        for i, l in enumerate(layers):
            if l['op'] in ('AVG_POOL', 'MAX_POOL'):
                continue
            _array(f, 'int8_t', 'w%d' % i, l['weights'], 20)
            _array(f, 'int32_t', 'b%d' % i, l['bias'], 8)
            if l['op'] in ('CONV_1X1', 'DENSE'):
                _array(f, 'int32_t', 'f%d' % i, folded_bias(l), 8)
                params += 4 * l['out_c']
            _array(f, 'int32_t', 'm%d' % i, l['multiplier'], 8)
            _array(f, 'int8_t', 's%d' % i, l['shift'], 20)
            params += len(l['weights']) + 9 * l['out_c']

        f.write('static const nn_layer_t layers[%d] =\n{\n' % len(layers))
        for i, l in enumerate(layers):
            pooling = l['op'] in ('AVG_POOL', 'MAX_POOL')
            folded = l['op'] in ('CONV_1X1', 'DENSE')
            f.write('    {\n')
            f.write('        .op = NN_OP_%s,\n' % l['op'])
            f.write('        .kernel_h = %d, .kernel_w = %d, .stride_h = %d, .stride_w = %d, .pad_top = %d, .pad_left = %d,\n'
                    % (l['kernel_h'], l['kernel_w'], l['stride_h'], l['stride_w'], l['pad_top'], l['pad_left']))
            f.write('        .act_min = %d, .act_max = %d,\n' % (l['act_min'], l['act_max']))
            f.write('        .in_h = %d, .in_w = %d, .in_c = %d, .out_h = %d, .out_w = %d, .out_c = %d,\n'
                    % (l['in_h'], l['in_w'], l['in_c'], l['out_h'], l['out_w'], l['out_c']))
            f.write('        .in_offset = %d, .out_offset = %d,\n' % (l['in_offset'], l['out_offset']))
            if not pooling:
                f.write('        .weights = w%d, .bias = b%d, .bias_folded = %s, .multiplier = m%d, .shift = s%d,\n'
                        % (i, i, ('f%d' % i) if folded else '0', i, i))
            f.write('    },\n')
        f.write('};\n\n')

        last = layers[-1]
        f.write('const nn_model_t g_model_%s =\n{\n' % name)
        f.write('    .name = "%s",\n' % info['title'])
        f.write('    .layers = layers,\n    .layer_count = %d,\n' % len(layers))
        f.write('    .in_h = %d, .in_w = %d, .in_c = %d,\n' % (info['in_h'], info['in_w'], info['in_c']))
        f.write('    .out_count = %d,\n' % (last['out_h'] * last['out_w'] * last['out_c']))
        f.write('    .in_scale = %sf, .in_zero = %d,\n' % (repr(float(info['in_scale'])), info['in_zero']))
        f.write('    .out_scale = %sf, .out_zero = %d,\n' % (repr(float(info['out_scale'])), info['out_zero']))
        f.write('    .arena_bytes = %dU,\n' % arena_bytes(layers))
        f.write('    .param_bytes = %dU,\n' % params)
        f.write('    .macs = %dU,\n' % sum(macs(l) for l in layers))
        f.write('};\n\n')

        in_count = info['in_h'] * info['in_w'] * info['in_c']
        out_count = last['out_h'] * last['out_w'] * last['out_c']
        f.write('/* Test inputs: %s */\n' % ', '.join(t[0] for t in tests))
        f.write('const int8_t g_model_%s_test_input[MODEL_%s_TESTS][%d] =\n{\n' % (name, upper, in_count))
        for label, x, _ in tests:
            f.write('    {   /* %s */\n' % label)
            for i in range(0, len(x), 24):
                f.write('        ' + ', '.join(str(v) for v in x[i:i + 24]) + ',\n')
            f.write('    },\n')
        f.write('};\n\n')
        f.write('/* The outputs the integer arithmetic must produce for them, bit for bit. */\n')
        f.write('const int8_t g_model_%s_test_output[MODEL_%s_TESTS][%d] =\n{\n' % (name, upper, out_count))
        for label, _, y in tests:
            f.write('    {' + ', '.join(str(v) for v in y) + '},   /* %s */\n' % label)
        f.write('};\n')

    with open(os.path.join(out_dir, 'model_%s.h' % name), 'w') as f:
        guard = 'MODEL_%s_H' % upper
        f.write('/*\n * model_%s.h - GENERATED FILE, do not edit\n *\n' % name)
        for line in source_note:
            f.write((' * %s' % line).rstrip() + '\n')
        f.write(' */\n#ifndef %s\n#define %s\n\n#include "nn/nn.h"\n\n' % (guard, guard))
        f.write('#define MODEL_%s_TESTS          (%d)\n' % (upper, len(tests)))
        f.write('#define MODEL_%s_ARENA_BYTES    (%d)\n' % (upper, arena_bytes(layers)))
        f.write('#define MODEL_%s_LAYERS         (%d)\n' % (upper, len(layers)))
        for key, value in (defines or {}).items():
            f.write('#define MODEL_%s_%s    (%s)\n' % (upper, key, value))
        f.write('\n')
        f.write('extern const nn_model_t g_model_%s;\n' % name)
        f.write('extern const int8_t     g_model_%s_test_input[MODEL_%s_TESTS][%d];\n' % (name, upper, in_count))
        f.write('extern const int8_t     g_model_%s_test_output[MODEL_%s_TESTS][%d];\n\n#endif\n' % (name, upper, out_count))
    return params


def print_summary(layers):
    print('%-3s %-10s %-12s %-12s %-6s %-7s %10s' % ('#', 'type', 'input', 'output', 'kernel', 'stride', 'MACs'))
    for i, l in enumerate(layers):
        print('%-3d %-10s %-12s %-12s %-6s %-7s %10d' % (
            i, l['op'], '%dx%dx%d' % (l['in_h'], l['in_w'], l['in_c']),
            '%dx%dx%d' % (l['out_h'], l['out_w'], l['out_c']), '%dx%d' % (l['kernel_h'], l['kernel_w']),
            '%dx%d' % (l['stride_h'], l['stride_w']), macs(l)))
    print('total %d MACs, working memory %d bytes' % (sum(macs(l) for l in layers), arena_bytes(layers)))
