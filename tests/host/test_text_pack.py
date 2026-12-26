#!/usr/bin/env python3
"""Packs the texts of a small card and reads them again."""
import os
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'library')
sys.path.insert(0, TOOLS)
import make_library_index   # noqa: E402
import text_pack            # noqa: E402

INI = '[meta]\nname = {}\nrelease-date = Dec 24, 1998\ngenre = Racing\n'


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data.encode() if isinstance(data, str) else data)


def run(*arguments):
    subprocess.run([sys.executable, os.path.join(TOOLS, 'text_pack.py'), *arguments], check=True, stdout=subprocess.DEVNULL)


with tempfile.TemporaryDirectory() as root:
    card, newer, pack = f'{root}/card', f'{root}/newer', f'{root}/card/menu/texts.pack'
    metadata = f'{card}/menu/metadata'
    for region in 'EP':
        write(f'{metadata}/N/K/T/{region}/metadata.ini', INI.format('Kart'))
        write(f'{metadata}/N/K/T/{region}/trivia.txt', '- Pok\u00e9.\r\n+ Two.\r\n')
        write(f'{metadata}/N/K/T/{region}/hook.txt', 'Old.')
        write(f'{metadata}/N/K/T/{region}/notable.txt', 'Goes away.')
    write(f'{metadata}/N/K/T/E/boxart_front.png', 'picture')
    write(f'{metadata}/N/K/T/description.txt', 'For all.')
    write(f'{metadata}/rom/00000000AABBCCDD/hook.txt', 'A hack.')
    write(f'{metadata}/homebrew/Demo/metadata.ini', INI.format('Demo'))
    write(f'{newer}/N/K/T/E/hook.txt', 'New.')
    write(f'{newer}/N/K/T/E/notable.txt', '')
    run(metadata, newer, '-o', pack)
    with open(pack, 'rb') as f:
        data = f.read()
    games = text_pack.read_pack(data)
    ini = INI.format('Kart').rstrip()
    assert games == {
        text_pack.code_key('NKT'): {'description.txt': 'For all.'},
        text_pack.code_key('NKTE'): {'metadata.ini': ini, 'hook.txt': 'New.', 'trivia.txt': '- Pok\u00e9.\n+ Two.'},
        text_pack.code_key('NKTP'): {'metadata.ini': ini, 'hook.txt': 'Old.', 'notable.txt': 'Goes away.', 'trivia.txt': '- Pok\u00e9.\n+ Two.'},
        0xAABBCCDD: {'hook.txt': 'A hack.'}}
    assert text_pack.find(games, 'NKTJ') == games[text_pack.code_key('NKTE')] and not text_pack.find(games, 'NK2E')

    # Versions with the same texts share them.
    texts = {'metadata.ini': 'x' * 1000}
    assert len(text_pack.write_pack({1: texts, 2: texts})) < 1100

    # The list of games is the same with the files, with the pack, and with a file of the player on top.
    write(f'{card}/kart.z64', b'\x80\x37\x12\x40' + bytes(55) + b'NKTJ' + b'\0')
    before = make_library_index.write_index(*make_library_index.build(card, []))
    run(metadata, '-o', pack, '--delete')
    left = {os.path.relpath(os.path.join(folder, name), metadata).replace(os.sep, '/') for folder, _, names in os.walk(metadata) for name in names}
    assert left == {'N/K/T/E/boxart_front.png', 'rom/00000000AABBCCDD/hook.txt', 'homebrew/Demo/metadata.ini'}
    assert make_library_index.write_index(*make_library_index.build(card, [])) == before and b'Kart' in before
    write(f'{metadata}/N/K/T/J/metadata.ini', '[meta]\nname = My Kart\n')
    game = make_library_index.build(card, [])[0][0]
    assert game.title == 'My Kart' and game.genres == ['Racing'] and game.month_day == (12, 24)
