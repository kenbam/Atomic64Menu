#!/usr/bin/env python3
"""Packs a wide, a high, an odd and a damaged box and checks the pack."""
import os
import struct
import subprocess
import sys
import tempfile
import zlib

sys.dont_write_bytecode = True
TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'covers')
sys.path.insert(0, TOOLS)
from make_box_pack import MAX_GAMES, add_pictures, checksum, folder_key, make_pictures, read_pack, save_pack     # noqa: E402


def write_png(path, width, height, color):
    def chunk(name, data):
        return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data))
    rows = (b'\0' + bytes(color) * width) * height
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def make(folder, sizes):
    os.makedirs(folder)
    for side, (width, height) in sizes.items():
        write_png(os.path.join(folder, f'boxart_{side}.png'), width, height, (255, 0, 0))
    return {side: os.path.join(folder, f'boxart_{side}.png') for side in sizes}


def sizes(pictures):
    for width, height, pixels in pictures.values():
        assert len(pixels) == width * height * 2 and set(struct.unpack(f'>{width * height}H', pixels)) == {0xF801}
    return {slot: picture[:2] for slot, picture in pictures.items()}


with tempfile.TemporaryDirectory() as root:
    source = os.path.join(root, 'source')
    wide = make(os.path.join(source, 'N', 'G', 'E', 'E'), {'front': (680, 480), 'back': (680, 480), 'top': (680, 96), 'left': (480, 96)})
    assert sizes(make_pictures(wide)) == {0: (320, 220), 1: (320, 220), 2: (320, 44), 5: (158, 112), 6: (158, 22)}
    high = make(os.path.join(source, 'N', 'G', 'E', 'J'), {'back': (480, 680), 'left': (680, 96), 'right': (120, 20)})
    assert sizes(make_pictures(high)) == {1: (200, 280), 3: (280, 44), 5: (112, 158), 7: (158, 22), 8: (158, 22)}, 'the right one is too small'
    assert make_pictures(make(os.path.join(root, 'square'), {'back': (500, 500)})) == {}
    assert make_pictures(make(os.path.join(root, 'front'), {'front': (680, 480)})) == {}
    bad = make(os.path.join(source, 'N', 'B', 'A', 'D'), {'back': (680, 480)})
    with open(bad['back'], 'r+b') as f:
        f.truncate(60)

    pack = os.path.join(root, 'boxes.pack')

    def run(folder):
        result = subprocess.run([sys.executable, os.path.join(TOOLS, 'make_box_pack.py'), folder, '-o', pack], capture_output=True, text=True)
        with open(pack, 'rb') as f:
            return result, f.read()

    result, data = run(source)
    assert result.returncode == 1 and '1 failed' in result.stdout and 'BAD' in result.stdout.replace(os.sep, '')
    games = read_pack(data)
    assert set(games) == {folder_key('N/G/E/E'), folder_key('N/G/E/J')}
    assert games[folder_key('N/G/E/E')] == make_pictures(wide)
    assert len(data) % 512 == 0

    more = os.path.join(root, 'more')
    make(os.path.join(more, 'N', 'K', 'T', 'E'), {'back': (680, 480)})
    result, data = run(more)
    assert result.returncode == 0 and len(read_pack(data)) == 3, 'the old games stay'

    again = os.path.join(root, 'again')
    make(os.path.join(again, 'N', 'G', 'E', 'E'), {'back': (720, 500)})
    result, data = run(again)
    assert set(read_pack(data)[folder_key('N/G/E/E')]) == {0, 1, 2, 5, 6}, 'the old front and top stay'

    wide_box, high_box = {1: (320, 220, b''), 2: (320, 44, b'')}, {1: (200, 280, b'')}
    games = {1: wide_box}
    add_pictures(games, 1, high_box)
    assert games == {1: high_box}, 'no top of another shape'

    for games in ({i: {} for i in range(MAX_GAMES + 1)}, {1: {0: 'damaged'}}):
        try:
            save_pack(games, pack)
        except ValueError:
            pass
        else:
            assert False
        assert not os.path.exists(pack + '.tmp')
        with open(pack, 'rb') as f:
            assert f.read() == data

    assert checksum(struct.pack('>III', 1, 2, 0xFFFFFFFF)) == 6, 'as in test_box_pack.c'
    with open(pack, 'r+b') as f:
        f.seek(-1024, os.SEEK_END)
        f.write(bytes(512))
    result, damaged = run(more)
    assert result.returncode == 1 and len(damaged) == len(data) and 'damaged' in result.stderr

    with open(pack, 'r+b') as f:
        f.truncate(len(data) - 100 * 1024)
    result, data = run(more)
    assert result.returncode == 1 and len(data) % 512 == 0 and 'too early' in result.stderr

    with open(pack, 'r+b') as f:
        f.write(b'BXP1')
    result, data = run(more)
    assert result.returncode == 1 and data[:4] == b'BXP1' and 'older version' in result.stderr
