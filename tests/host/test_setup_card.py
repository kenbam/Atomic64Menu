#!/usr/bin/env python3
"""Sets up small cards with tools/setup_card.py, also odd ones, and checks what is on them."""
import contextlib
import hashlib
import io
import json
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import setup_card                                       # noqa: E402
import card as card_module                              # noqa: E402
import game_texts                                       # noqa: E402
import games                                            # noqa: E402
import manuals                                          # noqa: E402
import make_games_file                                  # noqa: E402
import text_pack                                        # noqa: E402
from card import ALLOWED, CardError, SetupCard          # noqa: E402
from save_file import save_file                         # noqa: E402
from make_cover_pack import key, read_pack              # noqa: E402
from make_games_file import group, read_game, write_json    # noqa: E402
from pictures import write_png                          # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ALL_GAMES = games.Games      # Test puts others in its place
WITHOUT_TEXTS = {'CMDJ'}     # The modem is no game
KART = {'name': 'Kart', 'publisher': 'Nintendo', 'developer': 'Nintendo', 'year': 1996, 'players': '1-4', 'genre': 'Racing',
        'hook': 'Go fast.', 'description': 'Karts go around a track.', 'trivia': '- One.\n- Two.', 'date': 'Dec 14, 1996'}
GAMES = [{'codes': {'NKTE': {}, 'NKTJ': {'year': 1997}}, **KART},
         {'codes': {'NTTE': {}}, 'name': 'Tetris', 'genre': 'Puzzle', 'hook': 'Blocks.', 'description': 'Blocks fall.'}]
CHEATS = '[00000000-00000001-C:45]\nName=Kart (U)\n\n$Infinite\\Lives\n8033B21D 0064\n'


def rom(code, number=1, order='z64', title=b'A GAME', built=''):
    data = bytearray(4096)
    if code == 'NMEN':
        built += ', knows marks in trivia'
    data[0x800:0x800 + len(built)] = built.encode()
    data[:4], data[0x10:0x18] = b'\x80\x37\x12\x40', number.to_bytes(8, 'big')
    data[0x20:0x34], data[0x3B:0x3F] = title.ljust(20), code.encode()
    if order == 'v64':
        data[0::2], data[1::2] = data[1::2], data[0::2]
    if order == 'n64':
        data = b''.join(data[i:i + 4][::-1] for i in range(0, len(data), 4))
    return bytes(data)


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def all_files(root):
    return {os.path.relpath(os.path.join(folder, name), root).replace(os.sep, '/'): read(os.path.join(folder, name))
            for folder, _, names in os.walk(root) for name in names}


class Test:
    def __init__(self, root):
        self.root = root
        self.card, self.pictures = os.path.join(root, 'card'), os.path.join(root, 'pictures')
        self.menu, self.cheats = os.path.join(root, 'menu.n64'), os.path.join(root, 'Cheats')
        os.makedirs(self.card)
        write(self.menu, rom('NMEN', 9))
        write(f'{self.cheats}/Kart.cht', CHEATS.encode())
        write(f'{self.pictures}/N/K/T/E/boxart_front.png', write_png([[(255, 0, 0)] * 150 for _ in range(100)]))
        write(f'{self.pictures}/Tetris [!].png', write_png([[(0, 0, 255)] * 300 for _ in range(200)]))
        write(f'{root}/games.json', write_json(GAMES).encode())
        load = setup_card.game_data.Games
        setup_card.game_data.Games = lambda: load(f'{root}/games.json', '')
        find_menu = setup_card.find_menu        # Without --menu it is the one next to the tool
        setup_card.find_menu = lambda option: find_menu(option or self.menu)

    def run(self, *options, result=0):
        sys.argv = ['setup_card.py', self.card, '--folder', *options]
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            assert setup_card.main() == result, output.getvalue()
        return output.getvalue()

    def path(self, name):
        return f'{self.card}/{name}'

    def clear(self):
        shutil.rmtree(self.card)
        os.makedirs(self.card)


def test_empty_card(test):
    assert 'no N64 games on the card yet' in test.run('--dry-run') and not os.listdir(test.card)
    test.run()
    assert read(test.path('sc64menu.n64')) == read(test.menu)
    assert not os.path.exists(test.path('menu/library.idx'))


def test_first_run(test):
    own = {'kart.z64': rom('NKTE'), 'New Folder/a/b/TETRIS [!].v64': rom('NTTE', 2, 'v64'), 'New Folder/kart copy.n64': rom('NKTE', 1, 'n64'),
           'Homebrew/Demo.z64': rom('NEDE', 3), 'Homebrew/broken.z64': b'', 'Pok\u00e9mon/K\u00e4rt (Japan).z64': rom('NKTJ', 4),
           'saves/kart.sav': b'save', 'menu/config.ini': b'[menu]\n', 'menu/history.ini': b'history', 'games.zip': b'PK', 'nes/a.nes': b'NES',
           'Playlists/Mine.m3u': b'/kart.z64\n', 'kart.datel.txt': b'80000000 0001 Mine\n'}
    for name, data in own.items():
        write(test.path(name), data)
    before = all_files(test.card)
    text = test.run('--pictures', test.pictures, '--dry-run')
    assert 'Nothing was changed' in text and 'is on the card' not in text and all_files(test.card) == before

    text = test.run('--pictures', test.pictures, '--cheats', test.cheats)
    after = all_files(test.card)
    assert all(after[name] == data for name, data in own.items())
    assert all(ALLOWED.fullmatch(name) for name in after.keys() - own.keys())
    assert '5 games found' in text and 'broken.z64' in text and 'games.zip' in text and 'neon64bu.rom (for 1 game)' in text
    assert text.count('Demo.z64') == 2      # No description and no cover
    texts = text_pack.read_pack(after['menu/texts.pack'])
    kart = texts[text_pack.code_key('NKTE')]
    assert 'release-year = 1996' in kart['metadata.ini'] and 'release-date = Dec 14, 1996' in kart['metadata.ini'] and kart['trivia.txt'] == '- One.\n- Two.'
    assert 'release-year = 1997' in texts[text_pack.code_key('NKTJ')]['metadata.ini'] and len(texts) == 3
    # The picture of the American version also goes to the Japanese one, and a large one is made smaller.
    assert after['menu/metadata/N/K/T/J/boxart_front.png'] == read(f'{test.pictures}/N/K/T/E/boxart_front.png')
    assert struct.unpack_from('>II', after['menu/metadata/N/T/T/E/boxart_front.png'], 16) == (158, 105)
    covers = read_pack(after['menu/covers.pack'])
    assert covers.keys() == {key(name) for name in own if name.endswith(('z64', 'v64', 'n64')) and name.split('/')[0] != 'Homebrew'}
    assert after['menu/library.idx'][:6] == b'LIB1\0\x1c' and 'Playlists/Start Here.m3u' in after
    assert 'Playlists/Surprise Me.m3u' in after and 'Playlists/Story Night.m3u' not in after     # None of its games
    # Only the copy has no cheats yet.
    assert b'8033B21D 0064' in after['New Folder/kart copy.datel.txt'] and 'Pok\u00e9mon/K\u00e4rt (Japan).datel.txt' not in after


def test_second_run(test):
    before = all_files(test.card)
    test.run('--pictures', test.pictures)
    assert all_files(test.card) == before

    # What the user changed or deleted stays that way. A new game gets everything.
    write(test.path('menu/metadata/N/K/T/E/hook.txt'), b'My own words.\n')
    write(test.path('Playlists/Couch Party Night.m3u'), b'/kart.z64\n')
    os.remove(test.path('Playlists/Start Here.m3u'))
    write(test.path('later.z64'), rom('NKTE', 7))
    write(test.path('menu/metadata/N/K/T/E/boxart_front.png'), read(f'{test.pictures}/Tetris [!].png'))
    text = test.run('--pictures', test.pictures)
    assert read(test.path('menu/metadata/N/K/T/E/hook.txt')) == b'My own words.\n' and 'menu/metadata/N/K/T/E/boxart_front.png' in text
    assert read(test.path('Playlists/Couch Party Night.m3u')) == b'/kart.z64\n' and not os.path.exists(test.path('Playlists/Start Here.m3u'))
    covers = read(test.path('menu/covers.pack'))
    assert key('later.z64') in read_pack(covers)
    write(test.path('menu/metadata/rom/0000000000000007/hook.txt'), b'Only a text for this ROM.\n')
    test.run('--pictures', test.pictures)
    assert read(test.path('menu/covers.pack')) == covers
    shutil.rmtree(test.path('menu/metadata/rom'))

    # Texts that somebody else packed stay, until the user deletes the file.
    ours, packed = read(test.path('menu/texts.pack')), text_pack.write_pack({text_pack.code_key('NKTE'): {'hook.txt': 'Packed.'}})
    write(test.path('menu/texts.pack'), packed)
    for _ in range(2):
        assert 'texts.pack is not from this tool' in test.run() and read(test.path('menu/texts.pack')) == packed
    os.remove(test.path('menu/texts.pack'))
    assert 'texts.pack' not in test.run() and read(test.path('menu/texts.pack')) == ours
    # A damaged one, one of an older version, and one of this tool that it doesn't remember are made new.
    for damaged in (b'', b'TXT1' + ours[4:], ours[:-1]):
        write(test.path('menu/texts.pack'), damaged)
        assert 'is made new' in test.run() and read(test.path('menu/texts.pack')) == ours
    write(test.path('menu/texts.pack'), text_pack.write_pack({text_pack.code_key('NKTE'): {'hook.txt': 'Older.'}}, text_pack.FROM_SETUP))
    os.remove(test.path('menu/setup.json'))
    assert 'texts.pack' not in test.run() and read(test.path('menu/texts.pack')) == ours


def test_other_menus(test):
    """No menu is replaced without a copy, and a newer one or one of unknown age only if the user says so."""
    def menu(day, number=1):
        return rom('NMEN', number, title=b'The menu', built=f'Menu build 2026-12-{day} 10:00:00 +00:00\n')
    test.clear()
    write(test.menu, menu(20))
    # Menus of somebody else, each with its own copy. The same one again needs no second copy.
    first, second = (rom('NOLD', number, title=b'OTHER') for number in (8, 9))
    for there, name in ((first, 'sc64menu-before.n64'), (second, 'sc64menu-before-2.n64'), (first, 'sc64menu-before.n64')):
        write(test.path('sc64menu.n64'), there)
        assert f'now menu/{name}' in test.run() and read(test.path(f'menu/{name}')) == there and read(test.path('sc64menu.n64')) == menu(20)
    assert not os.path.exists(test.path('menu/sc64menu-before-3.n64'))

    # A newer release that was copied by hand, with its texts
    texts = text_pack.write_pack({text_pack.code_key('NKTE'): {'hook.txt': 'Newer.'}}, text_pack.FROM_SETUP)
    before = all_files(test.path('menu'))
    write(test.path('sc64menu.n64'), menu(21))
    write(test.path('menu/texts.pack'), texts)
    text = test.run()
    assert 'is newer' in text and '--menu' in text and read(test.path('sc64menu.n64')) == menu(21) and read(test.path('menu/texts.pack')) == texts
    # The same after the newer tool wrote it
    write(test.menu, menu(21))
    test.run()
    write(test.menu, menu(20))
    assert 'is newer' in test.run() and read(test.path('sc64menu.n64')) == menu(21)
    assert all_files(test.path('menu')).keys() == before.keys()
    test.run('--menu', test.menu)
    assert read(test.path('sc64menu.n64')) == menu(20)
    # An older one that was copied by hand is updated, and a damaged one is made new. Both leave a copy.
    for number, there in enumerate((menu(19), menu(20, 2)), 3):
        write(test.path('sc64menu.n64'), there)
        test.run()
        assert read(test.path('sc64menu.n64')) == menu(20) and read(test.path(f'menu/sc64menu-before-{number}.n64')) == there
    # Without a date nobody knows
    unknown = rom('NMEN', 3, title=b'The menu')
    write(test.path('sc64menu.n64'), unknown)
    assert 'so it stays' in test.run() and read(test.path('sc64menu.n64')) == unknown
    test.run('--menu', test.menu)
    assert read(test.path('sc64menu.n64')) == menu(20) and read(test.path('menu/sc64menu-before-5.n64')) == unknown
    write(test.menu, rom('NMEN', 9))
    test.clear()


def test_older_menu_and_texts(test):
    """A menu that doesn't know the marks in the texts never gets them, whoever put it there and why it stayed."""
    old = rom('NOLD', built='Menu build 2026-12-01 10:00:00')
    find_menu, menu = setup_card.find_menu, read(test.menu)
    write(test.menu, rom('NMEN', 9, built='Menu build 2026-12-20 10:00:00'))
    test.clear()
    write(test.path('sc64menu.n64'), old)
    setup_card.find_menu = lambda option: None          # The tool alone, without a menu next to it
    assert 'is older than the texts' in test.run() and not os.path.exists(test.path('menu/texts.pack'))
    setup_card.find_menu = find_menu
    test.run()                                          # Both together
    assert read(test.path('sc64menu.n64')) != old and os.path.exists(test.path('menu/texts.pack'))
    write(f'{test.root}/old.n64', old)
    packed = text_pack.write_pack({text_pack.code_key('NKTE'): {'hook.txt': 'Older.'}}, text_pack.FROM_SETUP)
    write(test.path('menu/texts.pack'), packed)
    assert 'is older than the texts' in test.run('--menu', f'{test.root}/old.n64')
    assert read(test.path('sc64menu.n64')) == old and read(test.path('menu/texts.pack')) == packed
    write(test.path('sc64menu.n64'), old.replace(b'Menu build', b'No date   '))
    assert 'is older than the texts' in test.run() and read(test.path('menu/texts.pack')) == packed
    write(test.menu, menu)
    test.clear()


def test_files_that_cannot_be_read(test):
    """A menu or texts that are there and can't be read are not taken for missing ones."""
    test.clear()
    test.run()
    real = open
    for name in ('sc64menu.n64', 'menu/texts.pack'):
        before = all_files(test.card)

        def broken_open(path, *options, name=os.path.basename(name), **more):
            if os.path.basename(str(path)) == name and str(path).startswith(test.card):
                raise OSError(5, 'Input/output error')
            return real(path, *options, **more)
        card_module.open = broken_open
        text = test.run(result=1)
        del card_module.open
        assert f"{name} is on the card and can't be read" in text and all_files(test.card) == before, text
    test.clear()


def test_files_with_other_options(test):
    """Small covers and a list that somebody made with other options are still there after they are made new."""
    test.clear()
    write(test.path('kart.z64'), rom('NKTE'))
    test.run('--pictures', test.pictures)
    good = all_files(test.card)
    for name, copy in (('menu/library.idx', 'menu/library-before.idx'), ('menu/covers.pack', 'menu/covers-before.pack')):
        write(test.path(name), b'Other options')
        text = test.run('--pictures', test.pictures)
        assert copy in text and read(test.path(copy)) == b'Other options' and read(test.path(name)) == good[name]
        assert copy not in test.run('--pictures', test.pictures)
    # The menu changes the list too. Then no copy is needed.
    data = bytearray(good['menu/library.idx'])
    data[16 + 64 + 20:16 + 64 + 24] = b'abcd'       # The time of the only game
    write(test.path('menu/library.idx'), bytes(data))
    assert 'before' not in test.run('--pictures', test.pictures) and read(test.path('menu/library.idx')) == good['menu/library.idx']
    test.clear()


def test_damaged_files(test):
    """A file of this tool that the card damaged is made new. Of those that somebody else could have changed, a copy stays."""
    test.run('--pictures', test.pictures)
    os.remove(test.path('menu/library-before.idx'))         # From the run without setup.json
    good = all_files(test.card)
    copies = {'menu/library.idx': 'menu/library-before.idx', 'menu/covers.pack': 'menu/covers-before.pack', 'menu/texts.pack': None}
    for name, copy in copies.items():
        damaged = good[name][:100] + bytes([good[name][100] ^ 1]) + good[name][101:]
        write(test.path(name), damaged)
        text = test.run('--pictures', test.pictures)
        now, expected = all_files(test.card), {**good, copy: damaged} if copy else good
        assert now == expected, (name, [name for name in now.keys() | expected.keys() if now.get(name) != expected.get(name)])
        if copy:
            os.remove(test.path(copy))
    # A pixel of a cover, which the next run would take over
    write(test.path('menu/covers.pack'), good['menu/covers.pack'][:-600] + b'?' + good['menu/covers.pack'][-599:])
    test.run('--pictures', test.pictures)
    os.remove(test.path('menu/covers-before.pack'))
    assert all_files(test.card) == good

    # Whether the user changed a playlist or the card did, nobody knows. So it is named, and can be had again.
    name = 'Playlists/Surprise Me.m3u'
    write(test.path(name), good[name][:-1] + b'?')
    text = test.run('--pictures', test.pictures)
    assert name in text and '--playlists yes' in text and read(test.path(name)) != good[name]
    os.remove(test.path(name))
    test.run('--pictures', test.pictures)
    assert not os.path.exists(test.path(name))
    test.run('--pictures', test.pictures, '--playlists', 'yes')
    assert read(test.path(name)) == good[name]
    os.remove(test.path('Playlists/Start Here.m3u'))


def test_menu_that_was_there(test):
    """The same menu, copied by hand before the first run, is no menu of somebody else later."""
    test.clear()
    write(test.path('sc64menu.n64'), read(test.menu))
    assert 'is up to date' in test.run()
    write(test.menu, rom('NMEN', 11, built='Menu build 2026-12-20 10:00:00'))
    assert 'is updated' in test.run() and not os.path.exists(test.path('menu/sc64menu-before.n64'))
    test.clear()


def png_without_palette():
    raw = write_png([[(0, 0, 0)] * 134] * 400)      # 3 x 134 bytes a line are 402 pixels with a palette
    return raw[:16] + struct.pack('>IIBB', 402, 400, 8, 3) + raw[26:]


def test_damaged_pictures(test):
    """One bad picture costs only itself."""
    test.clear()
    good = read(f'{test.pictures}/N/K/T/E/boxart_front.png')
    bad = {'empty': b'', 'no size': good[:8] + good[33:], 'cut': good[:60], 'no pixels': good[:33], 'zero': good[:16] + bytes(8) + good[24:],
           'large': good[:16] + struct.pack('>II', 60000, 60000) + good[24:], 'text': b'hello', 'pixels': good[:60] + bytes(20) + good[80:]}
    for number, data in enumerate(bad.values()):
        write(test.path(f'{number}.z64'), rom('NKTE', 100 + number))
        write(test.path(f'menu/metadata/rom/{100 + number:016X}/boxart_front.png'), data)
    write(test.path('Tetris [!].z64'), rom('NTTE', 2))
    text = test.run('--pictures', test.pictures)
    assert 'Done.' in text and key('Tetris [!].z64') in read_pack(read(test.path('menu/covers.pack'))) and os.path.exists(test.path('menu/library.idx'))
    for number in range(len(bad)):
        assert f'{100 + number:016X}/boxart_front.png' in text, (number, text)

    # In a folder and in a zip of the user
    folder = os.path.join(test.root, 'bad pictures')
    bad['no palette'] = png_without_palette()
    for name, data in bad.items():
        write(f'{folder}/{name}.png', data)
        write(test.path(f'{name}.z64'), rom('ZZ' + name[:1].upper() + 'Z', len(name)))
    assert 'Done.' in test.run('--pictures', folder)
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, 'w') as target:
        for region in 'EP':
            target.writestr(f'metadata/N/T/T/{region}/boxart_front.png', good)
    normal, first = packed.getvalue(), packed.getvalue().index(b'PK\1\2')
    for place, value in ((8, 1), (10, 99)):      # Has a password, is packed in an unknown way
        data = bytearray(normal)
        data[first + place] = data[place - 2] = value
        write(f'{test.root}/bad.zip', bytes(data))
        for path in ('menu/metadata/N', 'menu/setup.json'):
            shutil.rmtree(test.path(path)) if os.path.isdir(test.path(path)) else os.path.exists(test.path(path)) and os.remove(test.path(path))
        text = test.run('--pictures', f'{test.root}/bad.zip')
        assert 'Done.' in text and 'Left out menu/metadata/N/T/T/E/boxart_front.png' in text, text
    test.clear()


def test_unreadable_files(test):
    """A game that can't be read, or has a name the menu can't show, is named and left out."""
    test.clear()
    write(test.path('good.z64'), rom('NKTE'))
    write(test.path('sector.z64'), rom('NTTE', 2))
    write(test.path('disk.ndd'), b'')
    write(test.path('name \udcff.z64'), rom('NTTE', 3))
    real = open

    def broken_open(path, *options, **more):
        if os.path.basename(str(path)) in ('sector.z64', 'disk.ndd', 'metadata.ini'):
            raise OSError(5, 'Input/output error')
        return real(path, *options, **more)
    write(test.path('menu/metadata/rom/0000000000000001/metadata.ini'), b'[meta]\nname=Never read\n')
    modules = [sys.modules[name] for name in ('setup_card', 'make_cover_pack', 'make_library_index', 'game_texts')]
    for module in modules:
        module.open = broken_open
    text = test.run('--pictures', test.pictures)
    for module in modules:
        del module.open
    index = read(test.path('menu/library.idx'))
    assert 'Done.' in text and "can't be read" in text and 'sector.z64' in text and 'name \udcff.z64' in text and 'disk.ndd' in text
    assert struct.unpack_from('>H', index, 6)[0] == 1 and b'good.z64' in index and b'sector' not in index
    assert read_pack(read(test.path('menu/covers.pack'))).keys() == {key('good.z64')}
    # The facts of the original don't stand in for those of one exact ROM that can't be read.
    assert b'Kart\0' not in index
    # On a terminal that knows only a few characters
    result = subprocess.run([sys.executable, setup_card.__file__, test.card, '--folder', '--menu', test.menu], check=False, capture_output=True,
                            env={**os.environ, 'PYTHONIOENCODING': 'ascii'})
    assert result.returncode == 0 and b'Done.' in result.stdout, result.stderr
    test.clear()


def test_names(test):
    """The title of a homebrew game becomes the name of a folder."""
    card = SetupCard(test.card)
    for title in ('C:foo', 'a\\b', 'what?', 'a*', '"a"', '<a>', 'a|b', 'dot.', 'space ', '..', '.', '', 'nul', 'Com1.x', 'a\nb'):
        for write_file in (card.write, card.put):
            try:
                write_file(f'menu/metadata/homebrew/{title}/boxart_front.png', b'')
                raise AssertionError(title)
            except ValueError:
                pass
    assert not os.listdir(test.card)
    test.clear()
    write(test.path('demo.z64'), rom('NEDE', 3, title=b'C:foo'))
    write(test.path('fine.z64'), rom('NEDE', 4, title=b'Null. Demo'))
    for title in ('C:foo', 'Null. Demo'):
        with contextlib.suppress(OSError):
            write(f'{test.root}/titles/homebrew/{title}/boxart_front.png', write_png([[(9, 9, 9)] * 9] * 9))
    packed = f'{test.root}/titles.zip'
    with zipfile.ZipFile(packed, 'w') as target:
        for title in ('C:foo', 'Null. Demo'):
            target.writestr(f'metadata/homebrew/{title}/boxart_front.png', write_png([[(9, 9, 9)] * 9] * 9))
    text = test.run('--pictures', packed)
    assert 'Left out menu/metadata/homebrew/C:foo' in text and os.path.exists(test.path('menu/metadata/homebrew/Null. Demo/boxart_front.png'))
    test.clear()


def test_interrupted_file(test):
    replace = os.replace

    def stop(*_):
        raise KeyboardInterrupt
    os.replace = stop
    with contextlib.suppress(KeyboardInterrupt):
        save_file(test.path('a'), b'new')
    os.replace = replace
    assert not os.listdir(test.card)


def test_right_disk(test):
    """The disk of the computer is refused, a card with folders of the same names is not."""
    for name in ('etc', 'System', 'Windows', 'Users'):
        os.makedirs(test.path(name))
    originals = os.path.ismount, card_module.file_system, card_module.disk_of
    os.path.ismount, card_module.file_system = lambda path: True, lambda path: 'exfat'
    try:
        card_module.check(os.path.expanduser('~'))
        raise AssertionError('the home folder is no card')
    except CardError as error:
        assert 'a disk of this computer' in str(error)
    card_module.disk_of = lambda path: 'card' if path == test.card else 'computer'
    card_module.check(test.card)
    os.path.ismount, card_module.file_system, card_module.disk_of = originals
    test.clear()


def test_stopped(test):
    """Whatever file it stops at, running it again gives the same card as one run."""
    test.run('--pictures', test.pictures)
    expected = all_files(test.card)
    own = ('Playlists/Mine.m3u', 'menu/metadata/N/K/T/E/hook.txt', 'menu/metadata/N/K/T/E/boxart_front.png')
    put, left = SetupCard.put, 0

    def stopping_put(card, relative, data):
        nonlocal left
        if relative != 'menu/setup.json':
            left -= 1
            if left == 0:
                raise KeyboardInterrupt
        put(card, relative, data)
    SetupCard.put = stopping_put
    for stop in range(1, 9):
        for name in expected:
            if name.startswith(('menu/metadata/', 'menu/setup.json', 'menu/library.idx', 'menu/texts.pack', 'menu/covers.pack', 'Playlists/')) and name not in own:
                os.remove(test.path(name))
        left = stop
        assert 'Nothing is broken' in test.run('--pictures', test.pictures, result=1)
        left = 0
        test.run('--pictures', test.pictures)
        # The playlists that were deleted above are not known to be deleted, because setup.json is gone too.
        now = all_files(test.card)
        assert now.keys() >= expected.keys() and not [name for name in now if name.endswith('.tmp')], now.keys() ^ expected.keys()
        assert all(now[name] == data for name, data in expected.items() if name.startswith(('menu/metadata/', 'menu/texts.pack')))
    SetupCard.put = put


def test_releases(root):
    """Every official game has a name, and the texts of the right game, in the pack as the menu reads it."""
    known = ALL_GAMES()
    packed = game_texts.GameTexts(lambda name: None)
    packed.pack = text_pack.read_pack(games.pack(known))
    without_texts = []
    with open(os.path.join(HERE, 'official_releases.txt'), encoding='utf-8') as f:
        releases = dict(line.rstrip('\n').split('\t') for line in f)
    for code, title in releases.items():
        expected = known.find(code)
        found = packed.facts(code, '0' * 16)
        assert expected and found.get('name') == expected['name'], (code, title)
        assert found.get('year') == expected.get('year'), (code, found, expected.get('year'))
        if not found.get('hook'):
            without_texts.append(code)
        assert found.get('hook') == expected.get('hook'), code
    assert set(without_texts) == WITHOUT_TEXTS, set(without_texts) ^ WITHOUT_TEXTS
    # The same letters are not always the same game.
    names = {code: known.find(code)['name'] for code in ('CPSJ', 'NPSJ', 'CP2J', 'NB5J', 'NNSX')}
    assert len(set(names.values())) == 5 and names['NNSX'] == 'HSV Adventure Racing!'
    assert 'Japanese' not in known.find('NTRP').get('warnings', '')

    # Only the first region that the menu looks at has to be complete.
    write(f'{root}/a.json', write_json([{'codes': {'NAAJ': {}, 'NBBE': {}}, 'name': 'A', 'hook': 'A hook.', 'description': 'Long.'}]).encode())
    write(f'{root}/b.json', json.dumps({'NAAP': {'name': 'B'}, 'NAAF': {'year': 1999}, 'NBBP': {'name': 'C'}, 'NCCP': {'like': 'NBBE'}}).encode())
    few = ALL_GAMES(f'{root}/a.json', f'{root}/b.json')
    assert few.changes == {'NAAF': {'year': 1999}, 'NBBP': {'name': 'C'}}
    packed.pack = text_pack.read_pack(games.pack(few))
    assert [(packed.facts(code, '0' * 16)['name'], packed.facts(code, '0' * 16)['hook']) for code in ('NAAP', 'NAAF', 'NBBP', 'NCCP')] == [
        ('B', 'A hook.'), ('B', 'A hook.'), ('C', 'A hook.'), ('A', 'A hook.')]


def test_downloads(test):
    """Without the box art, or with a broken download, everything else is still set up."""
    test.clear()
    write(test.path('kart.z64'), rom('NKTE'))
    write(test.path('hack.z64'), rom('NKTE', 0xD5, title=b'HACK'))
    write(test.path('demo.z64'), rom('NEDE', 3, title=b'DEMO'))
    pictures = setup_card.picture_data
    server, downloads = os.path.join(test.root, 'server'), os.path.join(test.root, 'downloads')
    red, blue = (write_png([[color] * 158 for _ in range(112)]) for color in ((255, 0, 0), (0, 0, 255)))
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, 'w') as target:
        for folder, picture in (('N/K/T/P', red), ('rom/00000000000000D5', blue), ('homebrew/DEMO', blue)):
            target.writestr(f'metadata/{folder}/boxart_front.png', picture)
    files = {pictures.PICTURES: packed.getvalue(), pictures.BOXES: b'BXP1' * 1000}
    pictures.HERE, pictures.EXTRAS_PAGE = downloads, pathlib.Path(server).as_uri()
    pictures.DOWNLOADS = {'release': '1', 'files': {name: [len(data), hashlib.sha256(data).hexdigest()] for name, data in files.items()}}

    def check(text, *missing):
        assert 'Done.' in text and os.path.exists(test.path('menu/library.idx')) and os.path.exists(test.path('menu/texts.pack'))
        for name in ('menu/metadata', 'menu/boxes.pack'):
            assert os.path.exists(test.path(name)) == (name not in missing), text
        left = [name for _, _, names in os.walk(downloads) for name in names if name.endswith('.part')]
        assert not left

    both = ('menu/metadata', 'menu/boxes.pack')
    check(test.run(), *both)
    text = test.run('--pictures', 'no')
    check(text, *both)
    assert 'No box art, as you chose. --pictures yes gets it.' in text and '--boxes' not in text
    text = test.run('--boxes', 'no', '--manuals', 'no')
    assert 'no folder' not in text
    assert 'No large pictures of the boxes, as you chose. --boxes yes gets them.' in text and '\nNo box art. --pictures yes gets it.' in text
    text = test.run('--pictures', 'yes', '--boxes', 'yes')      # Nothing there
    assert text.count('could not be downloaded') == 2 and text.count('goes on without it') == 2
    check(text, *both)
    for damaged in (lambda data: data[:-1], lambda data: data + b'x', lambda data: data[:50] + b'?' + data[51:], lambda data: b''):
        for name, data in files.items():
            write(f'{server}/releases/download/1/{name}', damaged(data))
        text = test.run('--pictures', 'yes', '--boxes', 'yes')
        assert text.count('is not the expected file') == 2
        check(text, *both)

    for name, data in files.items():
        write(f'{server}/releases/download/1/{name}', data)
    before = all_files(test.root)
    text = test.run('--pictures', 'yes', '--boxes', 'yes', '--dry-run')
    assert text.count('would be downloaded') == 2 and all_files(test.root) == before
    os.remove(f'{server}/releases/download/1/{pictures.BOXES}')
    check(test.run('--pictures', 'yes', '--boxes', 'yes'), 'menu/boxes.pack')
    assert read(test.path('menu/metadata/N/K/T/E/boxart_front.png')) == red
    assert read(test.path('menu/metadata/rom/00000000000000D5/boxart_front.png')) == blue
    assert read(test.path('menu/metadata/homebrew/DEMO/boxart_front.png')) == blue
    write(f'{server}/releases/download/1/{pictures.BOXES}', files[pictures.BOXES])
    check(test.run('--pictures', 'yes', '--boxes', 'yes'))
    assert read(test.path('menu/boxes.pack')) == files[pictures.BOXES]


    # The scans to read come with a release that has them, and only beside the other pack.
    files[pictures.LARGE_BOXES] = b'BXL1' * 2000
    pictures.DOWNLOADS['files'][pictures.LARGE_BOXES] = [8000, hashlib.sha256(files[pictures.LARGE_BOXES]).hexdigest()]
    write(f'{server}/releases/download/1/{pictures.LARGE_BOXES}', files[pictures.LARGE_BOXES])
    large = test.path('menu/boxes-large.pack')
    assert 'No scans of the boxes to read them. --box-scans yes gets them.' in test.run('--pictures', 'yes') and not os.path.exists(large)
    os.rename(test.path('menu/boxes.pack'), test.path('menu/boxes.old'))
    test.run('--boxes', 'no', '--box-scans', 'yes')
    assert not os.path.exists(large)
    os.rename(test.path('menu/boxes.old'), test.path('menu/boxes.pack'))
    test.run('--box-scans', 'yes')
    assert read(large) == files[pictures.LARGE_BOXES] and read(test.path('menu/boxes.pack')) == files[pictures.BOXES]

    # The same for the labels of cartridges, which need no other pack
    files[pictures.LABELS] = b'BXL1' * 1000
    pictures.DOWNLOADS['files'][pictures.LABELS] = [4000, hashlib.sha256(files[pictures.LABELS]).hexdigest()]
    write(f'{server}/releases/download/1/{pictures.LABELS}', files[pictures.LABELS])
    assert '--label-scans yes gets them.' in test.run('--pictures', 'yes') and not os.path.exists(test.path('menu/labels-large.pack'))
    test.run('--label-scans', 'yes')
    assert read(test.path('menu/labels-large.pack')) == files[pictures.LABELS]

    source = pictures.ZipPictures(f'{downloads}/download/{pictures.PICTURES}')
    fronts = {'N/K/T/E': 'E', 'N/K/T/P': 'P', 'N/T/R/J': 'J', 'N/G/R/E': 'G'}
    source.find = lambda folder: {'boxart_front': fronts[folder]} if folder in fronts else {}
    assert [source.find_game(*game)['boxart_front'] for game in (('NKTD',), ('NKTJ',), ('NTRP', 'NGRE'), ('NTRP',))] == ['P', 'E', 'G', 'J']

    # Neither is downloaded again, and the pack of somebody else stays.
    shutil.rmtree(server)
    assert 'could not' not in test.run('--pictures', 'yes', '--boxes', 'yes')
    write(test.path('menu/boxes.pack'), b'Mine')
    os.remove(test.path('menu/setup.json'))
    assert 'boxes.pack is damaged or not from this tool' in test.run('--boxes', 'yes') and read(test.path('menu/boxes.pack')) == b'Mine'
    assert 'boxes.pack' not in test.run('--boxes', 'yes')       # Said once
    os.remove(test.path('menu/boxes.pack'))
    test.run('--boxes', 'yes')
    assert read(test.path('menu/boxes.pack')) == files[pictures.BOXES]
    assert 'not a zip file' in test.run('--pictures', test.menu, result=1)
    test.clear()


def test_emulators(test):
    """Only for the games on the card, never in the place of one from the user, and nothing without the right download."""
    test.clear()
    emulators = setup_card.emulator_data
    server, downloads = os.path.join(test.root, 'emulator-server'), os.path.join(test.root, 'emulator-downloads')
    ours = {name: f'our {name}'.encode() for name in ('neon64bu.rom', 'sodium64.z64', 'smsPlus64.z64', 'atomic64genesis.z64', 'Press-F.z64')}
    before_ours = b'our sodium64 of last year'
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, 'w') as target:
        for name, data in {**ours, 'credits.txt': b'By others'}.items():
            target.writestr(f'menu/emulators/{name}', data)
    zipped, there = packed.getvalue(), f'{server}/releases/download/e/emulators.zip'
    hashed = lambda data: hashlib.sha256(data).hexdigest()
    emulators.HERE, emulators.HOME_PAGE = downloads, pathlib.Path(server).as_uri()
    emulators.DOWNLOAD = {'release': 'e', 'files': {'emulators.zip': [len(zipped), hashed(zipped)]},
                          'versions': {name: [hashed(data)] + [hashed(before_ours)] * (name == 'sodium64.z64') for name, data in ours.items()}, 'credits': [hashed(b'By others'), hashed(b'By others, last year')]}

    def on_card():
        folder = test.path('menu/emulators')
        return {name: read(f'{folder}/{name}') for name in os.listdir(folder)} if os.path.isdir(folder) else {}

    write(test.path('kart.z64'), rom('NKTE'))
    assert 'mulator' not in test.run()      # No games of other consoles
    write(test.path('nes/a.nes'), b'NES')
    write(test.path('gb/a.gb'), b'GB')
    text = test.run()
    assert 'No emulators. --emulators yes gets them.' in text and 'neon64bu.rom (for 1 game)' in text and not on_card()
    assert 'No emulators, as you chose.' in test.run('--emulators', 'no') and not on_card()
    assert 'could not be downloaded' in test.run('--emulators', 'yes') and not on_card()
    for damaged in (zipped[:-1], zipped + b'x', zipped[:40] + b'?' + zipped[41:], b''):
        write(there, damaged)
        text = test.run('--emulators', 'yes')
        assert 'is not the expected file' in text and 'Done.' in text and not on_card()
    write(there, zipped)
    before = all_files(test.root)
    assert 'emulators.zip would be downloaded' in test.run('--emulators', 'yes', '--dry-run') and all_files(test.root) == before

    test.run()      # Remembers nothing that nobody answered
    state = json.loads(read(test.path('menu/setup.json')))
    write(test.path('menu/setup.json'), json.dumps({**state, 'emulators': True}).encode())
    text = test.run()
    assert on_card() == {'neon64bu.rom': ours['neon64bu.rom'], 'credits.txt': b'By others'}
    assert 'gb.v64 (for 1 game)' in text and 'neon64bu.rom (for' not in text        # Ours has none for the Game Boy
    write(test.path('menu/emulators/atomic-gb.z64'), b'x')
    assert 'gb.v64 (for' not in test.run()      # It runs them too
    os.remove(test.path('menu/emulators/atomic-gb.z64'))
    os.remove(test.path('menu/emulators/neon64bu.rom'))
    test.run()
    assert 'neon64bu.rom' not in on_card()      # The user deleted it

    write(test.path('menu/emulators/sodium64.z64'), before_ours)
    write(test.path('menu/emulators/Press-F.z64'), b'Mine')
    write(test.path('menu/emulators/credits.txt'), b'By others, last year')     # Copied by hand
    assert 'Press-F.z64' not in test.run('--emulators', 'no')
    text = test.run('--emulators', 'yes')
    assert on_card() == {**ours, 'credits.txt': b'By others', 'Press-F.z64': b'Mine'}
    assert 'Press-F.z64 in menu/emulators is not from this tool and stays' in text
    shutil.rmtree(server)
    assert 'could not' not in test.run('--emulators', 'yes')        # Nothing is downloaded again
    write(test.path('menu/emulators/credits.txt'), b'My notes')
    os.remove(test.path('menu/emulators/neon64bu.rom'))
    text = test.run('--emulators', 'yes')
    assert on_card()['credits.txt'] == b'My notes' and on_card()['neon64bu.rom'] == ours['neon64bu.rom'] 
    os.remove(test.path('menu/emulators/sodium64.z64'))
    os.mkdir(test.path('menu/emulators/sodium64.z64'))      # Can't be read
    os.remove(test.path('menu/library.idx'))
    text = test.run('--emulators', 'yes')
    assert "sodium64.z64 is on the card and can't be read" in text and 'Done.' in text and os.path.exists(test.path('menu/library.idx'))
    assert "can't be read" not in test.run('--emulators', 'no')
    emulators.HERE = test.path('kart.z64')      # Not a folder
    os.remove(test.path('menu/emulators/neon64bu.rom'))
    text = test.run('--emulators', 'yes')
    assert 'emulators.zip could not be downloaded to' in text and 'Done.' in text
    test.clear()


def test_manuals(test):
    """Which ones fit the games is known without the programs that make them. Without those, the rest is still set up."""
    write(test.path('GoldenEye 007.z64'), rom('NGEE', 11))
    assert list(manuals.choose(test.card)) == ['007 - GoldenEye (USA)']
    write(test.path('menu/manuals/GoldenEye 007 (NGEE).manual'), b'')
    assert not manuals.choose(test.card)
    shutil.rmtree(test.path('menu/manuals'))
    path, os.environ['PATH'] = os.environ['PATH'], ''
    text = test.run('--manuals', 'yes')
    os.environ['PATH'] = path
    assert 'missing on this computer: ImageMagick, Poppler.' in text and 'Done.' in text
    os.remove(test.path('GoldenEye 007.z64'))
    test.run()


def test_full_card(test):
    free = SetupCard.free
    shutil.rmtree(test.path('menu/metadata'))
    SetupCard.free = lambda card: 0
    before = all_files(test.card)
    assert 'The card is full' in test.run('--pictures', test.pictures, result=1)
    after = all_files(test.card)
    assert {name for name in after if after[name] != before.get(name)} <= {'menu/setup.json'}
    SetupCard.free = lambda card: 1_300_000
    assert 'nearly full' in test.run('--pictures', test.pictures)
    assert os.path.exists(test.path('menu/texts.pack')) and not os.path.exists(test.path('menu/metadata/N/K/T/E/boxart_front.png'))
    SetupCard.free = free


def test_allowed():
    for name in ('kart.z64', 'saves/kart.sav', 'menu/config.ini', 'menu/history.ini', 'menu/emulators/gb.v64', 'menu/emulators/gbc.v64', 'menu/playtime.txt', 'Playlists/a.txt', 'menu/x.datel.txt'):
        assert not ALLOWED.fullmatch(name), name


def test_names_of_macos():
    platform, sys.platform = sys.platform, 'darwin'
    assert key('Pok\u0065\u0301mon.z64') == key('Pok\u00e9mon.z64')
    sys.platform = platform
    assert key('Pok\u0065\u0301mon.z64') != key('Pok\u00e9mon.z64')


def test_games_file(test, root):
    """The file that is made from a finished card has the same games again."""
    found, texts = {}, text_pack.read_pack(read(test.path('menu/texts.pack')))
    for code in ('NKTE', 'NKTJ', 'NTTE'):
        for name, text in texts[text_pack.code_key(code)].items():
            write(f'{root}/texts/{code}/{name}', text.encode())
        found[code] = read_game(f'{root}/texts/{code}')
    assert json.loads(write_json(group(found))) == GAMES

    # A folder for one exact ROM is packed with its check code.
    for folder in ('N/K/T/E', 'rom/00000000AABBCCDD'):
        write(f'{root}/finished/{folder}/metadata.ini', b'[meta]\nname=' + folder.encode() + b'\n')
    subprocess.run([sys.executable, make_games_file.__file__, f'{root}/finished', f'{root}/finished.json'], check=True, capture_output=True)
    packed = text_pack.read_pack(games.pack(ALL_GAMES(f'{root}/finished.json', '')))
    assert packed.keys() == {text_pack.code_key('NKTE'), 0xAABBCCDD} and 'rom/' in packed[0xAABBCCDD]['metadata.ini']


def main():
    with tempfile.TemporaryDirectory() as root:
        test = Test(root)
        test_allowed()
        test_names_of_macos()
        test_empty_card(test)
        test_first_run(test)
        test_games_file(test, root)
        test_releases(root)
        test_second_run(test)
        test_damaged_files(test)
        test_stopped(test)
        test_full_card(test)
        test_downloads(test)
        test_emulators(test)
        test_manuals(test)
        test_menu_that_was_there(test)
        test_other_menus(test)
        test_older_menu_and_texts(test)
        test_files_that_cannot_be_read(test)
        test_files_with_other_options(test)
        test_damaged_pictures(test)
        test_unreadable_files(test)
        test_names(test)
        test_interrupted_file(test)
        test_right_disk(test)


if __name__ == '__main__':
    main()
