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
import game_texts                                       # noqa: E402
import games                                            # noqa: E402
import manuals                                          # noqa: E402
import make_games_file                                  # noqa: E402
import text_pack                                        # noqa: E402
from card import ALLOWED, SetupCard                     # noqa: E402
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


def rom(code, number=1, order='z64', title=b'A GAME'):
    data = bytearray(4096)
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

    def run(self, *options, result=0):
        sys.argv = ['setup_card.py', self.card, '--folder', '--menu', self.menu, *options]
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
    assert after['menu/library.idx'][:6] == b'LIB1\0\x10' and 'Playlists/Start Here.m3u' in after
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

    # Another menu is kept once, a newer one replaces ours.
    write(test.path('sc64menu.n64'), rom('NOLD', 8))
    test.run()
    assert read(test.path('menu/sc64menu-before.n64')) == rom('NOLD', 8)
    write(test.menu, rom('NMEN', 10))
    test.run()
    assert read(test.path('sc64menu.n64')) == rom('NMEN', 10) and read(test.path('menu/sc64menu-before.n64')) == rom('NOLD', 8)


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
    pictures.HERE, pictures.HOME_PAGE = downloads, pathlib.Path(server).as_uri()
    pictures.DOWNLOADS = {'release': '1', 'files': {name: [len(data), hashlib.sha256(data).hexdigest()] for name, data in files.items()}}

    def check(text, *missing):
        assert 'Done.' in text and os.path.exists(test.path('menu/library.idx')) and os.path.exists(test.path('menu/texts.pack'))
        for name in ('menu/metadata', 'menu/boxes.pack'):
            assert os.path.exists(test.path(name)) == (name not in missing), text
        left = [name for _, _, names in os.walk(downloads) for name in names if name.endswith('.part')]
        assert not left

    both = ('menu/metadata', 'menu/boxes.pack')
    check(test.run(), *both)
    check(test.run('--pictures', 'no'), *both)
    text = test.run('--pictures', 'yes', '--boxes', 'yes')      # Nothing there
    assert text.count('could not be downloaded') == 2 and text.count('goes on without it') == 2
    check(text, *both)
    for damaged in (lambda data: data[:-1], lambda data: data + b'x', lambda data: data[:50] + b'?' + data[51:], lambda data: b''):
        for name, data in files.items():
            write(f'{server}/releases/download/1/{name}', damaged(data))
        text = test.run('--pictures', 'yes', '--boxes', 'yes')
        assert text.count('is not the expected file') == 2
        check(text, *both)

    write(f'{server}/releases/download/1/{pictures.PICTURES}', files[pictures.PICTURES])
    check(test.run('--pictures', 'yes', '--boxes', 'yes'), 'menu/boxes.pack')
    assert read(test.path('menu/metadata/N/K/T/E/boxart_front.png')) == red
    assert read(test.path('menu/metadata/rom/00000000000000D5/boxart_front.png')) == blue
    assert read(test.path('menu/metadata/homebrew/DEMO/boxart_front.png')) == blue
    write(f'{server}/releases/download/1/{pictures.BOXES}', files[pictures.BOXES])
    check(test.run('--pictures', 'yes', '--boxes', 'yes'))
    assert read(test.path('menu/boxes.pack')) == files[pictures.BOXES]

    source = pictures.ZipPictures(f'{downloads}/download/{pictures.PICTURES}')
    fronts = {'N/K/T/E': 'E', 'N/K/T/P': 'P', 'N/T/R/J': 'J', 'N/G/R/E': 'G'}
    source.find = lambda folder: {'boxart_front': fronts[folder]} if folder in fronts else {}
    assert [source.find_game(*game)['boxart_front'] for game in (('NKTD',), ('NKTJ',), ('NTRP', 'NGRE'), ('NTRP',))] == ['P', 'E', 'G', 'J']

    # Neither is downloaded again, and the pack of somebody else stays.
    shutil.rmtree(server)
    assert 'could not' not in test.run('--pictures', 'yes', '--boxes', 'yes')
    write(test.path('menu/boxes.pack'), b'Mine')
    os.remove(test.path('menu/setup.json'))
    test.run('--boxes', 'yes')
    assert read(test.path('menu/boxes.pack')) == b'Mine'
    assert 'not a zip file' in test.run('--pictures', test.menu, result=1)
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
    for name in ('kart.z64', 'saves/kart.sav', 'menu/config.ini', 'menu/history.ini', 'menu/playtime.txt', 'Playlists/a.txt', 'menu/x.datel.txt'):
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
        test_stopped(test)
        test_full_card(test)
        test_downloads(test)
        test_manuals(test)


if __name__ == '__main__':
    main()
