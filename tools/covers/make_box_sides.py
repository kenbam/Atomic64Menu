#!/usr/bin/env python3
"""make_box_sides.py SOURCE METADATA [CODE...]

Makes the sides of the 3D box from large pictures, as box_front.nimg, box_back.nimg, box_top.nimg, box_left.nimg and
box_right.nimg. SOURCE has them as the card does: N/G/E/E/boxart_back.png and so on, 680 pixels wide or more is best.
METADATA is the menu/metadata folder of the card. Files that are there stay, delete them to make them again.
With --small it also adds the pictures that the page of the game shows, if the card has none.
"""
import argparse
import multiprocessing
import os
import struct
import sys
import zlib

from make_cover_pack import DITHER, read_png, resize

# As large as on the screen. Whole tiles of the texture memory (40x44), or it takes longer to draw.
WIDE = {'front': (320, 220), 'back': (320, 220), 'top': (320, 44)}
HIGH = {'front': (200, 280), 'back': (200, 280), 'top': (200, 44), 'left': (280, 44), 'right': (280, 44)}
SMALL_WIDE = {'back': (158, 112), 'top': (158, 22)}
SMALL_HIGH = {'back': (112, 158), 'top': (112, 22), 'left': (158, 22), 'right': (158, 22)}


def encode(rows):
    """The format of the menu. The console reads whole 8 bytes per line, so 158 pixels get no padding, as in the other files."""
    height, width = len(rows), len(rows[0])
    out = bytearray(struct.pack('>4I', 0x4E494D47, width, height, width * height * 2))
    for y, row in enumerate(rows):
        for x, pixel in enumerate(row):
            r, g, b = (min(31, int(v * 31 / 255 + (DITHER[y & 3][x & 3] + 0.5) / 16)) for v in pixel)
            out += struct.pack('>H', r << 11 | g << 6 | b << 1 | 1)
    return bytes(out)


def sizes_for(rows, small):
    """By the shape of the back: Japanese boxes are high. Returns nothing for other shapes, as the ones of 64DD games."""
    ratio = len(rows[0]) / len(rows)
    if ratio > 1.25:
        return SMALL_WIDE if small else WIDE
    if ratio < 0.8:
        return SMALL_HIGH if small else HIGH
    return {}


def make_sides(paths, small=False):
    """paths: {'boxart_back': path of a PNG, ...}. Returns {file name: content}, nothing without a back.
    Raises ValueError or zlib.error if a picture can't be used."""
    if 'boxart_back' not in paths:
        return {}
    back = read_png(paths['boxart_back'])
    result = {}
    for side, (width, height) in sizes_for(back, small).items():
        path = paths.get('boxart_' + side)
        if path:
            rows = back if side == 'back' else read_png(path)
            if len(rows[0]) >= width * 3 // 4:      # Smaller ones look worse than what the menu has
                result[f'boxart_{side}.png.nimg' if small else f'box_{side}.nimg'] = encode(resize(rows, width, height))
    return result


def work(job):
    source, target, small = job
    paths = {name[:-4]: os.path.join(source, name) for name in os.listdir(source) if name.startswith('boxart_') and name.endswith('.png')}
    written = []
    try:
        files = make_sides(paths)
        if small:
            files.update(make_sides(paths, True))
    except (ValueError, KeyError, IndexError, struct.error, zlib.error) as error:
        return source, written, str(error) or 'damaged'
    for name, content in files.items():
        path = os.path.join(target, name)
        if not os.path.exists(path) and not os.path.exists(path[:-5]):
            os.makedirs(target, exist_ok=True)
            with open(path + '.part', 'wb') as f:
                f.write(content)
            os.replace(path + '.part', path)
            written.append(name)
    return source, written, None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source')
    parser.add_argument('metadata')
    parser.add_argument('codes', nargs='*', help='only these games, as NGEE')
    parser.add_argument('--small', action='store_true')
    options = parser.parse_args()
    jobs = []
    for folder, _, names in sorted(os.walk(options.source)):
        relative = os.path.relpath(folder, options.source)
        if 'boxart_back.png' in names and (not options.codes or relative.replace(os.sep, '') in options.codes):
            jobs.append((folder, os.path.join(options.metadata, relative), options.small))
    failed = 0
    with multiprocessing.Pool() as pool:
        for source, written, error in pool.imap(work, jobs):
            failed += error is not None
            print(source, error or ' '.join(written) or 'nothing new', flush=True)
    print(f'{len(jobs)} games, {failed} failed')
    return failed > 0


if __name__ == '__main__':
    sys.exit(main())
