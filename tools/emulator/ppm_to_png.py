#!/usr/bin/env python3
"""ppm_to_png.py FILE...: writes a PNG next to each screenshot of the test rig."""
import struct
import sys
import zlib


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))


for path in sys.argv[1:]:
    with open(path, 'rb') as f:
        _, width, height, _ = f.readline().split()
        width, height = int(width), int(height)
        rows = b''.join(b'\0' + f.read(width * 3) for _ in range(height))
    with open(path.removesuffix('.ppm') + '.png', 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(rows)))
        f.write(chunk(b'IEND', b''))
