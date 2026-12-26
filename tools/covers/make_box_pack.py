#!/usr/bin/env python3
"""make_box_pack.py PICTURES [PICTURES...] -o FILE

Packs the back, the top and the sides of boxes into one file. Copy it to the card as menu/boxes.pack.
PICTURES is a folder with PNGs named like in menu/metadata: N/G/E/E/boxart_back.png, boxart_front.png, boxart_top.png and so on.
Pictures that are 680 pixels wide or more look best. Pictures in a later folder win.
If FILE exists, its pictures stay, and the folders add to them or replace them.
Pictures of a game in menu/metadata on the card come before those in the pack, except on the 3D box.
"""
import argparse
import itertools
import multiprocessing
import os
import struct
import sys
import zlib

from make_cover_pack import DITHER, key, read_png, resize

# Same as in box_pack.c
MAGIC = 0x42585032      # "BXP2"
OLD_MAGIC = 0x42585031  # Without checksums
HEADER = struct.Struct('>II')
ENTRY = struct.Struct('>IHHI')
SLOTS = 16
SECTOR = 512
MAX_GAMES = 8192

# As large as on the screen for the 3D box, in whole tiles of the texture memory (40x44), or it takes longer to draw.
WIDE = {'front': (320, 220), 'back': (320, 220), 'top': (320, 44)}
HIGH = {'front': (200, 280), 'back': (200, 280), 'top': (200, 44), 'left': (280, 44), 'right': (280, 44)}
# For the page of the game
SMALL_WIDE = {'back': (158, 112), 'top': (158, 22)}
SMALL_HIGH = {'back': (112, 158), 'top': (112, 22), 'left': (158, 22), 'right': (158, 22)}
LARGE_SLOTS = {'front': 0, 'back': 1, 'top': 2, 'left': 3, 'right': 4}
SMALL_SLOTS = {'back': 5, 'top': 6, 'left': 7, 'right': 8}


def encode(rows):
    out = bytearray()
    for y, row in enumerate(rows):
        for x, pixel in enumerate(row):
            r, g, b = (min(31, int(v * 31 / 255 + (DITHER[y & 3][x & 3] + 0.5) / 16)) for v in pixel)
            out += struct.pack('>H', r << 11 | g << 6 | b << 1 | 1)
    return bytes(out)


def sizes_for(rows):
    """By the shape of the back: Japanese boxes are high. Returns nothing for other shapes, as the ones of 64DD games."""
    ratio = len(rows[0]) / len(rows)
    return (WIDE, SMALL_WIDE) if ratio > 1.25 else (HIGH, SMALL_HIGH) if ratio < 0.8 else ({}, {})


def make_pictures(paths):
    """paths: {'back': path of a PNG, ...}. Returns {slot: (width, height, pixels)}, nothing without a back.
    Raises ValueError or zlib.error if a picture can't be used."""
    result = {}
    rows = {side: read_png(path) for side, path in paths.items() if side in LARGE_SLOTS} if 'back' in paths else {}
    for sizes, slots in zip(sizes_for(rows['back']) if rows else (), (LARGE_SLOTS, SMALL_SLOTS)):
        for side, (width, height) in sizes.items():
            if side in rows and len(rows[side][0]) >= width * 3 // 4:   # Smaller ones look worse than what the menu has
                result[slots[side]] = (width, height, encode(resize(rows[side], width, height)))
    return result


def checksum(data):
    """Same as box_pack_add_to_checksum()"""
    return sum(itertools.accumulate(struct.unpack(f'>{len(data) // 4}I', data))) & 0xFFFFFFFF


def write_pack(games, file):
    """games: {key of the folder: {slot: (width, height, pixels)}}"""
    if len(games) > MAX_GAMES:
        raise ValueError(f'the menu reads only {MAX_GAMES} games from a pack, and these are {len(games)}')
    offset = -(-(HEADER.size + len(games) * (8 + ENTRY.size * SLOTS)) // SECTOR) * SECTOR
    tables, pixels = bytearray(), []
    for game in sorted(games):
        for slot in range(SLOTS):
            width, height, data = games[game].get(slot, (0, 0, b''))
            tables += ENTRY.pack(offset if data else 0, width, height, checksum(data))
            if data:
                pixels.append(data + bytes(-len(data) % SECTOR))
                offset += len(pixels[-1])
    head = HEADER.pack(MAGIC, len(games)) + b''.join(struct.pack('>Q', game) for game in sorted(games)) + tables
    file.write(head + bytes(-len(head) % SECTOR))
    file.writelines(pixels)


def read_pack(data):
    """Raises ValueError if it is not a pack, or damaged."""
    try:
        magic, count = HEADER.unpack_from(data)
        if magic == OLD_MAGIC:
            raise ValueError('it is from an older version. Make it again from the scans')
        if magic != MAGIC:
            raise ValueError('not a pack of boxes')
        games = {}
        for i, (game,) in enumerate(struct.iter_unpack('>Q', data[HEADER.size:HEADER.size + count * 8])):
            games[game] = {}
            for slot in range(SLOTS):
                offset, width, height, expected = ENTRY.unpack_from(data, HEADER.size + count * 8 + (i * SLOTS + slot) * ENTRY.size)
                if offset:
                    games[game][slot] = (width, height, data[offset:offset + width * height * 2])
                    if len(games[game][slot][2]) != width * height * 2:
                        raise ValueError('the pack ends too early')
                    if checksum(games[game][slot][2]) != expected:
                        raise ValueError('the pack is damaged')
        return games
    except struct.error as error:
        raise ValueError('the pack ends too early') from error


def folder_key(relative):
    """The menu looks for the folder with this key, see path_make_key()."""
    return key('menu/metadata/' + relative.replace(os.sep, '/'))


def work(job):
    relative, paths = job
    try:
        return relative, make_pictures(paths), None
    except (ValueError, KeyError, IndexError, struct.error, zlib.error) as error:
        return relative, {}, str(error) or 'damaged'


def find_pictures(roots):
    """Returns {folder of the game: {side: path}}"""
    jobs = {}
    for root in roots:
        for folder, _, names in os.walk(root):
            paths = {name[7:-4]: os.path.join(folder, name) for name in names if name.startswith('boxart_') and name.endswith('.png')}
            if paths:
                jobs.setdefault(os.path.relpath(folder, root), {}).update(paths)
    return {relative: paths for relative, paths in jobs.items() if 'back' in paths}


def add_pictures(games, game, pictures):
    """The old ones stay, unless the box has another shape now."""
    old = games.get(game, {})
    back = LARGE_SLOTS['back'], SMALL_SLOTS['back']
    if any(slot in old and slot in pictures and old[slot][:2] != pictures[slot][:2] for slot in back):
        old = {}
    games[game] = {**old, **pictures}


def save_pack(games, path):
    """Never leaves half a file."""
    try:
        with open(path + '.tmp', 'wb') as f:
            write_pack(games, f)
            f.flush()
            os.fsync(f.fileno())
        os.replace(path + '.tmp', path)
    except BaseException:
        if os.path.exists(path + '.tmp'):
            os.remove(path + '.tmp')
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('pictures', nargs='+')
    parser.add_argument('-o', '--output', required=True)
    options = parser.parse_args()

    games, failed = {}, 0
    if os.path.exists(options.output):
        with open(options.output, 'rb') as f:
            try:
                games = read_pack(f.read())
            except ValueError as error:
                sys.exit(f'{options.output}: {error}. Nothing was changed. Give another name, or delete it.')
    jobs = sorted(find_pictures(options.pictures).items())
    with multiprocessing.Pool() as pool:
        for done, (relative, pictures, error) in enumerate(pool.imap(work, jobs), 1):
            failed += error is not None
            if error:
                print(f'{relative}: {error}')
            if pictures:
                add_pictures(games, folder_key(relative), pictures)
            print(f'{done} of {len(jobs)}', end='\r', flush=True)
    if not games:
        sys.exit('There are no pictures in ' + ', '.join(options.pictures))
    try:
        save_pack(games, options.output)
    except (OSError, ValueError) as error:
        sys.exit(f'{options.output}: {error}. Nothing was changed.')
    print(f'{options.output}: {len(games)} games, {os.path.getsize(options.output) >> 20} MB, {failed} failed')
    return failed > 0


if __name__ == '__main__':
    sys.exit(main())
