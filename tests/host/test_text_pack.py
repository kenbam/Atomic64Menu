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


def run(*arguments, result=0, says=''):
    done = subprocess.run([sys.executable, os.path.join(TOOLS, 'text_pack.py'), *arguments], capture_output=True, check=False)
    assert done.returncode == result and b'Traceback' not in done.stderr, done.stderr.decode()
    assert says in (done.stdout + done.stderr).decode(), (done.stdout + done.stderr).decode()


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
    assert text_pack.other_region(games, 'NKTJ') == games[text_pack.code_key('NKTE')] and not text_pack.other_region(games, 'NK2E')
    assert not text_pack.other_region({text_pack.code_key('NEDE'): games[0xAABBCCDD]}, 'NEDP')
    assert text_pack.folder_key('n/k/t/e') == text_pack.code_key('NKTE')

    # Versions with the same texts share them.
    texts = {'metadata.ini': 'x' * 1000}
    assert len(text_pack.write_pack({1: texts, 2: texts})) < 1100

    # The list of games is the same with the files, with the pack, and with a file of the player on top.
    write(f'{card}/kart.z64', b'\x80\x37\x12\x40' + bytes(55) + b'NKTJ' + b'\0')
    before = make_library_index.write_index(*make_library_index.build(card, []))
    run(metadata, '-o', pack, '--delete')
    left = {os.path.relpath(os.path.join(folder, name), metadata).replace(os.sep, '/') for folder, _, names in os.walk(metadata) for name in names}
    assert left == {'N/K/T/E/boxart_front.png', 'homebrew/Demo/metadata.ini'} and os.path.isdir(f'{metadata}/rom/00000000AABBCCDD')
    assert make_library_index.write_index(*make_library_index.build(card, [])) == before and b'Kart' in before

    # A second run keeps the texts of the first, and stops at a file that it can't read.
    write(f'{metadata}/N/K/T/E/trivia.txt', '- Three.')
    run(metadata, '-o', pack, '--delete')
    with open(pack, 'rb') as f:
        data = f.read()
    again = text_pack.read_pack(data)
    assert again.pop(text_pack.code_key('NKTE'))['trivia.txt'] == '- Three.'
    assert again == {key: texts for key, texts in games.items() if key != text_pack.code_key('NKTE')}
    write(f'{metadata}/N/K/T/E/hook.txt', 'Not lost.')
    for damaged in (b'', b'x' * 100, data[:40], data[:-1], data[:20] + b'x' + data[21:]):
        write(pack, damaged)
        run(metadata, '-o', pack, '--delete', result=1)
        with open(pack, 'rb') as f:
            assert f.read() == damaged and os.path.exists(f'{metadata}/N/K/T/E/hook.txt')
        assert make_library_index.build(card, [])[0][0].title == 'kart'     # Like the menu, which ignores it
    write(pack, data)

    # Only what is exactly in the pack is deleted: no text that lost, none in another encoding, and no empty one.
    for name, text in (('hook.txt', b'Kept.'), ('trivia.txt', b'Pok\xe9mon'), ('notable.txt', b''), ('reception.txt', b'\xef\xbb\xbfGood.\r\n')):
        write(f'{root}/one/N/X/X/E/{name}', text)
    write(f'{root}/two/N/X/X/E/hook.txt', 'Wins.')
    write(f'{root}/two/N/X/X/E/reception.txt', 'Good.')
    write(f'{root}/two/N/X/X/E/notable.txt', 'Wins too.')
    # Again and again, also when a run stopped before it deleted the second copy of a text.
    for _ in range(3):
        run(f'{root}/one', f'{root}/two', '-o', f'{root}/two.pack', '--delete', says='5 stay' if _ == 0 else '')
        assert sorted(os.listdir(f'{root}/one/N/X/X/E')) == ['hook.txt', 'notable.txt', 'trivia.txt']
        assert sorted(os.listdir(f'{root}/two/N/X/X/E')) == ['hook.txt', 'notable.txt']
        write(f'{root}/two/N/X/X/E/reception.txt', 'Good.')
    with open(f'{root}/two.pack', 'rb') as f:
        assert text_pack.read_pack(f.read()) == {text_pack.code_key('NXXE'): {'hook.txt': 'Wins.', 'trivia.txt': 'Pok\u00e9mon', 'reception.txt': 'Good.', 'notable.txt': 'Wins too.'}}

    # What goes wrong is said in one line.
    run(f'{root}/one', f'{root}/one/', '-o', f'{root}/two.pack', '--delete', result=1, says='twice')
    run(f'{root}/none', '-o', f'{root}/two.pack', result=1, says='no folder')
    run(f'{root}/one', '-o', f'{root}/new/folder/one.pack')
    run(f'{root}/one', '-o', f'{root}/one', result=1, says="can't be read or written")
    write(f'{root}/long/N/X/X/E/hook.txt', 'x' * 70000)
    run(f'{root}/long', '-o', f'{root}/long.pack', '--delete', result=1, says='The texts for NXXE are 70')
    assert not os.path.exists(f'{root}/long.pack') and os.path.exists(f'{root}/long/N/X/X/E/hook.txt')
    try:
        text_pack.write_pack({key: {'hook.txt': 'x'} for key in range(1, 8194)})
        raise AssertionError('too many games')
    except ValueError:
        pass

    # Spoilers come last on the page of the game, everything else keeps its order.
    assert text_pack.clean(b'+ He dies\r\n- B\n+ She too\n? A\n', 'Trivia.txt') == '- B\n? A\n+ He dies\n+ She too'
    assert text_pack.clean(b'+ B\n- A', 'warnings.txt') == '+ B\n- A'

    # Clues that say which game it is
    for title, clue, found in [
        ("Yoshi's Story", "The studio's first game with a babysitter's job", None), ('GoldenEye 007', 'Golden Eye was a house', 'goldeneye'),
        ('Star Fox 64', 'StarFox came with a Rumble Pak', 'starfox'), ('Pok\u00e9mon Snap', 'A pokemon sat on it', 'pokemon'),
        ('Dance Dance', 'It is danceable', 'dance'), ('Quake II', 'Part 2, on 3 cartridges', None), ('Ridge Racer', 'It is a cartridge', None),
    ]:
        assert text_pack.gives_away(clue, [title]) == found, (title, clue)
    texts = {'metadata.ini': '[meta]\nname = Kirby 64\nseries = Kirby\n', 'trivia.txt': '- Kirby\n? Kirby\n? He is pink\n? ' + 'x' * 151}
    assert [clue[:20] for clue in text_pack.check_clues({1: texts, 2: texts})] == ["Kirby 64: has 'kirby", 'Kirby 64: is too lon']

    # Only folders inside the given one are removed.
    write(f'{root}/folder/Metadata copy/N/X/X/E/hook.txt', 'Gone.')
    run(f'{root}/folder/Metadata copy', '-o', f'{root}/other.pack', '--delete')
    assert os.listdir(f'{root}/folder/Metadata copy') == []

    write(f'{metadata}/N/K/T/J/metadata.ini', '[meta]\nname = My Kart\n')
    game = make_library_index.build(card, [])[0][0]
    assert game.title == 'My Kart'
