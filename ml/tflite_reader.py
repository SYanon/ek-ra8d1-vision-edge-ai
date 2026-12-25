"""Minimal reader for TensorFlow Lite model files, in plain Python.

A .tflite file is a FlatBuffers binary. This module reads just the tables a
small int8 CNN needs, straight from the bytes, so that no extra package is
required. Field numbers follow schema.fbs of TensorFlow Lite.

FlatBuffers in three sentences: a table starts with a signed 32 bit offset
back to its vtable. The vtable lists, for every field number, where inside
the table the field sits (0 = field absent, use the default). Strings,
vectors and sub tables are stored elsewhere and referenced by an unsigned
32 bit offset relative to the position of that offset.
"""
import struct

# BuiltinOperator values used here
OP_AVERAGE_POOL_2D = 1
OP_CONV_2D = 3
OP_DEPTHWISE_CONV_2D = 4
OP_FULLY_CONNECTED = 9
OP_MAX_POOL_2D = 17
OP_RESHAPE = 22
OP_SOFTMAX = 25
OP_NAMES = {1: 'AVERAGE_POOL_2D', 3: 'CONV_2D', 4: 'DEPTHWISE_CONV_2D', 9: 'FULLY_CONNECTED',
            17: 'MAX_POOL_2D', 22: 'RESHAPE', 25: 'SOFTMAX'}

# TensorType values used here
TYPE_FLOAT32 = 0
TYPE_INT32 = 2
TYPE_INT8 = 9

PADDING_SAME = 0
PADDING_VALID = 1

ACT_NONE = 0
ACT_RELU = 1
ACT_RELU_N1_TO_1 = 2
ACT_RELU6 = 3


class Table:
    """One FlatBuffers table inside the file."""

    def __init__(self, buf, pos):
        self.buf = buf
        self.pos = pos
        self.vtable = pos - struct.unpack_from('<i', buf, pos)[0]
        self.vtable_size = struct.unpack_from('<H', buf, self.vtable)[0]

    def _field(self, number):
        slot = 4 + 2 * number
        if slot >= self.vtable_size:
            return 0
        return struct.unpack_from('<H', self.buf, self.vtable + slot)[0]

    def scalar(self, number, fmt, default=0):
        offset = self._field(number)
        if not offset:
            return default
        return struct.unpack_from('<' + fmt, self.buf, self.pos + offset)[0]

    def _target(self, number):
        offset = self._field(number)
        if not offset:
            return None
        pos = self.pos + offset
        return pos + struct.unpack_from('<I', self.buf, pos)[0]

    def table(self, number):
        pos = self._target(number)
        return None if pos is None else Table(self.buf, pos)

    def string(self, number):
        pos = self._target(number)
        if pos is None:
            return ''
        length = struct.unpack_from('<I', self.buf, pos)[0]
        return self.buf[pos + 4:pos + 4 + length].decode('utf-8', 'replace')

    def vector(self, number, fmt):
        """Vector of scalars, for example fmt 'i' for [int] or 'f' for [float]."""
        pos = self._target(number)
        if pos is None:
            return []
        length = struct.unpack_from('<I', self.buf, pos)[0]
        return list(struct.unpack_from('<%d%s' % (length, fmt), self.buf, pos + 4))

    def data(self, number):
        """Vector of bytes as a bytes object."""
        pos = self._target(number)
        if pos is None:
            return b''
        length = struct.unpack_from('<I', self.buf, pos)[0]
        return bytes(self.buf[pos + 4:pos + 4 + length])

    def tables(self, number):
        pos = self._target(number)
        if pos is None:
            return []
        length = struct.unpack_from('<I', self.buf, pos)[0]
        result = []
        for i in range(length):
            element = pos + 4 + 4 * i
            result.append(Table(self.buf, element + struct.unpack_from('<I', self.buf, element)[0]))
        return result


def load(path):
    """Returns the first subgraph of a model as plain dictionaries and lists."""
    with open(path, 'rb') as f:
        buf = f.read()
    if buf[4:8] != b'TFL3':
        raise ValueError('%s is not a TensorFlow Lite model (no TFL3 identifier)' % path)

    model = Table(buf, struct.unpack_from('<I', buf, 0)[0])
    buffers = [b.data(0) for b in model.tables(4)]

    # Old files store the operator in a byte field, newer ones in an int field. The larger one counts.
    opcodes = [max(c.scalar(0, 'b'), c.scalar(3, 'i')) for c in model.tables(1)]

    graph = model.tables(2)[0]

    tensors = []
    for t in graph.tables(0):
        quant = t.table(4)
        tensors.append({
            'name': t.string(3),
            'shape': t.vector(0, 'i'),
            'type': t.scalar(1, 'b'),
            'data': buffers[t.scalar(2, 'I')],
            'scale': quant.vector(2, 'f') if quant else [],
            'zero_point': quant.vector(3, 'q') if quant else [],
            'quantized_dimension': quant.scalar(6, 'i') if quant else 0,
        })

    operators = []
    for o in graph.tables(3):
        code = opcodes[o.scalar(0, 'I')]
        opt = o.table(4)
        op = {'code': code, 'name': OP_NAMES.get(code, 'operator %d' % code),
              'inputs': o.vector(1, 'i'), 'outputs': o.vector(2, 'i')}
        if code == OP_CONV_2D:
            op.update(padding=opt.scalar(0, 'b'), stride_w=opt.scalar(1, 'i'), stride_h=opt.scalar(2, 'i'),
                      activation=opt.scalar(3, 'b'), dilation_w=opt.scalar(4, 'i', 1),
                      dilation_h=opt.scalar(5, 'i', 1))
        elif code == OP_DEPTHWISE_CONV_2D:
            op.update(padding=opt.scalar(0, 'b'), stride_w=opt.scalar(1, 'i'), stride_h=opt.scalar(2, 'i'),
                      depth_multiplier=opt.scalar(3, 'i'), activation=opt.scalar(4, 'b'),
                      dilation_w=opt.scalar(5, 'i', 1), dilation_h=opt.scalar(6, 'i', 1))
        elif code in (OP_AVERAGE_POOL_2D, OP_MAX_POOL_2D):
            op.update(padding=opt.scalar(0, 'b'), stride_w=opt.scalar(1, 'i'), stride_h=opt.scalar(2, 'i'),
                      filter_w=opt.scalar(3, 'i'), filter_h=opt.scalar(4, 'i'), activation=opt.scalar(5, 'b'))
        elif code == OP_FULLY_CONNECTED:
            op.update(activation=opt.scalar(0, 'b') if opt else 0)
        elif code == OP_SOFTMAX:
            op.update(beta=opt.scalar(0, 'f') if opt else 1.0)
        operators.append(op)

    return {'tensors': tensors, 'operators': operators,
            'inputs': graph.vector(1, 'i'), 'outputs': graph.vector(2, 'i'),
            'description': model.string(3), 'file_bytes': len(buf)}
