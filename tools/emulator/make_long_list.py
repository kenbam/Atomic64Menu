#!/usr/bin/env python3
"""make_long_list.py LIST OUT KB: a library.idx as long as an N64 without an Expansion Pak loads it, less so many KB.
The games of LIST and made-up ones."""

import re
import struct
import sys
from pathlib import Path

HEADER = struct.Struct('>IHHII')
GAME_SIZE = 64
FACTS_SIZE = 28     # In the memory, a list from an older tool also has all the facts
NO_GAME = 0xFFFF


def hash_words(data):
    value = 0x811C9DC5
    for word, in struct.iter_unpack('>I', data):
        value = (value ^ word) * 0x01000193 & 0xFFFFFFFF
    return value


def make_key(path):
    value = 0xCBF29CE484222325
    for byte in path:
        value = (value ^ byte) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return value


def main():
    source = (Path(__file__).parents[2] / 'src/menu/library_index.c').read_text()
    limit = int(re.search(r'#define LIST_MAX_4MB\s+\((\d+) \* 1024\)', source).group(1)) * 1024 - int(sys.argv[3]) * 1024

    data = Path(sys.argv[1]).read_bytes()
    magic, facts_size, count, text_size, _ = HEADER.unpack_from(data)
    facts_at = HEADER.size + count * GAME_SIZE
    texts_at = facts_at + count * facts_size
    texts = bytearray(data[texts_at:texts_at + text_size].rstrip(b'\0') + b'\0')
    games = [(bytearray(data[HEADER.size + i * GAME_SIZE:][:GAME_SIZE]), data[facts_at + i * facts_size:][:facts_size].ljust(FACTS_SIZE, b'\0')) for i in range(count)]

    while True:
        game = bytearray(games[len(games) % count][0])
        path = f'gone/made up game number {len(games):05d} (usa).z64'.encode()
        if (len(games) + 1) * (GAME_SIZE + FACTS_SIZE) + len(texts) + len(path) + 4 > limit:
            break
        struct.pack_into('>Q', game, 0, make_key(path))
        struct.pack_into('>I', game, 16, len(texts))
        struct.pack_into('>H', game, 38, NO_GAME)
        games.append((game, games[len(games) % count][1]))
        texts += path + b'\0'
    texts += bytes(-len(texts) % 4)

    # Games are sorted by key, and refer to others by their place.
    order = sorted(range(len(games)), key=lambda i: bytes(games[i][0][:8]))
    places = {game: place for place, game in enumerate(order)}
    for i, (game, _) in enumerate(games):
        best, = struct.unpack_from('>H', game, 38)
        struct.pack_into('>H', game, 38, places.get(best, places[i]))
        similar = struct.unpack_from('>8H', game, 48)
        struct.pack_into('>8H', game, 48, *(places.get(other, NO_GAME) for other in similar))
    body = b''.join(bytes(games[i][0]) for i in order) + b''.join(games[i][1] for i in order) + bytes(texts)
    Path(sys.argv[2]).write_bytes(HEADER.pack(magic, FACTS_SIZE, len(games), len(texts), hash_words(body)) + body)
    print(f'{len(games)} games, {len(body) / 1024:.1f} KB')


main()
