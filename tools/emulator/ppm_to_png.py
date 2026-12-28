#!/usr/bin/env python3
"""ppm_to_png.py FILE...: writes a PNG next to each screenshot of the test rig. The text in emulator.txt beside it goes into the PNG,
for compare_pictures.py. A screenshot from before that file is of an older run and keeps the PNG it has."""
import os
import struct
import sys
import zlib


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))


for path in sys.argv[1:]:
    png, emulator, note = path.removesuffix('.ppm') + '.png', os.path.join(os.path.dirname(path), 'emulator.txt'), b''
    if os.path.exists(emulator):
        if os.path.getmtime(path) >= os.path.getmtime(emulator):
            with open(emulator, 'rb') as f:
                note = chunk(b'tEXt', b'Emulator\0' + f.read().strip())
        elif os.path.exists(png):
            continue
    with open(path, 'rb') as f:
        _, width, height, _ = f.readline().split()
        width, height = int(width), int(height)
        rows = b''.join(b'\0' + f.read(width * 3) for _ in range(height))
    with open(png, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)))
        f.write(note)
        f.write(chunk(b'IDAT', zlib.compress(rows)))
        f.write(chunk(b'IEND', b''))
