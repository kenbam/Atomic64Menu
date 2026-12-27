#!/usr/bin/env python3
"""The menu and the cheat tools have to read a cheat file the same way."""
import os
import random
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '..', '..', 'tools', 'cheats'), os.path.join(HERE, 'cheat_programs')]
from cheat_codes import problem, read_list, read_note   # noqa: E402
from compare import TREE, cheats, notes         # noqa: E402

LINES = os.path.join(HERE, 'cheat_programs', 'cheat_lines.txt')
EXPECTED = {
    'After a byte order mark': 1, 'Next name': 1, 'Not cut by stars': 1, 'After stars': 1, 'Placeholders only are a text': 1,
    'Not cut by zeros': 1, 'After zeros': 1, 'Repeater': 2, 'First part': 2, 'Third part': 1, 'Condition': 2, 'With a comment': 2,
    '80100017 0001': 1, 'Spaces and tabs': 2, 'Name right after it': 1, 'Not broken by a named one': 1, 'Next after it': 1, 'Name after that': 1, 'Same name': 2, 'Address past the memory': 1,
}


# Files are made of these
PIECES = [
    b'# note:', b'#note: ', b' \t#\tNOTE:\t', b'note:', b'# notes:', b'; note:', b'#\xC2\xA0note:', b'\xEF\xBB\xBF', b' ', b'\t', b'\r', b'*', b'\x01', b'\x7F', b'\x1B[1m',
    b'Level 3', b'a' * 60, b'\xC3\xA9' * 33, b'\xE3\x81\x82' * 25, b'\xF0\x9F\x8E\xAE', b'\xC3', b'\xFF', b'\xE3\x81', b'\xF0\x9F', b'\xC0\x80', b'\n', b'\n', b'\n',
    b'\n00000000 0000\n', b'\n80100000 00XX\n', b'\n80200000 0001 Speed\n',
]


def compare_notes():
    """The same note in the menu and in the tools, for random files."""
    numbers = random.Random(1)
    with tempfile.TemporaryDirectory() as folder:
        files, expected = [], []
        for i in range(1500):
            data = b''.join(numbers.choices(PIECES, k=numbers.randrange(1, 12)))
            data = numbers.choice([b'', b'# note:']) + data + b'\n\n80100000 0001 Lives\n'
            files.append(os.path.join(folder, f'{i}.txt'))
            with open(files[-1], 'wb') as f:
                f.write(data)
            expected.append(read_note(data.decode('utf-8', 'surrogateescape')).encode('utf-8', 'surrogateescape'))
        found = notes(TREE, files)
        for file, menu, tool in zip(files, found, expected, strict=True):
            with open(file, 'rb') as f:
                assert menu == tool, (f.read(), menu, tool)
        assert 200 < sum(map(bool, found)) < 1400


def main():
    compare_notes()
    menu = [(name, codes) for (_, name, _), (codes, _) in cheats(TREE, [LINES]).items()]
    with open(LINES, encoding='utf-8') as f:
        lists = [cheat for cheat in read_list(f.read()) if problem(cheat, 'NSM') != 'incomplete']
    tool = [(cheat.name, ','.join(f'{address:08X} {value:04X}' for address, value in cheat.codes)) for cheat in lists]
    assert menu == tool, '\n'.join(f'{a}\n{b}' for a, b in zip(menu, tool) if a != b)
    assert {name: codes.count(',') + 1 for name, codes in menu} == EXPECTED, menu


if __name__ == '__main__':
    main()
