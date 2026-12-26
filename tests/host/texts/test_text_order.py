#!/usr/bin/env python3
"""test_text_order.py PRINT_TEXTS: puts texts in each combination of places, and compares the menu with the tools."""
import itertools
import os
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'library'))
import text_pack                    # noqa: E402
from game_texts import GameTexts    # noqa: E402

CHECK = '1122334455667788'


def places(code):
    """In their order. The key in the pack, or a folder."""
    path = '/'.join(code)
    return {
        'my-rom': f'menu/my-texts/{CHECK}',
        'rom': f'menu/metadata/rom/{CHECK}', 'packed-rom': int(CHECK, 16),
        'my-game': f'menu/my-texts/{code}',
        'game': f'menu/metadata/{path}', 'packed-game': text_pack.code_key(code),
        'all': f'menu/metadata/{path[:5]}', 'packed-all': text_pack.code_key(code[:3]),
        'packed-other': text_pack.code_key(code[:3] + 'P')}


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


def write_card(card, code, names, first):
    pack = {}
    os.makedirs(f'{card}/menu')
    os.symlink('.', f'{card}/X:')
    for name in names:
        place, ini = places(code)[name], f'[meta]\nname = {name}\nshort-desc = Short.\n'
        if isinstance(place, int):
            pack[place] = {'metadata.ini': ini.strip(), 'hook.txt': name}
        elif name == 'my-rom':      # Only removes a text
            write(f'{card}/{place}/hook.txt', '')
        else:
            write(f'{card}/{place}/metadata.ini', ini)
            write(f'{card}/{place}/hook.txt', name)
    if pack:
        with open(f'{card}/menu/texts.pack', 'wb') as f:
            f.write(text_pack.write_pack(pack, 2 | first))


def for_pc(data):
    """The same pack with the byte order of the PC, on which the menu's code runs here."""
    magic, count, _, flags = text_pack.HEADER.unpack_from(data)
    end = text_pack.HEADER.size + text_pack.GAME.size * count
    texts = bytearray(data[end:])
    for offset in {offset for _, offset, _ in text_pack.GAME.iter_unpack(data[text_pack.HEADER.size:end])}:
        texts[offset - end:offset - end + 4] = texts[offset - end:offset - end + 4][::-1]
    index = b''.join(struct.pack('=QII', *game) for game in text_pack.GAME.iter_unpack(data[text_pack.HEADER.size:end]))
    checksum = 0x811C9DC5
    for word in (flags, *(word for word, in struct.iter_unpack('=I', index))):
        checksum = (checksum ^ word) * 0x01000193 & 0xFFFFFFFF
    return struct.pack('=IIII', magic, count, checksum, flags) + index + texts


def expected(code, names, first):
    order = list(places(code))
    if first:       # The two of the same place change their order
        for i in (1, 4, 6):
            order[i:i + 2] = order[i + 1], order[i]
    if code[1:3] == 'ED':
        order.remove('packed-other')
    found = next((name for name in order if name in names and name != 'my-rom'), '')
    return found, '' if 'my-rom' in names else found


def main():
    combinations = [(names, first) for count in range(10) for names in itertools.combinations(places('NKTE'), count) for first in (False, True)]
    for code in ('NKTE', 'NEDE'):
        with tempfile.TemporaryDirectory() as root:
            cards = [f'{root}/{i}' for i in range(len(combinations))]
            for card, (names, first) in zip(cards, combinations):
                write_card(card, code, names, first)
            for card, (names, first) in zip(cards, combinations):
                name, _ = expected(code, names, first)
                texts = GameTexts(lambda path: found if os.path.exists(found := f'{card}/{path}') else None)     # noqa: B023
                assert texts.facts(code, CHECK).get('name', '') == name, (code, names, first)
                if os.path.exists(pack := f'{card}/menu/texts.pack'):
                    with open(pack, 'r+b') as f:
                        data = for_pc(f.read())
                        f.seek(0)
                        f.write(data)

            output = subprocess.run([sys.argv[1], code, CHECK, *cards], capture_output=True, text=True, check=True).stdout.splitlines()
            assert len(output) == len(cards)
            for line, (names, first) in zip(output, combinations):
                name, hook = expected(code, names, first)
                assert line == f'{name}|{hook}|{name}|{hook}', (code, names, first, line)


if __name__ == '__main__':
    main()
