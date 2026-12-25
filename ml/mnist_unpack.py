#!/usr/bin/env python3
"""Unpacks the four gzip files of the MNIST data set.

    python3 ml/mnist_unpack.py FOLDER_WITH_GZ_FILES OUTPUT_FOLDER

The files are available, for example, with: git clone https://github.com/fgnt/mnist
"""
import gzip
import os
import sys

NAMES = ['train-images-idx3-ubyte', 'train-labels-idx1-ubyte', 't10k-images-idx3-ubyte', 't10k-labels-idx1-ubyte']


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    os.makedirs(argv[2], exist_ok=True)
    for name in NAMES:
        with gzip.open(os.path.join(argv[1], name + '.gz'), 'rb') as src:
            data = src.read()
        with open(os.path.join(argv[2], name), 'wb') as dst:
            dst.write(data)
        print('%s: %d bytes' % (name, len(data)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
