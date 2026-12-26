#!/usr/bin/env python3
"""Makes the sides of a wide, a high and an odd box and checks the files."""
import os
import struct
import sys
import tempfile
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'covers'))
from make_box_sides import make_sides, work     # noqa: E402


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
    return {f'boxart_{side}': os.path.join(folder, f'boxart_{side}.png') for side in sizes}


def sizes(files):
    for content in files.values():
        magic, width, height, length = struct.unpack('>4I', content[:16])
        assert magic == 0x4E494D47 and length == width * height * 2 == len(content) - 16
        assert set(struct.unpack(f'>{width * height}H', content[16:])) == {0xF801}
    return {name: struct.unpack('>2I', content[4:12]) for name, content in files.items()}


with tempfile.TemporaryDirectory() as root:
    wide = make(os.path.join(root, 'wide'), {'front': (680, 480), 'back': (680, 480), 'top': (680, 96), 'left': (480, 96)})
    assert sizes(make_sides(wide)) == {'box_front.nimg': (320, 220), 'box_back.nimg': (320, 220), 'box_top.nimg': (320, 44)}
    assert sizes(make_sides(wide, True)) == {'boxart_back.png.nimg': (158, 112), 'boxart_top.png.nimg': (158, 22)}

    high = make(os.path.join(root, 'high'), {'back': (480, 680), 'left': (680, 96), 'right': (120, 20)})
    assert sizes(make_sides(high)) == {'box_back.nimg': (200, 280), 'box_left.nimg': (280, 44)}, 'the right one is too small'

    assert make_sides(make(os.path.join(root, 'square'), {'back': (500, 500)})) == {}
    assert make_sides(make(os.path.join(root, 'front'), {'front': (680, 480)})) == {}

    card = os.path.join(root, 'card')
    os.makedirs(card)
    for name in ('box_top.nimg', 'boxart_back.png'):
        with open(os.path.join(card, name), 'w') as f:
            f.write('mine')
    assert sorted(work((os.path.join(root, 'wide'), card, True))[1]) == ['box_back.nimg', 'box_front.nimg', 'boxart_top.png.nimg']
    assert open(os.path.join(card, 'box_top.nimg')).read() == 'mine'

    with open(wide['boxart_back'], 'r+b') as f:
        f.truncate(60)
    assert work((os.path.join(root, 'wide'), os.path.join(root, 'none'), False))[2]
    assert not os.path.exists(os.path.join(root, 'none'))
