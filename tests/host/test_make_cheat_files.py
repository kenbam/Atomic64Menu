#!/usr/bin/env python3
"""Makes the cheat files of a small card from a small database and checks them."""
import json
import os
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'cheats')
sys.path.insert(0, TOOLS)
from cheat_codes import Cheat, problem, read_list, read_note, write_list   # noqa: E402
from cheat_names import plain_name                  # noqa: E402
from old_lists import same_version                  # noqa: E402
import check_addresses                              # noqa: E402
import project64                                    # noqa: E402

DATABASE = r"""[00000000-00000001-C:45]
Name=Test Game (U) (V1.0)

$[Slot A Codes]\Have All\120 Stars
80207723 0001

$Infinite\Lives
8033B21D 0064

$Lives Too
8033B21D 0064

$Mod Section\Back Zone\Part 1\2 players
80100000 0001
$Mod Section\Back Zone\Part 2\2 players
80100001 0002

$Player 2\Weapon Modifier
D0100000 0001
81100010 00??
00 None
01 Sword
02 Big Sword

$Debug Mode
80100020 00??
00 Off
01 On

$Item\Slot 1
80100030 00??
01 Key
$Item\Slot 2
80100031 00??
01 Key
$Item\Slot 3
80100032 00??
01 Key

$Press GS\Fly
89100000 0001

$Same Name
80100040 0001
$Same Name
80100041 0001

$Bad For The Game
80100050 0001

$Did Not Move
80100060 0001

$All Keys
Note=Only put this on once you are in the lobby, or it will crash the game.
80100070 0001

[00000000-00000002-C:45]
Name=Test Game (U) (V1.1)

$Infinite\Lives
8033B2CD 0064

$Did Not Move
80100060 0001
"""


def rom(check_code, order='big'):
    data = bytearray(64)
    data[:4] = b'\x80\x37\x12\x40'
    data[0x10:0x18] = struct.pack('>Q', check_code)
    data[0x3B:0x3F] = b'NTGE'
    if order == 'swapped':
        data[0::2], data[1::2] = data[1::2], data[0::2]
    return bytes(data)


def names_and_codes(path):
    with open(path, encoding='utf-8') as f:
        text = f.read()
    assert all(line.startswith(': ') or not line for line in text.split('\n'))
    return {cheat.name: cheat.codes for cheat in read_list(text)}


def check_notes():
    cheats = [Cheat('Lives', [(0x80100000, 9)])]
    text = write_list(cheats, 'Stops in level 3.')
    assert text.startswith('# note: Stops in level 3.\n\n: 80100000') and read_note(text) == 'Stops in level 3.'
    assert [cheat.name for cheat in read_list(text)] == ['Lives']
    assert read_note(write_list(cheats)) == read_note(write_list(cheats) + '# note: Too late\n') == read_note('# notes: x\n#\nnote: x\n') == ''
    notes = project64.read_notes()
    assert notes and set(notes) <= set(project64.read_corrections())
    with tempfile.TemporaryDirectory() as folder:
        for note, is_right in (('a' * 51, True), ('a' * 52, False), ('Caf\u00e9', False)):
            path = os.path.join(folder, 'notes.txt')
            with open(path, 'w', encoding='utf-8') as f:
                f.write(f'[0123456789ABCDEF] Game\nnote {note}\n')
            try:
                assert project64.read_notes(path) == {'0123456789ABCDEF': note} and is_right
            except ValueError:
                assert not is_right


def main():
    check_notes()
    names = {
        r'Pac-Man\Infinite\Lives\Player 1': 'Infinite Lives, Pac-Man, Player 1', r'Infinite\Ammo (All Levels)': 'Infinite Ammo',
        r'Bottles\Bottle 1 Modifier': 'Bottle 1', r'Donkey Kong\All Golden Bananas\DK Isle': 'All Golden Bananas, DK Isle, Donkey Kong',
        r'Story Mode\Always Get Pacifist (60,000 Points)': 'Story Mode, Always Get Pacifist (60,000 Points)', r'Warp (V1.1)': 'Warp',
    }
    for path, name in names.items():
        assert plain_name(path) == name, plain_name(path)

    for codes, game, reason in (
        ([(0x8033B21D, 1)], 'NSM', None),
        ([(0x50000402, 1), (0xD0100000, 1), (0x80100000, 1)], 'NSM', 'repeats something other than a write'),
        ([(0xD0100000, 1)], 'NSM', 'incomplete'),
        ([(0x81400000, 1), (0x81100000, 1)], 'NSM', None),
        ([(0x85300000, 1)], 'NSM', None),
        ([(0x81800000, 1)], 'NSM', 'past the end of the memory'),
        ([(0x807C5C00, 1)], 'NSM', 'in the cheat engine'),
        ([(0x807C5C00, 1)], 'NDO', None),
        ([(0x80000180, 1)], 'NSM', 'in the exception vectors'),
        ([(0xF1700000, 1)], 'NSM', 'in the part that starts the cheat engine'),
        ([(0x50006402, 1), (0x81100000, 1)], 'NDO', 'too large'),
        ([(0x04100000, 1)], 'NSM', 'code type without support'),
    ):
        assert problem(Cheat('x', codes), game) == reason, (codes, problem(Cheat('x', codes), game))

    # A merged list: the first code of each name is for V1.0, the second for V1.1
    old = [Cheat(name, [(0x80100000 + version * 0x1000 + i * 4, 1)]) for version in (0, 1) for i, name in enumerate('ABCDEF')]
    known = [Cheat(name, [(0x80101000 + i * 4, 1)]) for i, name in enumerate(('One', 'Two', 'Three'))]
    assert [(c.name, c.codes) for c in same_version(known, old)] == [(name, [(0x80101000 + i * 4, 1)]) for i, name in enumerate('DEF', 3)]
    assert not same_version([Cheat('One', [(0x80102000, 1)])], old)

    with tempfile.TemporaryDirectory() as folder:
        card, database, out = (os.path.join(folder, name) for name in ('card', 'database', 'out'))
        os.makedirs(os.path.join(card, 'USA'))
        os.makedirs(database)
        with open(os.path.join(database, 'Test Game.cht'), 'w', newline='\r\n') as f:
            f.write(DATABASE)
        for name, data in (('One.z64', rom(1)), ('Two.v64', rom(2, 'swapped')), ('Three.z64', rom(3)), ('Four.z64', rom(4))):
            with open(os.path.join(card, 'USA', name), 'wb') as f:
                f.write(data)
        with open(os.path.join(card, 'USA', 'Three.datel.txt'), 'w') as f:
            f.write(': 80100000 0001 A\n: 80100000 0002 A\n')
        checked = os.path.join(folder, 'checked.json')
        with open(checked, 'w') as f:
            json.dump({'0000000000000001': {'leave_out': [[[0x80100050, 1]]]}, '0000000000000003': {'add': [{'name': 'A', 'codes': [[0x80100000, 2]]}]}}, f)
        tool = [sys.executable, '-B', os.path.join(TOOLS, 'make_cheat_files.py'), card, database]
        assert subprocess.run([*tool, os.path.join(out, '..', 'card')], stderr=subprocess.DEVNULL).returncode == 2
        report = os.path.join(folder, 'report.tsv')
        subprocess.run([*tool, out, '--checked', checked, '--report', report], check=True, stdout=subprocess.DEVNULL)

        assert names_and_codes(os.path.join(out, 'USA', 'One.datel.txt')) == {
            'All 120 Stars, File A': [(0x80207723, 1)], 'Infinite Lives': [(0x8033B21D, 0x64)], 'Back Zone, 2 players': [(0x80100000, 1), (0x80100001, 2)],
            'Weapon, Player 2: Sword': [(0xD0100000, 1), (0x81100010, 1)], 'Weapon, Player 2: Big Sword': [(0xD0100000, 1), (0x81100010, 2)],
            'Debug Mode': [(0x80100020, 1)], 'Same Name': [(0x80100040, 1)], 'Same Name (2)': [(0x80100041, 1)],
        }, names_and_codes(os.path.join(out, 'USA', 'One.datel.txt'))
        assert names_and_codes(os.path.join(out, 'USA', 'Two.datel.txt')) == {'Infinite Lives': [(0x8033B2CD, 0x64)]}
        assert names_and_codes(os.path.join(out, 'USA', 'Three.datel.txt')) == {'A': [(0x80100000, 2)]}
        assert not os.path.exists(os.path.join(out, 'USA', 'Four.datel.txt'))

        corrections = os.path.join(folder, 'corrections.txt')
        with open(corrections, 'w') as f:
            f.write('[0000000000000001] One\nwithout 8033B21D\nwithout 80123456\nwithout 80100020\nagain 8033B21D 0064 Infinite Lives\n'
                    '80100020 0001 Debug\n80800000 0001 Too Far\nagain 80100060 0001 New\n[0000000000000002] Two\nwithout any cheat\n[0000000000000003] Three\nwithout 80100000\n')
        printed = subprocess.run([*tool, os.path.join(folder, 'corrected'), '--checked', checked, '--corrections', corrections],
                                 check=True, stdout=subprocess.PIPE, text=True).stdout
        assert [line.split(': ')[1] for line in printed.splitlines() if line.startswith('corrections.txt, ')] == [
            'no cheat starts with 80123456',
            '"Debug" is the same as a cheat left out above. If it has to stay, write "again" before it',
            'can\'t use the correction "Too Far"', '"New" is new, take away "again"'], printed
        one = names_and_codes(os.path.join(folder, 'corrected', 'USA', 'One.datel.txt'))
        assert [name for name in one if name in ('Infinite Lives', 'Debug', 'New', 'Too Far', 'Debug Mode')] == ['Infinite Lives', 'Debug', 'New'], one
        assert one['Infinite Lives'] == [(0x8033B21D, 0x64)]
        assert not os.path.exists(os.path.join(folder, 'corrected', 'USA', 'Two.datel.txt'))
        # The cheat of the old list is out as well
        assert not os.path.exists(os.path.join(folder, 'corrected', 'USA', 'Three.datel.txt'))

        # Without a result no game gets a file, and the old list of Three stays on the card
        results = os.path.join(folder, 'results.jsonl')
        open(results, 'w').close()
        choose = [sys.executable, '-B', os.path.join(TOOLS, 'choose_cheats.py'), out, report, os.path.join(folder, 'chosen'), '--results', results]
        printed = subprocess.run(choose, check=True, stdout=subprocess.PIPE, text=True).stdout
        assert printed.splitlines()[1:] == ['  USA/Three (nothing to choose)'], printed
        assert not os.path.exists(os.path.join(folder, 'chosen'))


def test_corrections():
    def game(name, *cheats):
        entries = []
        for path, address in cheats:
            entries.append(project64.Entry(path))
            entries[-1].codes.append((address, '0001'))
        return name, entries

    def names(entries):
        return [entry.path for entry in entries]

    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'corrections.txt')
        with open(path, 'w') as f:
            f.write('# A comment\n[0000000000000003] Two (V1.1)\nwithout 80100000   # writes over code\nD0100020 0001 Infinite Health\n80100030 0064\n')
        copied = ('Health', 0x80100000), ('Lives', 0x80100010)
        games = {'0000000000000001': game('One (V1.0)', *copied), '0000000000000002': game('Two (V1.0)', *copied),
                 '0000000000000003': game('Two (V1.1)', *copied)}
        project64.corrected(games, path)
        assert names(games['0000000000000001'][1]) == ['Health', 'Lives']
        assert names(games['0000000000000002'][1]) == []
        assert names(games['0000000000000003'][1]) == ['Infinite Health', 'Lives']
        assert games['0000000000000003'][1][0].codes == [(0xD0100020, '0001'), (0x80100030, '0064')]
    project64.read_corrections()


def test_addresses():
    code = struct.pack('>64I', *(0x24020000 | i << 16 & 0x1F0000 | i for i in range(64)))       # addiu
    memory = bytes(0x400) + code + struct.pack('>64f', *range(400, 464)) + bytes(0x400)
    assert check_addresses.check(Cheat('Value', [(0x80000483, 0xFF)]), [memory]) == 'value'
    assert check_addresses.check(Cheat('Nothing instead', [(0x81000480, 0x2400)]), [memory]) == 'instruction'
    assert check_addresses.check(Cheat('Floats', [(0x81000580, 0x3F80)]), [memory]) is None
    assert check_addresses.check(Cheat('Empty', [(0x80000100, 1)]), [memory, bytes(0x800)]) is None
    # A write above the memory of the dump
    assert check_addresses.check(Cheat('Above', [(0x81000480, 0x2400), (0x81700000, 1)]), [memory]) == 'value'


if __name__ == '__main__':
    main()
    test_corrections()
    test_addresses()
