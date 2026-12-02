#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Original Mode-1 golden vectors: ECMA-130 clause 14 and Annex A equations.

This reference solves the two parity syndromes using matrix word coordinates,
independently of the production C encoder's byte-stride/feedback recurrence.
Only checksums of generated zero/pattern sectors enter the C test header.
"""
import binascii
from functools import reduce
from operator import xor
from pathlib import Path
import sys


def multiply(a, b):
    product = 0
    while b:
        if b & 1:
            product ^= a
        a <<= 1
        if a & 256:
            a ^= 0x11D
        b >>= 1
    return product


def power(a, n):
    result = 1
    for _ in range(n):
        result = multiply(result, a)
    return result


def pair(values):
    total = reduce(xor, values, 0)
    weighted = reduce(xor, (multiply(v, power(2, len(values) + 1 - i)) for i, v in enumerate(values)), 0)
    first = multiply(total ^ weighted, power(3, 254))
    result = [first, first ^ total]
    code = values + result
    assert reduce(xor, code, 0) == 0
    assert reduce(xor, (multiply(v, power(2, len(code) - 1 - i)) for i, v in enumerate(code)), 0) == 0
    return result


def sector(lba, pattern):
    data = bytearray(2352)
    data[1:11] = b'\xff' * 10
    address = lba + 150
    data[12:16] = bytes([v // 10 * 16 + v % 10 for v in (address // 4500, address // 75 % 60, address % 75)] + [1])
    if pattern:
        data[16:2064] = bytes(0x44 if i == 2 else (lba * 29 + i * 7 + 3) & 255 for i in range(2048))
    # Byte-table reference CRC, in contrast to the production bitwise stream.
    table = []
    for value in range(256):
        for _ in range(8):
            value = (value >> 1) ^ (0xD8018001 if value & 1 else 0)
        table.append(value)
    edc = 0
    for value in data[:2064]:
        edc = (edc >> 8) ^ table[(edc ^ value) & 255]
    data[2064:2068] = edc.to_bytes(4, 'little')
    for lane in range(2):
        for column in range(43):
            values = [data[12 + 2 * (43 * row + column) + lane] for row in range(24)]
            first, second = pair(values)
            data[2076 + 2 * column + lane] = first
            data[2162 + 2 * column + lane] = second
    for lane in range(2):
        for diagonal in range(26):
            values = [data[12 + 2 * ((43 * diagonal + 44 * column) % 1118) + lane] for column in range(43)]
            first, second = pair(values)
            data[2248 + 2 * diagonal + lane] = first
            data[2300 + 2 * diagonal + lane] = second
    return edc, binascii.crc32(data)


if __name__ == '__main__':
    vectors = [(0, 0), (0, 1), (1, 1), (74, 1), (75, 1)]
    lines = ['/* Generated original fixtures; see sector_vectors.py. */',
             'static const struct { unsigned lba, pattern; uint32_t edc, crc; } cooked_vectors[] = {']
    for lba, pattern in vectors:
        edc, crc = sector(lba, pattern)
        lines.append(f'\t{{{lba}, {pattern}, 0x{edc:08x}u, 0x{crc:08x}u}},')
    lines.append('};')
    Path(sys.argv[1]).write_text('\n'.join(lines) + '\n')
    print('Original Mode-1 EDC/P/Q reference vectors generated from ECMA-130 equations')
