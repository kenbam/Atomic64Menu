#!/usr/bin/env python3
"""check_handler.py MENU_ROM ROMS OUT [-j JOBS] [--skip-drawing] [CHECK_CODE...]

Tests the exception handler in cheat_engine.S in the emulator. Starts each game without cheats and with a cheat that changes
nothing, and compares:
- the words of the IPL3 that some games check, they have to stay the same
- every other word below 0x320 that the game reads, as logged by the emulator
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

# With cheats the IPL3 doesn't initialize the memory, so the game starts this many frames earlier. Without cheats all buttons
# and pictures come later, to be at the same moment of the game
EARLIER = 27

LOW = 0x80000000
# The exception vectors, the IPL3 and its variables. The memory behind them belongs to the game
LOW_END = LOW + 0x320
LOOK = [f'mem {address:08X} 32' for address in range(LOW, LOW_END, 32)]
# Games see 4 MB with cheats
MEMORY_SIZE = 0x80000318
# Banjo-Kazooie looks for the word C908C52F in the whole memory, so it also reads the exception vector
HARMLESS = {('CD7559ACB26CF5AE', 0x80000180)}


def ipl3_words():
    with open(SOURCE) as f:
        return [int(address, 16) for address in re.findall(r'^\s+ipl3_word (0x[0-9A-F]{8}),', f.read(), re.M)]


def memory(log):
    """Every value a word had, in order."""
    words = {}
    for address, data in re.findall(r'^MEM \S+ ([0-9A-F]{8}) ([0-9A-F]+)', log, re.M):
        for i in range(0, len(data) // 8):
            words.setdefault(int(address, 16) + i * 4, []).append(data[i * 8:i * 8 + 8])
    return words


def low_reads(log):
    """{address of a word: {who in the game reads it: value}}, below LOW_END. None if the emulator is too old to log it.

    The IPL3 of the CIC 6105 reads its own words 200 to 2FC for the checksum of the game. That is before the handler is there.
    """
    if 'LOWSTART' not in log:
        return None
    reads = {}
    for source, address, value, pc in re.findall(r'^LOWREAD (\w+) (\w+) (\w+) pc=(\w+)', log[log.index('LOWSTART'):], re.M):
        start = int(address, 16)
        if source == 'CPU':
            if int(pc, 16) & 0x1FFFFFFF >= 0x300 and start < LOW_END - LOW:
                reads.setdefault(LOW + (start & ~3), {})[f'CPU {pc}'] = value
        else:
            for word in range(start & ~3, min(start + int(value, 16), LOW_END - LOW), 4):
                reads.setdefault(LOW + word, {})[f'{source} {pc}'] = None
    return reads


def check(options, rom, code):
    # Games that make a picture from what is on the screen look different when drawing is skipped
    keys = [key for key in default_keys() if options.skip_drawing or not key.startswith('draw')] + [
        *LOOK, f'poke {SPARE_BYTE:08X} 00', 'wait 10', f'mem {SPARE_BYTE:08X} 16',
        f'poke {ENGINES.get(code, ENGINE):08X} 00', 'wait 60', *LOOK]
    draws, crashes, logs = [], [], []
    for name, cheats in ('without', []), ('with', read_list(NOTHING)):
        run_keys = keys if cheats else [f'wait {EARLIER}', *keys]
        result, crashed, shots, folder = run(options, rom, code, cheats, run_keys, f'{code}-{name}')
        draws.append(result)
        crashes.append({re.sub(r'^EXC \S+ ', '', line): line for line in crashed})
        with open(os.path.join(folder, 'events.log'), errors='replace') as f:
            logs.append(f.read())
        for shot in shots:
            shutil.copyfile(shot, os.path.join(options.out, f'{code}-{name}-{os.path.basename(shot)}'))
        shutil.copyfile(os.path.join(folder, 'events.log'), os.path.join(options.out, f'{code}-{name}.log'))
        shutil.rmtree(folder, ignore_errors=True)
    problems = compare(code, *logs)
    if draws != [True, True]:
        problems.append(f'draws without and with a cheat: {draws}')
    return problems + [f'crashes only with a cheat: {line}' for key, line in crashes[1].items() if key not in crashes[0]]


def compare(code, without, with_cheat):
    problems = []
    before, after = memory(without), memory(with_cheat)
    for word in ipl3_words():
        if len(before.get(word, [])) != 2 or before[word] != after.get(word):
            problems.append(f'{word:08X} is {after.get(word)} and not {before.get(word)}')
    reads, reads_with = low_reads(without), low_reads(with_cheat)
    if reads is None or reads_with is None:
        return problems + ['this emulator does not log what the game reads']
    for word, readers in sorted(reads.items()):
        if word == MEMORY_SIZE or (code, word) in HARMLESS:
            continue
        if before.get(word, [])[:1] != after.get(word, [])[:1]:
            problems.append(f'reads {word:08X}, which is {after.get(word)} and not {before.get(word)}: {sorted(readers)[:3]}')
        # The same place in the game can have read it before the memory was looked at
        for reader, value in sorted(readers.items()):
            if value != reads_with.get(word, {}).get(reader, value):
                problems.append(f'{reader} reads {reads_with[word][reader]} from {word:08X} and not {value}')
    if after.get(SPARE_BYTE, ['?'])[0][:2] != '5A':
        problems.append('the cheat does nothing')
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('menu', 'roms', 'out'):
        parser.add_argument(name)
    parser.add_argument('codes', nargs='*')
    parser.add_argument('-j', '--jobs', type=int, default=2)
    parser.add_argument('--skip-drawing', action='store_true', help='three times as fast, but do not compare the pictures')
    options = parser.parse_intermixed_args()
    options.menu, options.out = os.path.abspath(options.menu), os.path.abspath(options.out)
    os.environ['RIG_LOW_READS'] = '1'
    os.makedirs(options.out, exist_ok=True)
    rom_of = {code: os.path.join(options.roms, rom) for rom, code, _ in roms(options.roms)}
    failed = False
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        jobs = {code: pool.submit(check, options, rom_of[code], code) if code in rom_of else None for code in options.codes or GAMES}
        for code, job in jobs.items():
            problems = job.result() if job else ['missing']
            failed = failed or bool(problems)
            print('BAD' if problems else 'ok ', code, GAMES.get(code, ''), '; '.join(problems) or '(no difference found in this run)', flush=True)
    sys.exit(failed)


if __name__ == '__main__':
    main()
