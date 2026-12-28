#!/usr/bin/env python3
"""Checks the sizes and the file of the pack with the scans of boxes. Pictures are only packed if ImageMagick is there."""
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

sys.dont_write_bytecode = True
TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'covers')
sys.path.insert(0, TOOLS)
import make_large_box_pack as tool      # noqa: E402

assert tool.fit(680, 500, 576, 432) == (576, 424) and tool.fit(480, 680, 576, 432) == (304, 431)
assert tool.fit(680, 500, 680, 1024) == (672, 494), 'never larger than the scan'
assert tool.fit(2000, 1500, 1024, 1024) == (1024, 768) and tool.fit(1000, 1400, 1000, 1024) == (720, 1008)

pack = io.BytesIO()
games = {7: b'b' * 512, 2: b'a' * 1024}
tool.write_pack(games, pack)
data = pack.getvalue()
magic, count, first, second, start, other = struct.unpack_from('>IIQQII', data)
assert (magic, count, first, second) == (0x42584C31, 2, 2, 7) and start % 512 == 0
assert data[start:start + 1024] == games[2] and data[other:] == games[7], 'as in box_scans.c'


def write_png(path, width, height):
    def chunk(name, data):
        return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress((b'\0' + b'\xff\0\0' * width) * height)) + chunk(b'IEND', b''))


if shutil.which('magick') or os.name != 'nt' and shutil.which('convert'):
    with tempfile.TemporaryDirectory() as root:
        for game, sides in {'NGEE': {'back': (680, 500), 'front': (680, 500)}, 'NGEJ': {'back': (480, 680), 'front': (150, 210)}, 'NSME': {'back': (300, 220)}}.items():
            folder = os.path.join(root, 'in', *game)
            os.makedirs(folder)
            for side, size in sides.items():
                write_png(os.path.join(folder, f'boxart_{side}.png'), *size)
        out = os.path.join(root, 'boxes-large.pack')
        result = subprocess.run([sys.executable, os.path.join(TOOLS, 'make_large_box_pack.py'), os.path.join(root, 'in'), '-o', out], capture_output=True, text=True)
        assert result.returncode == 0 and 'too small' in result.stdout, result.stdout + result.stderr
        with open(out, 'rb') as f:
            data = f.read()
        count, = struct.unpack_from('>I', data, 4)
        keys = struct.unpack_from(f'>{count}Q', data, 8)
        starts = struct.unpack_from(f'>{count}I', data, 8 + count * 8)
        sheets = {key: struct.unpack_from('>H', data, start + 6)[0] for key, start in zip(keys, starts)}
        assert sheets == {tool.folder_key('N/G/E/E'): 2, tool.folder_key('N/G/E/J'): 1}

        for game, size in {'NGEE': (1700, 1154), 'NKTE': (850, 577), 'NSME': (158, 107), 'NZSE': (1024, 1024)}.items():
            os.makedirs(os.path.join(root, 'in', *game), exist_ok=True)
            write_png(os.path.join(root, 'in', *game, 'gamepak_front.png'), *size)
        result = subprocess.run([sys.executable, os.path.join(TOOLS, 'make_large_box_pack.py'), '--labels', os.path.join(root, 'in'), '-o', out], capture_output=True, text=True)
        assert result.returncode == 1 and 'too small' in result.stdout and 'not the shape' in result.stdout, result.stdout + result.stderr
        with open(out, 'rb') as f:
            data = f.read()
        count, = struct.unpack_from('>I', data, 4)
        labels = {}
        for key, start in zip(struct.unpack_from(f'>{count}Q', data, 8), struct.unpack_from(f'>{count}I', data, 8 + count * 8)):
            labels[key] = [struct.unpack_from('>HH', data, start + 16 + 8 * i + 4) for i in range(2)]
        assert labels == {tool.folder_key('N/G/E/E'): [(320, 347), (944, 1024)], tool.folder_key('N/K/T/E'): [(320, 347), (464, 503)]}, labels
