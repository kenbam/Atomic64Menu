#!/usr/bin/env python3
"""Chooses cheats for made-up games and checks the best known games."""
import json
import os
import re
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'cheats'))
from cheat_codes import Cheat, write_list   # noqa: E402
from check_in_game import done_already, tried   # noqa: E402
from choose_cheats import SAVED, best_games, changes_save, choose, passed   # noqa: E402


def names(cheats, best=None):
    return [cheat.name for cheat in choose(cheats, best)]


def main():
    lives, health = Cheat('Infinite Lives', [(0x80100000, 9)]), Cheat('Infinite Health', [(0x81100010, 0x0102)])
    same, other = Cheat('Infinite Energy', [(0x80100011, 2)]), Cheat('Infinite Armor', [(0x80100011, 3)])
    levels = Cheat('All Levels', [(0x80100020, 1)])
    unwanted = [Cheat(name, [(0x80100030 + i, 1)]) for i, name in enumerate(('Infinite Lives, Player 2', 'Code 1', 'Always Dark (2)', 'Infinite Ammo: 5', 'Fog'))]
    assert names([levels, health, same, other, lives, *unwanted]) == ['Infinite Lives', 'Infinite Health', 'Infinite Energy', 'All Levels' + SAVED]
    assert names([health, lives], [('Infinite Lives', 'Lives'), ('Not there', 'X')]) == ['Lives']

    assert all(map(changes_save, ('Max Cash, Player 1', 'Always 1st', 'Always Win Race Heats', 'Max Sponsor Credits', 'All Levels',
        'Max Heart Containers', 'Infinite Flower Card Points', 'Max Agility, Magnus', 'Max Speed, Create A Player', 'Max Strength, Championship Mode')))
    assert not any(map(changes_save, ('Infinite Magic Points', 'Always 1st Down', "Always Win Judge's Decision", 'Infinite Credits', 'Max Speed', 'Infinite Damage, Front End, Championship Mode, Brazil')))

    # A result counts for the codes that were tried. A name can stand for others later
    result = json.loads(json.dumps({'cheats': tried([lives, health]), 'to blame': tried([levels]), 'passed': True}))
    changed = Cheat('Infinite Lives', [(0x80100001, 9)])
    assert passed([changed, health, levels], result) == [health]
    assert passed([lives], dict(result, passed=False)) == passed([lives], None) == []
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'a.txt')
        for cheats, done in ([lives, health, levels], True), ([health], True), ([changed, health], False):
            with open(path, 'w', encoding='utf-8') as f:
                f.write(write_list(cheats))
            assert done_already(path, result) == done

    games = best_games()
    assert len(games) > 40
    for code, chosen in games.items():
        new = [name for _, name in chosen]
        assert re.fullmatch('[0-9A-F]{16}', code) and chosen and len(set(new)) == len(new), code
        assert all(len(name) <= 60 and not re.search(r'\bcode \d', name, re.I) for name in new), new


if __name__ == '__main__':
    main()
