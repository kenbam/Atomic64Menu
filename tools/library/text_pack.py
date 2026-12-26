#!/usr/bin/env python3
"""text_pack.py METADATA [METADATA...] -o FILE [--delete]

Packs the texts of all games (metadata.ini and the .txt files next to it) into one file. Copy it to the card as menu/texts.pack.
METADATA is a folder like menu/metadata on a card. Files in a later one win, and an empty text there removes a text.
The menu prefers a file in menu/metadata to the one in the pack, so --delete removes the packed files from the folders.
"""
import argparse
import os
import re
import struct
import sys

# Same as in game_texts.c
MAGIC = 0x54585431      # "TXT1"
HEADER = struct.Struct('>IIII')
GAME = struct.Struct('>QII')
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
        return code_key(''.join(parts))
    return None


def clean(data):
    return data.decode('utf-8-sig', errors='replace').replace('\r', '').replace('\0', '').rstrip()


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


def write_pack(games):
    bodies, offsets, index = bytearray(), {}, bytearray()
    start = HEADER.size + GAME.size * len(games)
    for key in sorted(games):
        names = sorted(games[key], key=lambda name: (name != INI, name))
        body = b''.join(name.encode() + b'\0' + games[key][name].encode() + b'\0' for name in names)
        if len(body) > MAX_GAME_SIZE:
            raise ValueError(f'the texts for {key:016X} are too long')
        if body not in offsets:
            offsets[body] = start + len(bodies)
            bodies += body
        index += GAME.pack(key, offsets[body], len(body))
    checksum = 0x811C9DC5
    for word, in struct.iter_unpack('>I', index):
        checksum = (checksum ^ word) * 0x01000193 & 0xFFFFFFFF
    return HEADER.pack(MAGIC, len(games), checksum, 0) + bytes(index + bodies)


def read_pack(data):
    if len(data) < HEADER.size or HEADER.unpack_from(data)[0] != MAGIC:
        return {}
    games = {}
    for i in range(HEADER.unpack_from(data)[1]):
        key, offset, size = GAME.unpack_from(data, HEADER.size + GAME.size * i)
        parts = data[offset:offset + size].decode().split('\0')
        games[key] = dict(zip(parts[0::2], parts[1::2]))
    return games


def find(games, code):
    """The texts for a game code, or those of another region, like the menu."""
    regions = [code[3:]] + ([] if code[1:3] == 'ED' else list(REGIONS))
    return next((games[code_key(code[:3] + region)] for region in regions if code_key(code[:3] + region) in games), {})


def delete(paths):
    """Hacks in rom/ keep their folder, because it also says that they have pictures of their own."""
    for path in paths:
        folder = os.path.dirname(path)
        if os.path.basename(os.path.dirname(folder)).lower() == 'rom':
            continue
        os.remove(path)
        while os.path.basename(folder).lower() != 'metadata' and not os.listdir(folder):
            os.rmdir(folder)
            folder = os.path.dirname(folder)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('metadata', nargs='+')
    parser.add_argument('-o', '--output', required=True)
    parser.add_argument('--delete', action='store_true', help='remove the files that are in the pack now')
    options = parser.parse_args()

    found = [read_folder(folder) for folder in options.metadata]
    games = merge(texts for texts, _ in found)
    if not games:
        sys.exit('There are no texts in ' + ', '.join(options.metadata))
    data = write_pack(games)
    with open(options.output + '.tmp', 'wb') as f:
        f.write(data)
    os.replace(options.output + '.tmp', options.output)
    with open(options.output, 'rb') as f:
        if read_pack(f.read()) != games:
            sys.exit(f'{options.output} is not what was written. No file was deleted.')
    paths = [path for _, paths in found for path in paths]
    if options.delete:
        delete(paths)
    print(f'{options.output}: {len(games)} games, {len(paths)} files, {len(data)} bytes' + (', the files are deleted' if options.delete else ''))


if __name__ == '__main__':
    main()
