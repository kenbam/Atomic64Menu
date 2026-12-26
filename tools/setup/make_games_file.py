#!/usr/bin/env python3
"""Collects the descriptions of a finished card for setup_card.py: make_games_file.py CARD/menu/metadata [games.json]

Only facts and texts are taken, no pictures and no notes. Texts that only fit the card they come from are reported.
"""
import json
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'library'))
from games import FACTS, HERE, TEXTS     # noqa: E402

NUMBERS = ('year', 'age')
CHECK_CODE = re.compile(r'rom[/\\](?=[0-9A-Fa-f]{16}$)')    # The folder of one exact ROM
ONLY_THIS_CARD = re.compile(r'\b(on|of) (this|the|your|my) card\b|\bis on here\b|[A-Za-z]:\\|\bsd:/', re.I)


def read_text(path):
    try:
        with open(path, encoding='utf-8-sig') as f:
            return f.read().replace('\r', '').strip()
    except FileNotFoundError:
        return ''


def read_game(folder):
    facts, section = {}, ''
    for line in read_text(os.path.join(folder, 'metadata.ini')).splitlines():
        line = line.strip()
        if line.startswith('['):
            section = line.strip('[]').lower()
        elif '=' in line and section == 'meta':
            name, value = line.split('=', 1)
            facts.setdefault(name.strip(), value.strip())
    facts.setdefault('author', facts.get('publisher', ''))
    game = {fact: facts[name] for fact, name in FACTS.items() if facts.get(name) and fact != 'hook'}
    game.update({name: int(game[name]) for name in NUMBERS if game.get(name, '').isdigit()})
    game.update({text: found for text, (_, name) in TEXTS.items() if (found := read_text(os.path.join(folder, name)))})
    if facts.get('short-desc'):
        game.setdefault('hook', facts['short-desc'])
    return game


def by_region(code):
    return ('EUPAJ'.find(code[3]) % 99 if len(code) == 4 else 99, code)


def group(games):
    """Versions with the same description are one game. What differs is written next to the code."""
    groups = {}
    for code in sorted(games, key=lambda code: (code[1:3], by_region(code))):
        game = games[code]
        same = (game['hook'], game['description']) if game.get('hook') and game.get('description') else code
        groups.setdefault(same, []).append(code)
    result = []
    for codes in groups.values():
        codes.sort(key=by_region)
        first = games[codes[0]]
        own = {code: {name: games[code].get(name, '') for name in {**first, **games[code]} if games[code].get(name) != first.get(name)}
               for code in codes}
        result.append({'codes': own, **first})
    return sorted(result, key=lambda game: re.sub(r'^(The|A) ', '', game['name']).lower())


def write_json(games):
    """One line for each fact, so that a change is easy to read."""
    text = json.dumps(games, ensure_ascii=False, indent=1)
    return re.sub(r'(?<=": )\{\n([^{}]*?)\n\s*\}', lambda match: '{' + re.sub(r'\n\s+', ' ', match[1]).strip() + '}', text) + '\n'


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    root, games = sys.argv[1], {}
    for folder, folders, names in os.walk(root):
        folders.sort()
        relative = os.path.relpath(folder, root)
        code = CHECK_CODE.sub('', relative).upper() if CHECK_CODE.match(relative) else relative.replace(os.sep, '')
        if (len(code) == 4 and code.isalnum() or CHECK_CODE.match(relative)) and 'metadata.ini' in names:
            game = read_game(folder)
            if game.get('name'):
                games[code] = game
    for code, game in games.items():
        for name in TEXTS:
            if match := ONLY_THIS_CARD.search(game.get(name, '')):
                print(f'{code} {name}: "{match[0]}" only fits the card it comes from', file=sys.stderr)
    path = sys.argv[2] if len(sys.argv) == 3 else os.path.join(HERE, 'games.json')
    result = write_json(group(games))
    json.loads(result)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(result)
    print(f'{len(games)} game codes: {path}')


if __name__ == '__main__':
    main()
