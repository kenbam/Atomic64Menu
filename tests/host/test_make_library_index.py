#!/usr/bin/env python3
"""Makes the index of a small card and checks what is in it."""
import os
import struct
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'library'))
import make_library_index as tool   # noqa: E402
from game_texts import read_ini, read_month_day     # noqa: E402

META = '[meta]\nname = {}\nshort-desc = {}\nrelease-year = 1997\ngenre = {}\nplayers = {}\ndeveloper = {}\nseries = {}\n'


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data if isinstance(data, bytes) else data.encode())


def rom(code, check_code, order='big'):
    data = bytearray(64)
    data[:4] = b'\x80\x37\x12\x40'
    data[0x10:0x18] = struct.pack('>Q', check_code)
    data[0x3B:0x3F] = code
    if order == 'swapped':
        data[0::2], data[1::2] = data[1::2], data[0::2]
    return bytes(data)


def read(data):
    magic, facts_size, count, text_size, checksum = tool.HEADER.unpack_from(data)
    assert magic == tool.MAGIC and len(data) == 16 + (64 + 28) * count + text_size
    texts = data[16 + (64 + 28) * count:]
    text = lambda offset: texts[offset:texts.index(b'\0', offset)].decode()  # noqa: E731
    games = {}
    keys = []
    for i in range(count):
        f = tool.RECORD.unpack_from(data, 16 + 64 * i)
        keys.append(f[0])
        games[text(f[2])] = dict(index=i, check_code=f[1], title=text(f[3]), hook=text(f[4]), genres=text(f[5]), developer=text(f[6]),
                                 year=f[7], best=f[8], code=f[9], players=f[10:12], suggest=f[12], disk=f[13], similar=f[14:],
                                 facts=[text(offset) for offset in tool.FACTS.unpack_from(data, 16 + 64 * count + 28 * i)[:3]],
                                 flags=tool.FACTS.unpack_from(data, 16 + 64 * count + 28 * i)[5] & ~tool.KEEP_SUGGEST)
    assert keys == sorted(keys)
    return games


for date, expected in (('Nov 30, 1999', (11, 30)), ('1 December 1998', (12, 1)), ('1997-03-01', (3, 1)), ('1997-03', (3, 0)), ('March 1997', (3, 0)),
                       ('1997', (0, 0)), ('', (0, 0)), ('Q4 1997', (0, 0)), ('May 45, 1997', (5, 0)), ('1997-13-01', (0, 0))):
    assert read_month_day(date) == expected, date

# The menu reads the same table in tests/host/state/test_rom_info.c.
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'texts', 'metadata.txt'), encoding='utf-8') as table:
    for line in list(table)[1:]:
        ini, expected = line.rstrip('\n').split('\t')
        facts = {}
        read_ini(ini.replace('\\r', '\r').replace('\\n', '\n').replace('\\ufeff', '\ufeff'), facts)
        found = [str(facts.get(name, '')) for name in ('name', 'publisher', 'developer', 'genre', 'series', 'least', 'most', 'year')]
        assert '|'.join(found) == expected, line

with tempfile.TemporaryDirectory() as root:
    card, overlay = os.path.join(root, 'card'), os.path.join(root, 'overlay')
    write(f'{card}/USA/Kart (USA).z64', rom(b'NKTE', 1))
    write(f'{card}/EU/Karting (Europe).n64', rom(b'NKTP', 2, 'swapped'))
    write(f'{card}/USA/Kart 2.z64', rom(b'NDYE', 3))
    write(f'{card}/USA/Puzzle.z64', rom(b'NPZE', 4))
    write(f'{card}/JP/Text (Japan).z64', rom(b'NTXJ', 5))
    write(f'{card}/N64 - Aftermarket/Kart_Hack (v1).z64', rom(b'NKTE', 6))
    write(f'{card}/Hacks/Own.z64', rom(b'NKTE', 7))
    write(f'{card}/menu/metadata/rom/0000000000000007/metadata.ini', '[meta]\ntitle = My Hack\nauthor = Me\nyear = 2020\n')
    write(f'{card}/Disk (Japan).ndd', bytes(tool.DISK_CODE_OFFSET) + b'DMPJ')
    write(f'{card}/short.z64', b'')
    write(f'{card}/sc64menu.n64', b'')
    write(f'{card}/menu/skipped.z64', b'')
    write(f'{card}/menu/metadata/N/K/T/E/metadata.ini', META.format('Old', 'Old', 'Old', '1', 'Old', ''))
    for region in 'EP':
        write(f'{overlay}/menu/metadata/N/K/T/{region}/metadata.ini', META.format('Kart é', 'Fast.', 'Driving,Racing', '1-4', 'Rare', 'Kart'))
    write(f'{card}/menu/metadata/N/D/Y/E/metadata.ini', META.format('Kart 2', 'Faster.', 'Driving,Racing', '2', 'Rare', 'Kart'))
    write(f'{card}/menu/metadata/N/P/Z/metadata.ini', META.format('Puzzle', '', 'Puzzle', '1-2', 'Rare', ''))
    write(f'{card}/menu/metadata/N/T/X/J/metadata.ini', META.format('Text', '', 'Puzzle', '1', '', ''))
    write(f'{card}/Fun/Best.m3u', '\ufeff# best\nsd:/eu/karting (Europe).n64\n#EXT\n/USA/Puzzle.z64\r\nsd:/gone.z64\n')
    write(f'{card}/Playlists/Codes.m3u', '#SC64_VIEW=GRID\n#SC64_GAME=NXXE,NDYP Kart 2\n#SC64_GAME=NTX Not a code\n')
    write(f'{card}/Genres/All.m3u', 'sd:/USA/Kart 2.z64\n')

    games = read(tool.write_index(*tool.build(card, [overlay])))
    assert len(games) == 9, games.keys()
    kart, europe, hack = games['USA/Kart (USA).z64'], games['EU/Karting (Europe).n64'], games['N64 - Aftermarket/Kart_Hack (v1).z64']
    assert kart['facts'] == ['Driving,Racing', '', 'Kart']
    assert (kart['title'], kart['hook'], kart['genres'], kart['developer']) == ('Kart é', 'Fast.', 'Racing', 'Rare')
    assert (kart['year'], kart['code'], kart['check_code'], kart['players']) == (1997, b'NKTE', 1, (1, 4))
    # The European version belongs to the American one, a hack does not.
    assert europe['best'] == kart['index'] == kart['best'] and europe['check_code'] == 2
    assert hack['best'] == hack['index'] and hack['title'] == 'Kart Hack' and hack['players'] == (1, 4)
    assert (hack['developer'], hack['year'], hack['hook']) == ('', 0, '')
    # Its own facts stay. The kind of game comes from the original.
    own = games['Hacks/Own.z64']
    assert (own['title'], own['developer'], own['flags'], own['year'], own['genres']) == ('My Hack', 'Me', tool.DEVELOPER_UNKNOWN, 2020, 'Racing')
    assert kart['flags'] == 0
    # Games in a good playlist are suggested more, whatever version it lists. Japanese ones and unknown files are not.
    assert kart['suggest'] == games['USA/Kart 2.z64']['suggest'] == games['USA/Puzzle.z64']['suggest'] > 4
    assert games['JP/Text (Japan).z64']['suggest'] == games['short.z64']['suggest'] == games['Disk (Japan).ndd']['suggest'] == 0
    assert games['Disk (Japan).ndd']['disk'] == 1 and games['Disk (Japan).ndd']['code'] == b'DMPJ'
    assert games['USA/Kart 2.z64']['index'] in kart['similar'] and europe['similar'] == kart['similar']
