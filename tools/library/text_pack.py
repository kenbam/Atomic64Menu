#!/usr/bin/env python3
"""text_pack.py METADATA [METADATA...] -o FILE [--delete] [--first]

Packs the texts of all games (metadata.ini and the .txt files next to it) into one file. Copy it to the card as menu/texts.pack.
METADATA is a folder like menu/metadata on a card. Files in a later one win, and an empty text there removes a text.
If FILE exists, the texts in it stay, and the folders add to them or replace them.
The menu prefers a file in menu/metadata to the one in the pack. --delete removes the files from the folders that say
exactly what is in the pack.
With --first, the menu does not look at the files in menu/metadata for games that are in the pack, so old ones can stay.
Files in menu/my-texts/NKTE, for the game code NKTE, always win.
"""
import argparse
import os
import re
import struct
import sys

from save_file import save_file

# Same as in game_texts.c
MAGIC = 0x54585432      # "TXT2"
HEADER = struct.Struct('>IIII')
GAME = struct.Struct('>QII')
COMES_FIRST = 1
FNV_BASIS = 0x811C9DC5
REGIONS = 'EPJUA'
MAX_GAME_SIZE = 64 * 1024
INI = 'metadata.ini'


def code_key(code):
    """Of N, K, T and a region, or without the region for the texts for all regions."""
    return int.from_bytes(code.encode('latin1')[:4].ljust(4, b'\0'), 'big')


def folder_key(relative):
    """The key for a folder in menu/metadata, or None if the menu does not look there for texts."""
    parts = relative.replace(os.sep, '/').split('/')
    if len(parts) == 2 and parts[0].lower() == 'rom' and re.fullmatch(r'[0-9A-Fa-f]{16}', parts[1]):
        return int(parts[1], 16)
    if len(parts) in (3, 4) and all(len(part) == 1 and part.isascii() for part in parts):
        return code_key(''.join(parts).upper())
    return None


def decode(data):
    """Files from old Windows editors have another encoding. The menu can't show them, but the pack can."""
    try:
        return data.decode('utf-8-sig')
    except UnicodeDecodeError:
        return data.decode('cp1252', errors='replace')


def clean(data):
    return decode(data).replace('\r', '').replace('\0', '').rstrip()


def read_folder(root):
    """Returns {key: {name: text}} and the paths of the files."""
    games, paths = {}, []
    for folder, folders, names in os.walk(root):
        folders.sort()
        key = folder_key(os.path.relpath(folder, root))
        for name in sorted(names) if key is not None else ():
            if name.lower() == INI or name.lower().endswith('.txt') and not name.startswith('.'):
                paths.append(os.path.join(folder, name))
                with open(paths[-1], 'rb') as f:
                    games.setdefault(key, {})[name.lower()] = clean(f.read())
    return games, paths


def merge(folders):
    games = {}
    for folder in folders:
        for key, texts in folder.items():
            games.setdefault(key, {}).update(texts)
    games = {key: {name: text for name, text in texts.items() if text} for key, texts in games.items()}
    return {key: texts for key, texts in games.items() if texts}


def checksum_of(value, items):
    for item in items:
        value = (value ^ item) * 0x01000193 & 0xFFFFFFFF
    return value


def write_pack(games, first=False):
    bodies, offsets, index = bytearray(), {}, bytearray()
    start = HEADER.size + GAME.size * len(games)
    for key in sorted(games):
        names = sorted(games[key], key=lambda name: (name != INI, name))
        body = b''.join(name.encode() + b'\0' + games[key][name].encode() + b'\0' for name in names)
        if len(body) > MAX_GAME_SIZE:
            raise ValueError(f'the texts for {key:016X} are too long')
        if body not in offsets:
            offsets[body] = start + len(bodies)
            bodies += checksum_of(FNV_BASIS, body).to_bytes(4, 'big') + body
        index += GAME.pack(key, offsets[body], len(body))
    flags = COMES_FIRST if first else 0
    checksum = checksum_of(FNV_BASIS, [flags, *(word for word, in struct.iter_unpack('>I', index))])
    return HEADER.pack(MAGIC, len(games), checksum, flags) + bytes(index + bodies)


def read_pack(data):
    """Raises ValueError if the file is damaged, or not a pack."""
    try:
        magic, count, checksum, flags = HEADER.unpack_from(data)
        index = data[HEADER.size:HEADER.size + GAME.size * count]
        found = checksum_of(FNV_BASIS, [flags, *(word for word, in struct.iter_unpack('>I', index))])
        if magic != MAGIC or len(index) != GAME.size * count or found != checksum:
            raise ValueError('not a pack of texts, or damaged')
        games = {}
        for key, offset, size in GAME.iter_unpack(index):
            body = data[offset + 4:offset + 4 + size]
            if len(body) != size or body[-1:] != b'\0' or int.from_bytes(data[offset:offset + 4], 'big') != checksum_of(FNV_BASIS, body):
                raise ValueError('the texts of a game are damaged')
            parts = body[:-1].decode().split('\0')
            games[key] = dict(zip(parts[0::2], parts[1::2]))
        return games
    except struct.error as error:
        raise ValueError('the pack ends too early') from error


def comes_first(data):
    return HEADER.unpack_from(data)[3] == COMES_FIRST


def other_region(games, code):
    """The texts of another version of a game. Homebrew all has the same code, so it has none."""
    keys = [code_key(code[:3] + region) for region in REGIONS] if code[1:3] != 'ED' else []
    return next((games[key] for key in keys if key in games), {})


def is_packed(games, root, path):
    """Whether the pack has exactly the text of a file. An empty one has a meaning of its own, and a text of an earlier folder can have lost."""
    with open(path, 'rb') as f:
        data = f.read()
    try:
        data.decode()
    except UnicodeDecodeError:
        return False
    key = folder_key(os.path.relpath(os.path.dirname(path), root))
    return games.get(key, {}).get(os.path.basename(path).lower()) == clean(data)


def delete(root, paths):
    """Hacks in rom/ keep their folder, because it also says that they have pictures of their own."""
    root = os.path.abspath(root)
    for path in paths:
        folder = os.path.dirname(os.path.abspath(path))
        os.remove(path)
        while folder != root and os.path.basename(os.path.dirname(folder)).lower() != 'rom' and not os.listdir(folder):
            os.rmdir(folder)
            folder = os.path.dirname(folder)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('metadata', nargs='*')
    parser.add_argument('-o', '--output', required=True)
    parser.add_argument('--delete', action='store_true', help='remove the files that are in the pack now')
    parser.add_argument('--first', action='store_true', help='the pack comes before the files in menu/metadata')
    options = parser.parse_args()

    found = [read_folder(folder) for folder in options.metadata]
    old, first = {}, options.first
    if os.path.exists(options.output):
        with open(options.output, 'rb') as f:
            data = f.read()
        try:
            old, first = read_pack(data), first or comes_first(data)
        except ValueError as error:
            sys.exit(f'{options.output}: {error}. Nothing was changed. Give another name, or delete it.')
    games = merge([old] + [texts for texts, _ in found])
    if not games:
        sys.exit('There are no texts in ' + ', '.join(options.metadata or [options.output]))
    data = write_pack(games, first)
    if read_pack(data) != games:
        sys.exit('The pack is not what was read. Nothing was changed.')
    save_file(options.output, data)
    with open(options.output, 'rb') as f:
        if f.read() != data:
            sys.exit(f'{options.output} is not what was written. No file was deleted.')

    print(f'{options.output}: {len(games)} games, {sum(len(paths) for _, paths in found)} files read, {len(data)} bytes' + (', comes first' if first else ''))
    if options.delete:
        kept = 0
        for root, (_, paths) in zip(options.metadata, found):
            packed = [path for path in paths if is_packed(games, root, path)]
            delete(root, packed)
            kept += len(paths) - len(packed)
        print('The packed files are deleted.' + (f' {kept} stay, because the pack does not have exactly what is in them.' if kept else ''))


if __name__ == '__main__':
    main()
