#!/usr/bin/env python3
"""check_in_game.py MENU_ROM CHEAT_FILES REPORT ROMS OUT [-j JOBS] [-m TEXT] [-n COUNT] [--keys FILE]

REPORT and CHEAT_FILES come from make_cheat_files.py. Starts every ROM below ROMS that has a cheat file through the menu, in the
emulator, with its most wanted cheats on. It presses Start and A for a minute, takes pictures, and checks that the game still
draws at the end and did not crash. When it doesn't, it halves the cheats until it knows which one is to blame. Results go to OUT/results.jsonl. Run it again to continue.
--keys names a file with other key presses for some games: {"check code": ["wait 60", ...]}
"""
import argparse
import concurrent.futures
import csv
import json
import os
import re
import shutil
import subprocess
import sys
import threading

from cheat_codes import read_list, write_list
from make_cheat_files import roms

EMULATOR = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'emulator')
sys.path.insert(0, EMULATOR)
from library_test import make_card  # noqa: E402

WANTED = [re.compile(text, re.I) for text in (
    r'infinite.*(lives|life|balloon|continue)', r'infinite.*(health|energy|hearts|armor|shield|hp\b)|invincib|invulner', r'infinite.*(ammo|bomb|missile|weapon|bullet|laser|item|egg)',
    r'infinite.*(time|timer)|stop.*(time|clock)', r'infinite.*(money|cash|coin|rupee|nitro|boost|turbo)|(max|lots).*(money|cash|coin)', r'\b(all|everything|unlock)', r'infinite|max|always')]
MASH = ['START', 'A', 'A', 'START', 'A', 'A', 'A']
PICTURES = 8
HUNG_SECONDS = 30
NOT_FIRST = re.compile(r'Player [2-4]|File [B-D2-4]|\bbeta\b|unused|press|multi|vs\b|zero|always the|invisible|enem|opponent|cpu', re.I)
lock = threading.Lock()


def default_keys():
    keys = ['draw 0', 'wait 600']
    for picture in range(PICTURES):
        for i in range(5):
            keys += [f'press {MASH[(picture * 5 + i) % len(MASH)]} 6 84']
        keys += ['draw 1', 'wait 6', f'shot p{picture}', 'draw 0']
    return keys


def places(cheat):
    return {address + i for address, _, width in cheat.writes() for i in range(width)}


def most_wanted(cheats, count):
    """Cheats that people turn on, and that don't write to the same place."""
    rank = {id(cheat): next((i for i, text in enumerate(WANTED) if text.search(cheat.name)), 99) + 10 * bool(NOT_FIRST.search(cheat.name)) for cheat in cheats}
    out, used = [], set()
    for cheat in sorted(cheats, key=lambda cheat: rank[id(cheat)]):
        if len(out) < count and rank[id(cheat)] < 99 and ': ' not in cheat.name and not used & places(cheat):
            out.append(cheat)
            used |= places(cheat)
    return out or cheats[:1]


def stop_when_hung(process, command):
    """Waits for the process, and kills everything with this command line when it hardly uses the CPU anymore."""
    before = None
    while True:
        try:
            process.wait(HUNG_SECONDS)
            return
        except subprocess.TimeoutExpired:
            used = 0
            for pid in subprocess.run(['pgrep', '-f', command], stdout=subprocess.PIPE, text=True, check=False).stdout.split():
                try:
                    with open(f'/proc/{pid}/stat') as f:
                        used += sum(map(int, f.read().rsplit(')', 1)[1].split()[11:13])) / os.sysconf('SC_CLK_TCK')
                except OSError:
                    pass
            if before is not None and used - before < HUNG_SECONDS / 15:
                subprocess.run(['pkill', '-KILL', '-f', command], check=False)
            before = used


def run(options, rom, check_code, cheats, keys, name):
    """Returns (still draws, or None if the emulator hung, crashes, picture paths, folder)."""
    folder = os.path.join(options.out, 'run-' + name)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    image, script, text, ini = (os.path.join(folder, n) for n in ('card.img', 'keys.txt', 'cheats.txt', 'game.ini'))
    with open(text, 'w', encoding='utf-8') as f:
        f.write(re.sub('^: ', '', write_list(cheats), flags=re.M))
    with open(ini, 'w') as f:
        f.write(f'cheats_enabled={int(bool(cheats))}\n')
    make_card(image, rom, [(text, 'A/game.datel.txt'), (ini, 'A/game.ini')])
    first = min((a for c in cheats for a, _, _ in c.writes()), default=0x80000400)
    end = ['draw 1', 'mark last', 'wait 300', 'shot end', f'mem {first:08X} 16', 'quit']
    with open(script, 'w') as f:
        f.write('\n'.join(['wait 150', 'press B 4 20', 'press A 4 40', 'press A 4 90', 'mark launch', 'press A 4 60', *keys, *end]))
    environment = dict(os.environ, RIG_TIMEOUT='1800', RIG_RENDER_THREADS='4', RIG_NO_PNG='1')
    emulator = subprocess.Popen(['bash', os.path.join(EMULATOR, 'run.sh'), options.menu, image, script, folder, 'RIG_REAL_MEMSIZE=1'],
                                env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    stop_when_hung(emulator, re.escape(os.path.join(folder, 'menu.n64')))
    with open(os.path.join(folder, 'events.log'), errors='replace') as f:
        log = f.read()
    # 23 is the watch of the cheat engine, 0 to 2 and 8 to 11 are normal in games
    crashes = [line for line in re.findall(r'^EXC.*', log, re.M) if not re.search(r'code[= ]*23\b', line)]
    last = re.search(r'^SEG last .*?fps= *([\d.]+)', log, re.M)
    if not last and 'draw 0' in keys:
        # Some games hang the emulator when it skips drawing
        return run(options, rom, check_code, cheats, [key for key in keys if not key.startswith('draw')], name)
    shots = [os.path.join(folder, f'{shot}.ppm') for shot in [*(f'p{i}' for i in range(20)), 'end']]
    shots = [shot for shot in shots if os.path.exists(shot)]
    subprocess.run(['python3', os.path.join(EMULATOR, 'ppm_to_png.py'), *shots], check=False, stdout=subprocess.DEVNULL)
    return float(last[1]) > 0 if last else None, crashes, [shot[:-3] + 'png' for shot in shots], folder


def blame(options, rom, check_code, cheats, keys, name):
    """The cheats that stop the game, found by halves."""
    if len(cheats) == 1:
        return cheats
    out = []
    for i, half in enumerate((cheats[:len(cheats) // 2], cheats[len(cheats) // 2:])):
        draws, crashes, _, folder = run(options, rom, check_code, half, keys, name)
        shutil.rmtree(folder, ignore_errors=True)
        if not draws or crashes:
            out += blame(options, rom, check_code, half, keys, name)
    return out


def test(options, rom, path, check_code, keys):
    with open(path, encoding='utf-8') as f:
        cheats = most_wanted(read_list(f.read()), options.count)
    title = os.path.splitext(os.path.basename(path))[0].replace('.datel', '')
    result = {'check_code': check_code, 'game': title, 'cheats': [cheat.name for cheat in cheats], 'to blame': []}
    try:
        draws, crashes, shots, folder = run(options, rom, check_code, cheats, keys, check_code)
        for shot in shots:
            shutil.copyfile(shot, os.path.join(options.out, 'shots', f'{check_code}-{os.path.basename(shot)}'))
        shutil.rmtree(folder, ignore_errors=True)
        result.update(draws=draws, crashes=crashes[:3])
        if (not draws or crashes) and not options.no_blame:
            keys = [key for key in keys if not key.startswith(('shot', 'draw 1'))]
            if not run(options, rom, check_code, [], keys, check_code)[0]:
                raise ValueError('stops without cheats too')
            guilty = blame(options, rom, check_code, cheats, keys, check_code)
            result['to blame'] = [{'name': cheat.name, 'codes': cheat.codes} for cheat in guilty]
            result['without'] = run(options, rom, check_code, [cheat for cheat in cheats if cheat not in guilty] or cheats[:1], keys, check_code)[:2]
            shutil.rmtree(os.path.join(options.out, 'run-' + check_code), ignore_errors=True)
    except (OSError, subprocess.CalledProcessError, ValueError) as e:
        result['error'] = str(e)
    with lock:
        with open(os.path.join(options.out, 'results.jsonl'), 'a') as f:
            f.write(json.dumps(result) + '\n')
        print('ok ' if result.get('draws') and not result.get('crashes') else 'BAD', check_code, title, [c['name'] for c in result['to blame']], result.get('error', ''), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('menu', 'cheats', 'report', 'roms', 'out'):
        parser.add_argument(name)
    parser.add_argument('-j', '--jobs', type=int, default=2)
    parser.add_argument('-m', '--match', default='')
    parser.add_argument('-n', '--count', type=int, default=10)
    parser.add_argument('--keys')
    parser.add_argument('--no-blame', action='store_true')
    options = parser.parse_args()
    options.menu, options.out = os.path.abspath(options.menu), os.path.abspath(options.out)
    os.makedirs(os.path.join(options.out, 'shots'), exist_ok=True)
    keys = {}
    if options.keys:
        with open(options.keys) as f:
            keys = json.load(f)
    done = set()
    if os.path.exists(os.path.join(options.out, 'results.jsonl')):
        with open(os.path.join(options.out, 'results.jsonl')) as f:
            done = {json.loads(line)['check_code'] for line in f}
    rom_of = {code: os.path.join(options.roms, rom) for rom, code, _ in roms(options.roms)}
    jobs = []
    with open(options.report, encoding='utf-8') as f:
        for row in csv.DictReader(f, delimiter='\t'):
            code, path = row['check code'], os.path.join(options.cheats, row['ROM'] + '.datel.txt')
            if code not in done and code in rom_of and options.match.lower() in row['ROM'].lower() and os.path.exists(path):
                done.add(code)
                jobs.append((rom_of[code], path, code, keys.get(code) or default_keys()))
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        for future in [pool.submit(test, options, *job) for job in jobs]:
            future.result()


if __name__ == '__main__':
    main()
