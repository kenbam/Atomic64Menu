#!/usr/bin/env python3
"""check_handler.py MENU_ROM ROMS OUT [-j JOBS] [CHECK_CODE...]

Tests the exception handler in cheat_engine.S in the emulator. Starts each game without cheats and with a cheat that changes
nothing, and compares:
- the words of the IPL3 that some games check, they have to stay the same
- crashes that only happen with the cheat
- whether the game still draws at the end

It also checks that the cheat works. Then it overwrites the first word of the cheats in memory. By then the game has used the
RSP memory, where the spare copy was, so the handler has to notice that it can't get them back and leave the exceptions to the
game. This does not test getting them back, see the cheat-files skill for that.

Without CHECK_CODE it takes the games that are known to check those words. Pictures of both runs go to OUT, look at them too.
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import sys

from check_in_game import default_keys, run
from cheat_codes import read_list
from make_cheat_files import roms

SOURCE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'boot', 'cheat_engine.S')
GAMES = {
    'CD7559ACB26CF5AE': 'Banjo-Kazooie', 'E402430DD2FCFC9D': 'Diddy Kong Racing', '2337D8E86B8E7CEC': "Yoshi's Story",
    'DFE61153D76118E6': "Cruis'n World", '46039FB40337822C': 'Kirby 64', '1FBAF1612C1C54F1': '1080 Snowboarding',
    '616B84948A509210': 'NBA Courtside', '8A6009B694ACE150': 'Jet Force Gemini', 'FA8C4571BBE7F9C0': "Mickey's Speedway",
    '41F2B98FB458B466': 'Perfect Dark',
}
# Not used by games, between the variables of libultra and the usual start of a game
SPARE_BYTE = 0x80000358
NOTHING = f': {SPARE_BYTE:08X} 005A Nothing'
# Where cheats.c puts the cheats
ENGINE, ENGINES = 0x807C5C00, {'41F2B98FB458B466': 0x8075C000}

LOOK = [f'mem {address:08X} 32' for address in range(0x80000160, 0x80000300, 32)]


def ipl3_words():
    with open(SOURCE) as f:
        return [int(address, 16) for address in re.findall(r'^\s+ipl3_word (0x[0-9A-F]{8}),', f.read(), re.M)]


def memory(folder):
    """Every value a word had, in order."""
    words = {}
    with open(os.path.join(folder, 'events.log'), errors='replace') as f:
        for address, data in re.findall(r'^MEM \S+ ([0-9A-F]{8}) ([0-9A-F]+)', f.read(), re.M):
            for i in range(0, len(data) // 8):
                words.setdefault(int(address, 16) + i * 4, []).append(data[i * 8:i * 8 + 8])
    return words


def check(options, rom, code):
    keys = default_keys() + [
        *LOOK, f'poke {SPARE_BYTE:08X} 00', 'wait 10', f'mem {SPARE_BYTE:08X} 16',
        f'poke {ENGINES.get(code, ENGINE):08X} 00', 'wait 60', *LOOK]
    draws, words, crashes = [], [], []
    for name, cheats in ('without', []), ('with', read_list(NOTHING)):
        result, crashed, shots, folder = run(options, rom, code, cheats, keys, f'{code}-{name}')
        draws.append(result)
        crashes.append({re.sub(r'^EXC \S+ ', '', line): line for line in crashed})
        words.append(memory(folder))
        for shot in shots:
            shutil.copyfile(shot, os.path.join(options.out, f'{code}-{name}-{os.path.basename(shot)}'))
        shutil.rmtree(folder, ignore_errors=True)
    problems = []
    for word in ipl3_words():
        before, after = (run_words.get(word, []) for run_words in words)
        if len(before) != 2 or before != after:
            problems.append(f'{word:08X} is {after} and not {before}')
    if draws != [True, True]:
        problems.append(f'draws without and with a cheat: {draws}')
    problems += [f'crashes only with a cheat: {line}' for key, line in crashes[1].items() if key not in crashes[0]]
    if words[1].get(SPARE_BYTE, ['?'])[0][:2] != '5A':
        problems.append('the cheat does nothing')
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('menu', 'roms', 'out'):
        parser.add_argument(name)
    parser.add_argument('codes', nargs='*')
    parser.add_argument('-j', '--jobs', type=int, default=2)
    options = parser.parse_intermixed_args()
    options.menu, options.out = os.path.abspath(options.menu), os.path.abspath(options.out)
    os.makedirs(options.out, exist_ok=True)
    rom_of = {code: os.path.join(options.roms, rom) for rom, code, _ in roms(options.roms)}
    failed = False
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        jobs = {code: pool.submit(check, options, rom_of[code], code) if code in rom_of else None for code in options.codes or GAMES}
        for code, job in jobs.items():
            problems = job.result() if job else ['missing']
            failed = failed or bool(problems)
            print('BAD' if problems else 'ok ', code, GAMES.get(code, ''), '; '.join(problems), flush=True)
    sys.exit(failed)


if __name__ == '__main__':
    main()
