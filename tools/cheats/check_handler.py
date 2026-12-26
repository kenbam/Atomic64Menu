#!/usr/bin/env python3
"""check_handler.py MENU_ROM ROMS OUT [-j JOBS] [CHECK_CODE...]

Tests the exception handler in cheat_engine.S in the emulator. Starts each game without cheats and with a cheat that changes
nothing, and compares:
- the words of the IPL3 that some games check, they have to be the same
- whether the cheat works
- whether the game still draws, also after its cheats in memory were overwritten

Without CHECK_CODE it takes the games that are known to check those words. Pictures of both runs go to OUT.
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

WORDS = (0x164, 0x1BC, 0x1D8, 0x200, 0x22C, 0x234, 0x238, 0x284, 0x28C, 0x2B8, 0x2E8)
GAMES = {
    'CD7559ACB26CF5AE': 'Banjo-Kazooie', 'E402430DD2FCFC9D': 'Diddy Kong Racing', '2337D8E86B8E7CEC': "Yoshi's Story",
    'DFE61153D76118E6': "Cruis'n World", '46039FB40337822C': 'Kirby 64', '1FBAF1612C1C54F1': '1080 Snowboarding',
    '616B84948A509210': 'NBA Courtside', '8A6009B694ACE150': 'Jet Force Gemini', 'FA8C4571BBE7F9C0': "Mickey's Speedway",
}
# Not used by games, between the variables of libultra and the usual start of a game
SPARE_BYTE = 0x80000358
NOTHING = f': {SPARE_BYTE:08X} 005A Nothing'
# ENGINE_ADDRESS_DEFAULT in cheats.c
ENGINE = 0x807C5C00

LOOK = [f'mem {address:08X} 32' for address in range(0x80000160, 0x80000300, 32)]
END = [*LOOK, f'poke {SPARE_BYTE:08X} 00', 'wait 10', f'mem {SPARE_BYTE:08X} 16', f'poke {ENGINE:08X} 00', 'wait 60']


def memory(folder):
    """Every value a word had, in order."""
    words = {}
    with open(os.path.join(folder, 'events.log'), errors='replace') as f:
        for address, data in re.findall(r'^MEM \S+ ([0-9A-F]{8}) ([0-9A-F]+)', f.read(), re.M):
            for i in range(0, len(data) // 8):
                words.setdefault(int(address, 16) + i * 4, []).append(data[i * 8:i * 8 + 8])
    return words


def check(options, rom, code):
    draws, words = [], []
    for name, cheats in ('without', []), ('with', read_list(NOTHING)):
        result, _, shots, folder = run(options, rom, code, cheats, default_keys() + END, f'{code}-{name}')
        draws.append(result)
        words.append(memory(folder))
        for shot in shots:
            shutil.copyfile(shot, os.path.join(options.out, f'{code}-{name}-{os.path.basename(shot)}'))
        shutil.rmtree(folder, ignore_errors=True)
    problems = [f'{word:03X} is {after} and not {before}' for word in WORDS
                for before, after in [[run_words.get(0x80000000 + word, ['?'])[0] for run_words in words]] if before != after or before == '?']
    if draws != [True, True]:
        problems.append(f'draws without and with a cheat: {draws}')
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
        jobs = {code: pool.submit(check, options, rom_of[code], code) for code in options.codes or GAMES if code in rom_of}
        for code, job in jobs.items():
            problems = job.result()
            failed = failed or bool(problems)
            print('BAD' if problems else 'ok ', code, GAMES.get(code, ''), '; '.join(problems), flush=True)
    sys.exit(failed)


if __name__ == '__main__':
    main()
