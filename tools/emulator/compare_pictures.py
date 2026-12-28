#!/usr/bin/env python3
"""Compares pictures of two emulator runs. Two emulators can draw the same screen differently, so both runs need the same one.

compare_pictures.py [--emulator NAME] A B: two pictures, or all pictures with the same names in two folders
compare_pictures.py [--emulator NAME] --check A B: only whether the same emulator made both, before another comparison

run.sh writes the emulator to OUT_DIR/emulator.txt and into each PNG. --emulator says who made the pictures that don't name it.
Exit 0: the same. Exit 1: different, or a picture is missing. Exit 2: not compared, because the emulators differ or one isn't known.
"""
import argparse
import os
import struct
import sys
import zlib

KEY = b'Emulator\0'


class NotCompared(Exception):
    pass


def chunks(path):
    with open(path, 'rb') as f:
        data = f.read()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise NotCompared(f'{path} is not a PNG')
    at = 8
    while at + 12 <= len(data):
        size = struct.unpack_from('>I', data, at)[0]
        yield data[at + 4:at + 8], data[at + 8:at + 8 + size]
        at += size + 12


def maker(path, unnamed):
    """Name and SHA-256 of the emulator that made a picture. The SHA-256 is '' if only the name is known."""
    text = next((data[len(KEY):].decode('latin-1') for kind, data in chunks(path) if kind == b'tEXt' and data.startswith(KEY)), None)
    if text is None and unnamed:
        return unnamed, ''
    if text is None:
        raise NotCompared(f"{path} doesn't say which emulator made it. If you know it, name it with --emulator")
    name, _, sha = text.partition(' ')
    return name, sha


def check(a, b, unnamed):
    """Raises NotCompared unless one emulator made both pictures."""
    (name_a, sha_a), (name_b, sha_b) = maker(a, unnamed), maker(b, unnamed)
    if sha_a != sha_b if sha_a and sha_b else name_a != name_b:
        raise NotCompared(f'two emulators: {a} is from {name_a} {sha_a[:12]}, {b} from {name_b} {sha_b[:12]}')


def pixels(path):
    """Width, height and the rows of a PNG from ppm_to_png.py."""
    parts = {}
    for kind, data in chunks(path):
        parts[kind] = parts.get(kind, b'') + data
    width, height, *form = struct.unpack('>IIBBBBB', parts[b'IHDR'])
    raw = zlib.decompress(parts[b'IDAT'])
    rows = [raw[i:i + 1 + width * 3] for i in range(0, len(raw), 1 + width * 3)]
    if form != [8, 2, 0, 0, 0] or any(row[0] for row in rows):
        raise NotCompared(f'{path} is not from ppm_to_png.py')
    return width, height, [row[1:] for row in rows]


def difference(a, b):
    """None if both show the same, otherwise what is different."""
    width, height, rows = pixels(a)
    width_b, height_b, rows_b = pixels(b)
    if (width, height) != (width_b, height_b):
        return f'{width}x{height} and {width_b}x{height_b}'
    wrong = [(x, y) for y in range(height) if rows[y] != rows_b[y] for x in range(width) if rows[y][x * 3:x * 3 + 3] != rows_b[y][x * 3:x * 3 + 3]]
    if not wrong:
        return None
    columns = [x for x, _ in wrong]
    return f'{len(wrong)} pixels, x {min(columns)} to {max(columns)}, y {wrong[0][1]} to {wrong[-1][1]}'


def main():
    parser = argparse.ArgumentParser(usage=__doc__)
    parser.add_argument('--emulator', metavar='NAME')
    parser.add_argument('--check', action='store_true')
    parser.add_argument('a')
    parser.add_argument('b')
    args = parser.parse_args()
    failed = False
    pairs = [(args.a, args.b)]
    if os.path.isdir(args.a) and os.path.isdir(args.b):
        names, names_b = ({n for n in os.listdir(folder) if n.endswith('.png')} for folder in (args.a, args.b))
        if not names & names_b:
            raise NotCompared('no picture has the same name in both folders')
        for name in sorted(names ^ names_b):
            print(f'{name} is only in {args.a if name in names else args.b}')
            failed = not args.check
        pairs = [(os.path.join(args.a, n), os.path.join(args.b, n)) for n in sorted(names & names_b)]
    for a, b in pairs:
        check(a, b, args.emulator)
    if not args.check:
        for a, b in pairs:
            found = difference(a, b)
            if found:
                print(f'{os.path.basename(a)}: {found}')
                failed = True
        print(f'{len(pairs)} compared')
    return 1 if failed else 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (NotCompared, OSError) as problem:
        print(f'NOT COMPARED: {problem}', file=sys.stderr)
        sys.exit(2)
