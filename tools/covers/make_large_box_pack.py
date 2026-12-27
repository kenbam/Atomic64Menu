#!/usr/bin/env python3
"""make_large_box_pack.py PICTURES [PICTURES...] -o FILE

Packs the front and the back of boxes as large as they were scanned, to read them in the 3D view. Copy the file to the card as
menu/boxes-large.pack. The menu also needs menu/boxes.pack, see make_box_pack.py. PICTURES is the same folder as for that one.
Pictures in a later folder win. Pictures are never enlarged, and those that are too small are left out.
Needs ImageMagick. The pictures are only read.
"""
import argparse
import concurrent.futures
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'manuals'))
from make_box_pack import MAX_GAMES, find_pictures, folder_key      # noqa: E402
from make_manuals import Problem, encode, find_magick, pack_manual, pad, replacing, run     # noqa: E402

# Same as in box_scans.c
MAGIC = 0x42584C31      # "BXL1"
HEADER = struct.Struct('>II')
ENTRY = struct.Struct('>QI')
SECTOR = 512

SCREEN = 576, 432       # What a TV shows for certain
SIDE_MAX = 1024         # The RDP can't draw from further inside a picture
SIDES = 'back', 'front'     # The sheets, in this order


def fit(width, height, box_width, box_height):
    """The largest size in the box. A width has to be a multiple of 16, so the height follows it."""
    wide = int(min(box_width, box_height * width / height)) // 16 * 16
    return wide, max(1, round(wide * height / width))


def make_side(magick, path):
    """The whole side as large as the screen, and as large as possible. Returns nothing if the scan has no more than the small pack."""
    width, height = map(int, run([magick, f'png:{path}[0]', '-format', '%w %h', 'info:']).split())
    whole, large = fit(width, height, *SCREEN), fit(width, height, min(width, SIDE_MAX), SIDE_MAX)
    if whole[0] > large[0]:
        return None
    return [encode(magick, 'png:' + path, (0, 0, width, height), size) for size in (whole, large)]


def make_game(magick, paths):
    """The back is always the first sheet, so a front without one is left out."""
    sheets = []
    for side in SIDES:
        sheet = make_side(magick, paths[side]) if side in paths else None
        if not sheet:
            break
        sheets.append(sheet)
    return pack_manual(sheets) if sheets else None


def write_pack(games, file):
    """games: {key of the folder: data}"""
    if len(games) > MAX_GAMES:
        raise Problem(f'the menu reads only {MAX_GAMES} games from a pack, and these are {len(games)}')
    head = HEADER.pack(MAGIC, len(games))
    offset = -(-(len(head) + len(games) * ENTRY.size) // SECTOR) * SECTOR
    keys, offsets = b'', b''
    for game in sorted(games):
        keys += struct.pack('>Q', game)
        offsets += struct.pack('>I', offset)
        offset += len(games[game])
    file.write(pad(head + keys + offsets, SECTOR))
    for game in sorted(games):
        file.write(games[game])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('pictures', nargs='+')
    parser.add_argument('-o', '--output', required=True)
    parser.add_argument('-j', '--jobs', type=int, default=os.cpu_count())
    options = parser.parse_args()
    os.environ.setdefault('MAGICK_THREAD_LIMIT', '1')
    magick = find_magick()

    games, failed = {}, 0
    with concurrent.futures.ProcessPoolExecutor(options.jobs) as pool:
        jobs = {pool.submit(make_game, magick, paths): relative for relative, paths in find_pictures(options.pictures).items()}
        for done, job in enumerate(concurrent.futures.as_completed(jobs), 1):
            try:
                data = job.result()
                if data:
                    games[folder_key(jobs[job])] = data
                else:
                    print(f'{jobs[job]}: the scan of the back is too small')
            except (Problem, OSError, ValueError) as error:
                failed += 1
                print(f'{jobs[job]}: {error}')
            print(f'{done} of {len(jobs)}', end='\r', flush=True)
    if not games:
        sys.exit('There are no large pictures in ' + ', '.join(options.pictures))
    try:
        with replacing(options.output) as f:
            write_pack(games, f)
    except (OSError, Problem) as error:
        sys.exit(f'{options.output}: {error}. Nothing was changed.')
    print(f'{options.output}: {len(games)} games, {os.path.getsize(options.output) >> 20} MB, {failed} failed')
    return failed > 0


if __name__ == '__main__':
    sys.exit(main())
