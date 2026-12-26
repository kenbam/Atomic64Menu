#!/usr/bin/env python3
"""Corrected names must not change anything else in a cheat file."""
import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'cheats'))
from cheat_names import correct_name            # noqa: E402
from correct_names import correct_list          # noqa: E402

NAMES = {
    'Infinate Missles': 'Infinite Missiles', 'INFINATE': 'Infinite', 'infinate ammo': 'Infinite ammo', 'Inf. Cash': 'Infinite Cash',
    'Info': 'Info', 'P1 Always Behind P2': 'Player 1 Always Behind Player 2', 'RC-P90': 'RC-P90', 'PP 1': 'PP 1', 'Lives, Player P1': 'Lives, Player 1',
    '*FAKE* Timer': 'Fake Timer', 'Height **': 'Height', '***': '*', 'First 1,000 Points,Gold(All Levels)': 'First 1,000 Points, Gold (All Levels)',
    'Cap(s)': 'Cap(s)', 'Everytime': 'Every Time', 'everytime You Jump': 'Every time You Jump', 'All<BR>Even <b>Bigger</b>': 'All Even Bigger',
    'Cougar': 'Cougar', 'Tike': 'Tike',
}
LIST = """\ufeff# Infinate comment
80100000 0001 P1 Infinate Lifes  \r
80100001 0001 P1 Infinate Lifes\r
: 8010000? 0002 P1 Infinate Lifes

Infinate text
\t: 80100002 0001 Lazer
80100003 0001
80100004 0001Lazer Gun
80100005 0001 Laser Gun
80100006 0001 Tike"""


def main():
    for old, new in NAMES.items():
        assert correct_name(old) == new, (old, correct_name(old))
        assert correct_name(new) == new
    text, names = correct_list(LIST, 'Tom and Jerry in Fists of Furry (USA).datel.txt')
    expected = LIST.replace('P1 Infinate', 'Player 1 Infinite').replace(' Lazer\n', ' Laser\n').replace('Lazer Gun', 'Laser Gun (2)').replace('Tike', 'Tyke')
    assert text == expected, text
    assert names['Lazer Gun'] == 'Laser Gun (2)' and correct_list(text, 'Tom and Jerry')[0] == text


if __name__ == '__main__':
    main()
