#!/usr/bin/env python3
"""Chooses cheats for made-up games and checks the best known games."""
import os
import re
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'cheats'))
from cheat_codes import Cheat           # noqa: E402
from choose_cheats import SAVED, best_games, choose   # noqa: E402


def names(cheats, best=None):
    return [cheat.name for cheat in choose(cheats, best)]


def main():
    lives, health = Cheat('Infinite Lives', [(0x80100000, 9)]), Cheat('Infinite Health', [(0x81100010, 0x0102)])
    same, other = Cheat('Infinite Energy', [(0x80100011, 2)]), Cheat('Infinite Armor', [(0x80100011, 3)])
    levels = Cheat('All Levels', [(0x80100020, 1)])
    unwanted = [Cheat(name, [(0x80100030 + i, 1)]) for i, name in enumerate(('Infinite Lives, Player 2', 'Code 1', 'Always Dark (2)', 'Infinite Ammo: 5', 'Fog'))]
    assert names([levels, health, same, other, lives, *unwanted]) == ['Infinite Lives', 'Infinite Health', 'Infinite Energy', 'All Levels' + SAVED]
    assert names([health, lives], [('Infinite Lives', 'Lives'), ('Not there', 'X')]) == ['Lives']

    games = best_games()
    assert len(games) > 40
    for code, chosen in games.items():
        new = [name for _, name in chosen]
        assert re.fullmatch('[0-9A-F]{16}', code) and chosen and len(set(new)) == len(new), code
        assert all(len(name) <= 60 and not re.search(r'\bcode \d', name, re.I) for name in new), new


if __name__ == '__main__':
    main()
