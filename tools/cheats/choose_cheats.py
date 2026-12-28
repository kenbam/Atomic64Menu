#!/usr/bin/env python3
"""choose_cheats.py CHEAT_FILES REPORT OUT [--results FILE]

CHEAT_FILES and REPORT come from make_cheat_files.py. Writes a short list for each game: the ones in best_games.txt as they are
there, for other games the cheats that people want most. No two cheats of a list write different values to the same place, so check_in_game.py can
try them all at once. With its results, only games that passed get a file, without the cheats that stopped them.
It prints the games without a file that have an old list on the card, because that one stays there.
"""
import argparse
import csv
import dataclasses
import json
import os
import re

from cheat_codes import read_list, read_note, write_list

BEST = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'best_games.txt')
MOST = 12
SAVED = ' (changes your save)'

WANTED = [re.compile(text, re.I) for text in (
    r'infinite.*(lives|life|balloon|continue|credit)', r'infinite.*(health|energy|hearts|armor|shield|hp\b)|invincib|invulner',
    r'infinite.*(ammo|bomb|missile|weapon|bullet|laser|item|egg)', r'infinite.*(time|timer)|stop.*(time|clock)',
    r'infinite.*(money|cash|coin|rupee|nitro|boost|turbo)|(max|lots).*(money|cash|coin)', r'\b(all|everything|unlock)', r'infinite|max|always')]
NOT_WANTED = re.compile(
    r'Player [2-4]|\bP[2-4]\b|File [B-D2-4]|\b(beta|debug|code|part|test|unused|press|multi|zero|invisible|enem\w*|opponent\w*|cpu|computer|away)\b|\bvs\b|\bno \w*(health|time|energy)|always the|fake|alternate|neither|repeating|flash|level \d+, (break|do not)|\blose\b|bad|hardest'
    r'|\(\d\)|: ', re.I)
# What stays in the save that the player didn't earn. Health, magic and ammunition don't count
KEPT = re.compile(r'money|cash|\bcoins?\b|rupee|(max|sponsor).*credit|ticket|creation|upgrade|\bkeys\b|\bscore\b|experience|\bexp\b|always.*(first|1st(?! down)|win (?!judg))|max.*(points|hp\b|mp\b|str\b|rating|attribute)'
    r'|heart containers|card points|\bmedals\b|shipped in|create a player|max (agility|dexterity|intelligence|mentality|strength|vitality), magnus|max (dexterity|endurance|stamina|strength), championship', re.I)
# Games keep what is open, found or won
PROGRESS = re.compile(r'unlock|complete|finished|100%|open|access|everything|quest|gems|\ball\b', re.I)
NOT_PROGRESS = re.compile(r'infinit|invinc|invuln|max|stop|freeze|time|always|damage|speed|all (players|modes|guns)', re.I)


def changes_save(name):
    return bool(KEPT.search(name)) or bool(PROGRESS.search(name)) and (not NOT_PROGRESS.search(name) or bool(re.search('unlock|complete|open', name, re.I)))


def written_bytes(cheat):
    return {address + i: value >> 8 * (width - 1 - i) & 0xFF for address, value, width in cheat.writes() for i in range(width)}


def best_games():
    """{check code: [(name in the file, new name)]}"""
    games = {}
    with open(BEST, encoding='utf-8') as f:
        for line in f.read().splitlines():
            if line.startswith('['):
                chosen = games.setdefault(line[1:17], [])
            elif line and line[0] != '#':
                saved = line.startswith('! ')
                name, _, new = line.removeprefix('! ').partition(' = ')
                chosen.append((name, (new or name) + SAVED * saved))
    return games


def choose(cheats, names):
    if names:
        by_name = {cheat.name: cheat for cheat in cheats}
        wanted = [(by_name[name], new) for name, new in names if name in by_name]
    else:
        ranks = [(next((i for i, text in enumerate(WANTED) if text.search(cheat.name)), None), cheat) for cheat in cheats if not NOT_WANTED.search(cheat.name)]
        ranks = sorted((rank for rank in ranks if rank[0] is not None), key=lambda rank: rank[0])
        wanted = [(cheat, cheat.name + SAVED * changes_save(cheat.name)) for _, cheat in ranks]
    chosen, memory = [], {}
    for cheat, name in wanted:
        changes = written_bytes(cheat)
        if all(memory.get(place, value) == value for place, value in changes.items()) and (names or len(chosen) < MOST):
            memory.update(changes)
            chosen.append(dataclasses.replace(cheat, name=name))
    return chosen


def passed(cheats, result):
    """The cheats that were on when the game passed. With other codes a name counts as not tried."""
    tried = {tuple(map(tuple, cheat['codes'])) for cheat in result['cheats']} if result and result['passed'] else set()
    return [cheat for cheat in cheats if cheat.key() in tried]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('cheats', 'report', 'out'):
        parser.add_argument(name)
    parser.add_argument('--results')
    options = parser.parse_args()
    results = {}
    if options.results:
        with open(options.results, encoding='utf-8') as f:
            results = {result['check_code']: result for result in map(json.loads, f)}
    best = best_games()
    with open(options.report, encoding='utf-8') as f:
        rows = list(csv.DictReader(f, delimiter='\t'))
    old_stays = []
    for row in rows:
        path, code = os.path.join(options.cheats, row['ROM'] + '.datel.txt'), row['check code']
        cheats, note = [], ''
        if os.path.exists(path):
            with open(path, encoding='utf-8') as f:
                text = f.read()
            cheats, note = read_list(text), read_note(text)
        chosen = choose(cheats, best.get(code))
        missing = {new for _, new in best.get(code, [])} - {cheat.name for cheat in chosen}
        if cheats and missing:
            print(f'{row["ROM"]}: no {sorted(missing)}')
        wanted = bool(chosen)
        if options.results:
            chosen = passed(chosen, results.get(code))
        if chosen:
            out = os.path.join(options.out, row['ROM'] + '.datel.txt')
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out, 'w', encoding='utf-8', newline='\n') as f:
                f.write(write_list(chosen, note))
        elif int(row['before']):
            result = results.get(code)
            old_stays.append(f'{row["ROM"]} ({"no cheats for this version" if not cheats else "nothing to choose" if not wanted else "failed" if result else "not tested"})')
    if old_stays:
        print('These keep the old list that is on the card:', *old_stays, sep='\n  ')


if __name__ == '__main__':
    main()
