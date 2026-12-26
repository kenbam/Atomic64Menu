#!/usr/bin/env python3
"""The menu and the cheat tools have to read a cheat file the same way."""
import os
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '..', '..', 'tools', 'cheats'), os.path.join(HERE, 'cheat_programs')]
from cheat_codes import problem, read_list      # noqa: E402
from compare import TREE, cheats                # noqa: E402

LINES = os.path.join(HERE, 'cheat_programs', 'cheat_lines.txt')
EXPECTED = {
    'After a byte order mark': 1, 'Next name': 1, 'Not cut by stars': 1, 'After stars': 1, 'Placeholders only are a text': 1,
    'Not cut by zeros': 1, 'After zeros': 1, 'Repeater': 2, 'First part': 2, 'Third part': 1, 'Condition': 2, 'With a comment': 2,
    '80100017 0001': 1, 'Spaces and tabs': 2, 'Name right after it': 1, 'Not broken by a named one': 1, 'Next after it': 1, 'Name after that': 1, 'Same name': 2, 'Address past the memory': 1,
}


def main():
    menu = [(name, codes) for (_, name, _), (codes, _) in cheats(TREE, [LINES]).items()]
    with open(LINES, encoding='utf-8') as f:
        lists = [cheat for cheat in read_list(f.read()) if problem(cheat, 'NSM') != 'incomplete']
    tool = [(cheat.name, ','.join(f'{address:08X} {value:04X}' for address, value in cheat.codes)) for cheat in lists]
    assert menu == tool, '\n'.join(f'{a}\n{b}' for a, b in zip(menu, tool) if a != b)
    assert {name: codes.count(',') + 1 for name, codes in menu} == EXPECTED, menu


if __name__ == '__main__':
    main()
