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
import unicodedata

from save_file import save_file

# Same as in game_texts.c
MAGIC = 0x54585432      # "TXT2"
HEADER = struct.Struct('>IIII')
GAME = struct.Struct('>QII')
COMES_FIRST = 1
FROM_SETUP = 2          # Made by tools/setup_card.py, which may replace it
FNV_BASIS = 0x811C9DC5
REGIONS = 'EPJUA'
MAX_GAME_SIZE = 64 * 1024
MAX_GAMES = 8192
INI = 'metadata.ini'
# Words of a title that say nothing about the game, as in facts.c
COMMON = set('the of and in to for is not on at with from new all 64 super world'.split())
CLUE_LENGTH = 150       # Longer ones don't fit under the box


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


def is_utf8(data):
    try:
        data.decode()
        return True
    except UnicodeDecodeError:
        return False


def decode(data):
    """Files from old Windows editors have another encoding. The menu can't show them, but the pack can."""
    return data.decode('utf-8-sig') if is_utf8(data) else data.decode('cp1252', errors='replace')


def clean(data, name):
    text = decode(data).replace('\r', '').replace('\0', '').rstrip()
    if name.lower() == 'trivia.txt':
        text = '\n'.join(sorted(text.split('\n'), key=lambda line: line.startswith('+ ')))    # Spoilers last
    return text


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
                    games.setdefault(key, {})[name.lower()] = clean(f.read(), name)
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


def key_name(key):
    return f'{key:016X}' if key >> 32 else key.to_bytes(4, 'big').rstrip(b'\0').decode('latin1')


def write_pack(games, flags=0):
    """Raises ValueError if the menu could not read it."""
    if len(games) > MAX_GAMES:
        raise ValueError(f'There are texts for {len(games)} games, and the menu can read {MAX_GAMES}.')
    bodies, offsets, index = bytearray(), {}, bytearray()
    start = HEADER.size + GAME.size * len(games)
    for key in sorted(games):
        names = sorted(games[key], key=lambda name: (name != INI, name))
        body = b''.join(name.encode() + b'\0' + games[key][name].encode() + b'\0' for name in names)
        if len(body) > MAX_GAME_SIZE:
            raise ValueError(f'The texts for {key_name(key)} are {len(body)} bytes long, and the menu can read {MAX_GAME_SIZE}.')
        if body not in offsets:
            offsets[body] = start + len(bodies)
            bodies += checksum_of(FNV_BASIS, body).to_bytes(4, 'big') + body
        index += GAME.pack(key, offsets[body], len(body))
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


def pack_flags(data):
    return HEADER.unpack_from(data)[3]


def other_region(games, code):
    """The texts of another version of a game. Homebrew all has the same code, so it has none."""
    keys = [code_key(code[:3] + region) for region in REGIONS] if code[1:3] != 'ED' else []
    return next((games[key] for key in keys if key in games), {})


def words_of(text):
    text = unicodedata.normalize('NFKD', text).encode('ascii', 'ignore').decode().lower()
    return re.findall('[a-z0-9]+', text)


def gives_away(clue, names):
    """A word of the title or the series in the clue, also with another ending or written as two words. None if there is none."""
    words = words_of(clue)
    pairs = [a + b for a, b in zip(words, words[1:])]
    for name in names:
        parts = words_of(name)
        for word in parts + [a + b for a, b in zip(parts, parts[1:]) if len(a + b) > 5]:
            if len(word) == 1 or word in COMMON:
                continue
            stem = word.removesuffix('s')
            if any(other.removesuffix('s') == stem or len(stem) > 4 and other.startswith(stem) for other in words) or len(word) > 5 and word in pairs:
                return word
    return None


def check_clues(games):
    """Returns a line for each clue of "Which game is this?" that is too long or says which game it is."""
    found = {}
    for texts in games.values():
        names = re.findall(r'^(?:name|series)[ \t]*=[ \t]*(.+)$', texts.get(INI, ''), re.M)
        for line in texts.get('trivia.txt', '').split('\n'):
            if not names or not line.startswith('? '):
                continue
            clue = line[2:].strip()
            word = gives_away(clue, names)
            if word or len(clue) > CLUE_LENGTH:
                found[f'{names[0]}: {f"has {word!r} in it" if word else "is too long"}: {clue}'] = True
    return list(found)


def is_packed(games, folders, own, root, path):
    """Whether a file can go: the pack has exactly its text, and no other folder has another one, which the next run would pack."""
    with open(path, 'rb') as f:
        data = f.read()
    key, name = folder_key(os.path.relpath(os.path.dirname(path), root)), os.path.basename(path).lower()
    text = clean(data, name)
    if not is_utf8(data) or not text:   # An empty file says that there is no text
        return False
    others = [texts[key][name] for texts in folders if texts is not own and name in texts.get(key, {})]
    return all(other == text for other in [games.get(key, {}).get(name), *others])


def delete(root, paths):
    """Hacks in rom/ keep their folder, because it also says that they have pictures of their own."""
    root = os.path.abspath(root)
    for path in paths:
        folder = os.path.dirname(os.path.abspath(path))
        os.remove(path)
        while folder != root and os.path.basename(os.path.dirname(folder)).lower() != 'rom' and not os.listdir(folder):
            os.rmdir(folder)
            folder = os.path.dirname(folder)


def pack_folders(roots, output, first, remove):
    """Raises ValueError with what is wrong, before anything is changed."""
    names = [os.path.normcase(os.path.realpath(root)) for root in roots]
    if len(set(names)) < len(names):
        raise ValueError('The same folder is there twice.')
    if missing := [root for root in roots if not os.path.isdir(root)]:
        raise ValueError(f'There is no folder {missing[0]}.')
    found = [read_folder(root) for root in roots]
    folders = [texts for texts, _ in found]
    old, flags = {}, COMES_FIRST if first else 0
    if os.path.exists(output):
        with open(output, 'rb') as f:
            data = f.read()
        try:
            old, flags = read_pack(data), flags | pack_flags(data) & COMES_FIRST
        except ValueError as error:
            raise ValueError(f'{output}: {error}. Nothing was changed. Give another name, or delete it.') from error
    games = merge([old] + folders)
    if not games:
        raise ValueError('There are no texts in ' + ', '.join(roots or [output]) + '.')
    data = write_pack(games, flags)
    if read_pack(data) != games:
        raise ValueError('The pack is not what was read. Nothing was changed.')
    os.makedirs(os.path.dirname(os.path.abspath(output)), exist_ok=True)
    save_file(output, data)
    with open(output, 'rb') as f:
        if f.read() != data:
            raise ValueError(f'{output} is not what was written. No file was deleted.')
    print(f'{output}: {len(games)} games, {sum(len(paths) for _, paths in found)} files read, {len(data)} bytes' + (', comes first' if flags & COMES_FIRST else ''))

    if clues := check_clues(games):
        print('These clues of "Which game is this?" may give the game away, or are too long. The menu leaves out most of them:')
        print(*(f'  {clue}' for clue in clues), sep='\n')

    if remove:
        kept = []
        for root, (texts, paths) in zip(roots, found):
            packed = [path for path in paths if is_packed(games, folders, texts, root, path)]
            delete(root, packed)
            kept += sorted(set(paths) - set(packed))
        print('The packed files are deleted.')
        if kept:
            print(f'{len(kept)} stay, because they are empty, in another encoding than UTF-8, or different in another folder.\n'
                  'In menu/metadata of a card they win over the pack, unless it was made with --first:')
            print(*(f'  {path}' for path in kept[:20]), *(['  ...'] if len(kept) > 20 else []), sep='\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('metadata', nargs='*')
    parser.add_argument('-o', '--output', required=True)
    parser.add_argument('--delete', action='store_true', help='remove the files that are in the pack now')
    parser.add_argument('--first', action='store_true', help='the pack comes before the files in menu/metadata')
    options = parser.parse_args()
    try:
        pack_folders(options.metadata, options.output, options.first, options.delete)
    except ValueError as error:
        sys.exit(str(error))
    except OSError as error:
        sys.exit(f'A file can\'t be read or written: {error}')


if __name__ == '__main__':
    main()
