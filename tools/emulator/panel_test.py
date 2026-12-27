#!/usr/bin/env python3
"""panel_test.py MENU_ROM OUT_DIR ROM... [-j JOBS]

Starts each game without the panel (src/suspend) and with it, presses the same buttons, opens the panel, continues, and
exits to the menu. OUT_DIR gets one line per game in results.jsonl, and a picture: the game without the panel, below it the
same moments with it, then the panel, just after Continue, and the menu. Run it again to continue. The ROMs are only read.
"""
import argparse
import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import zlib

from library_test import make_card

HERE = os.path.dirname(os.path.abspath(__file__))
# PANEL_TEST_RUN can name another command with the same arguments, one that uses another computer for example
RUN = shlex.split(os.environ.get('PANEL_TEST_RUN', '')) or ['bash', os.path.join(HERE, 'run.sh')]
WIDTH, HEIGHT, COLUMNS = 320, 240, 6
MENU = ['draw 0', 'wait 300', 'press A 4 120', 'press A 4 1']


def chunk(kind, data):
    return len(data).to_bytes(4, 'big') + kind + data + zlib.crc32(kind + data).to_bytes(4, 'big')


def look(name):
    """Drawing is off in between, because that is much faster."""
    return ['draw 1', 'wait 30', f'shot {name}', 'draw 0']


IPL3 = [f'mem {address:08X} 32' for address in range(0x80000160, 0x80000300, 32)]
PLAY = ['wait 900', *IPL3, *look('t1'), 'press START 4 60', 'press START 4 200', 'press A 4 200', *look('t2')]
PLAY_ON = ['press START 4 100', 'press A 4 300', 'press A 4 400', *look('t3'), 'wait 900', *look('t4')]
# Some games read the controller less often, so this holds longer than half a second
OPEN = ['press RT+Z+START 100 20']
PANEL = ['draw 1', *OPEN, 'shot p1', 'press D 4 10', 'press U 4 10', 'press A 4 30', 'shot p2', 'draw 0']
# The last row, with or without the one to suspend the game
EXIT = ['draw 1', *OPEN, 'press D 4 10', 'press D 4 10', 'shot p3', 'press A 4 90', 'mark menu', 'wait 260', 'shot p4']


def run(folder, options, rom, name, steps, panel):
    out = os.path.join(folder, name)
    os.makedirs(out)
    image, script, settings = (os.path.join(out, file) for file in ('card.img', 'keys.txt', 'game.ini'))
    with open(settings, 'w') as f:
        f.write(f'in_game_panel={int(panel)}\n')
    config = os.path.join(out, 'config.ini')
    with open(config, 'w') as f:
        f.write('[menu]\nschema_revision=1\nfirst_run=0\nsoundfx_enabled=0\nbgm_enabled=0\ndefault_directory=/A\n'
                'loading_progress_bar_enabled=0\n')
    make_card(image, rom, [(settings, 'A/game.ini'), (config, 'menu/config.ini')])
    with open(script, 'w') as f:
        f.write('\n'.join(step for step in MENU + steps + ['quit'] if not (options.draw and step == 'draw 0')))
    environment = dict(os.environ, RIG_TIMEOUT='600', RIG_RENDER_THREADS='4', RIG_NO_PNG='1')
    subprocess.run([*RUN, options.menu, image, script, out, 'RIG_REAL_MEMSIZE=1', 'RIG_SD_READ_US=1',
                    'RIG_SD_READ_SECTOR_NS=0'], env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.remove(image)
    with open(os.path.join(out, 'events.log'), errors='replace') as f:
        return f.read()


def crashes(log):
    """Exceptions except for the watch, with their code and address."""
    return sorted({' '.join(line.split()[2:4]) for line in log.splitlines() if line.startswith('EXC') and 'code=23' not in line})


def memory(log):
    """What the words behind the exception vectors were when they were first looked at."""
    words = {}
    for address, data in re.findall(r'^MEM \S+ (\S+) (\S+)', log, re.M):
        for i in range(0, len(data) // 8):
            words.setdefault(int(address, 16) % 0x1000 + i * 4, data[i * 8:i * 8 + 8])
    return words


def kept_words():
    with open(os.path.join(HERE, '../../src/boot/ipl3_words.h')) as f:
        return [int(word, 16) for word in re.findall('0x80000([0-9A-F]{3})', f.read())]


def changed_words(off, on):
    """The words that games check and that are different with the panel."""
    return [f'{word:03X}' for word in kept_words() if off.get(word) != on.get(word)]


def thumbnail(path):
    try:
        with open(path, 'rb') as f:
            width, height = map(int, f.readline().split()[1:3])
            data = f.read()
    except OSError:
        return [b'\x60\0\x30' * WIDTH] * HEIGHT
    columns = [x * width // WIDTH * 3 for x in range(WIDTH)]
    lines = [data[y * height // HEIGHT * width * 3:][:width * 3].ljust(width * 3, b'\0') for y in range(HEIGHT)]
    return [b''.join(line[x:x + 3] for x in columns) for line in lines]


def write_sheet(path, pictures):
    rows = []
    for i in range(0, len(pictures), COLUMNS):
        images = [thumbnail(p) for p in pictures[i:i + COLUMNS]]
        images += [[bytes(WIDTH * 3)] * HEIGHT] * (COLUMNS - len(images))
        rows += [b'\0' + b''.join(image[y] for image in images) for y in range(HEIGHT)]
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', b''.join(n.to_bytes(4, 'big') for n in (WIDTH * COLUMNS, len(rows))) + b'\x08\x02\0\0\0'))
        f.write(chunk(b'IDAT', zlib.compress(b''.join(rows))) + chunk(b'IEND', b''))


def test(rom, options):
    name = re.sub(r'[^A-Za-z0-9]+', '-', os.path.splitext(os.path.basename(rom))[0])[:50]
    folder = os.path.join(options.out, 'run-' + name)
    shutil.rmtree(folder, ignore_errors=True)
    off = run(folder, options, rom, 'off', PLAY + PLAY_ON, False)
    on = run(folder, options, rom, 'on', PLAY + PANEL + PLAY_ON + EXIT, True)
    # The panel turns the watch off when it opens, and on again if the game goes on
    left_game = re.findall(r'^WATCHLO \S+ (\S+) pc=807F', on, re.M)[-1:] == ['00000000']
    result = {
        'rom': os.path.basename(rom),
        'installed': 'WATCHLO' in on and memory(on).get(0x180, '').startswith('08'),
        'changed_words': changed_words(memory(off), memory(on)),
        'closed': re.findall(r'^PANEL changed (.*)', on, re.M),
        'menu': left_game and bool(re.search(r'^SEG menu .*fps= *[1-9]', on, re.M)),
        'crashes_off': crashes(off),
        'crashes_on': crashes(on),
    }
    pictures = [os.path.join(folder, 'off', f't{i}.ppm') for i in (1, 2, 3, 4)] + [''] * 2
    pictures += [os.path.join(folder, 'on', f'{shot}.ppm') for shot in ('t1', 't2', 't3', 't4', 'p1', 'p2', 'p3', 'p4')]
    write_sheet(os.path.join(options.out, name + '.png'), pictures)
    if not options.keep:
        shutil.rmtree(folder)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('menu')
    parser.add_argument('out')
    parser.add_argument('roms', nargs='+')
    parser.add_argument('-j', '--jobs', type=int, default=1)
    parser.add_argument('--draw', action='store_true', help='always draw. Slow, for games where the emulator stops when drawing starts')
    parser.add_argument('--keep', action='store_true', help='keep the logs')
    options = parser.parse_args()
    os.makedirs(options.out, exist_ok=True)
    results = os.path.join(options.out, 'results.jsonl')
    done = set()
    if os.path.exists(results):
        with open(results) as f:
            done = {json.loads(line)['rom'] for line in f}
    roms = [rom for rom in options.roms if os.path.basename(rom) not in done]
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        for future in concurrent.futures.as_completed([pool.submit(test, rom, options) for rom in roms]):
            try:
                line = json.dumps(future.result())
            except (OSError, subprocess.SubprocessError) as error:
                print(error, file=sys.stderr)
                continue
            print(line, flush=True)
            with open(results, 'a') as f:
                f.write(line + '\n')


if __name__ == '__main__':
    main()
