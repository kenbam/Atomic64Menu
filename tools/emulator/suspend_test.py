#!/usr/bin/env python3
"""suspend_test.py MENU_ROM OUT_DIR ROM... [-j JOBS]

Suspends each game in one emulator and goes on in a second one that only gets the SD card. All 8 MB and the registers have to
be the same when the game goes on as when it was suspended. OUT_DIR gets a picture per game: before, the panel, the game while
it is suspended, the menu, then the page of the game and what it did after that. The ROMs are only read.
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys

from library_test import make_card
from panel_test import MENU, OPEN, RUN, write_sheet

HERE = os.path.dirname(os.path.abspath(__file__))
STATE_MEMORY_OFFSET = 0x3000
# The handlers in low memory belong to the menu, the emulator leaves them out
CODE = [range(0x190, 0x300), range(0x360, 0x3F0)]

SUSPEND = [*MENU, 'draw 1', 'wait 900', 'press START 4 60', 'press START 4 200', 'press A 4 200', 'wait 600', 'shot before', *OPEN,
           'press D 4 10', 'shot row', 'press A 4 35', 'shot suspending', 'wait 2000', 'shot kept', 'quit']
GO_ON = ['draw 1', 'wait 300', 'press A 4 120', 'shot page', 'press A 4 320', 'wait 200', 'shot on1', 'wait 300', 'shot on2',
         'press START 4 100', 'press A 4 100', 'shot on3', 'quit']


def run(options, folder, name, image, steps):
    out = os.path.join(folder, name)
    os.makedirs(out)
    script, changes = os.path.join(out, 'keys.txt'), os.path.join(out, 'card.state')
    with open(script, 'w') as f:
        f.write('\n'.join(steps))
    environment = dict(os.environ, RIG_TIMEOUT='900', RIG_RENDER_THREADS='4', RIG_NO_PNG='1')
    subprocess.run([*RUN, options.menu, image, script, out, 'RIG_REAL_MEMSIZE=1', 'RIG_SD_READ_US=1', 'RIG_SD_READ_SECTOR_NS=0',
                    'RIG_PANEL_RAM=1', f'RIG_CARD_STATE={changes}'], env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return out


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def count_changes(before, after):
    return sum(a != b for a, b in zip(before, after)) if before != after else 0


def without_code(memory):
    memory = bytearray(memory)
    for part in CODE:
        memory[part.start:part.stop] = bytes(len(part))
    return bytes(memory)


def test(rom, options):
    name = re.sub(r'[^A-Za-z0-9]+', '-', os.path.splitext(os.path.basename(rom))[0])[:50]
    folder = os.path.join(options.out, 'run-' + name)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    settings, config, image, later = (os.path.join(folder, file) for file in ('game.ini', 'config.ini', 'card.img', 'later.img'))
    with open(settings, 'w') as f:
        f.write('in_game_panel=1\n')
    with open(config, 'w') as f:
        f.write('[menu]\nschema_revision=1\nfirst_run=0\nsoundfx_enabled=0\nbgm_enabled=0\ndefault_directory=/A\n'
                'loading_progress_bar_enabled=0\n')
    make_card(image, rom, [(settings, 'A/game.ini'), (config, 'menu/config.ini')])
    first = run(options, folder, 'suspend', image, SUSPEND)
    result = 'no state on the card'
    second = os.path.join(folder, 'go-on')
    subprocess.run([sys.executable, os.path.join(HERE, 'card_state.py'), image, os.path.join(first, 'card.state'), later], check=True)
    state = os.path.join(folder, 'game.state')
    subprocess.run(['mcopy', '-n', '-i', later, '::/menu/suspended/*.state', state], stderr=subprocess.DEVNULL)
    if os.path.exists(state):
        second = run(options, folder, 'go-on', later, GO_ON)
        suspended = read(os.path.join(first, 'open.ram'))
        written = count_changes(without_code(read(state)[STATE_MEMORY_OFFSET:]), suspended)
        try:
            changed = count_changes(suspended, read(os.path.join(second, 'close.ram')))
            registers = read(os.path.join(first, 'open.txt')) == read(os.path.join(second, 'close.txt'))
            result = f'file {written} bytes different, memory {changed} bytes different, registers {"the same" if registers else "DIFFERENT"}'
        except FileNotFoundError:
            result = f'file {written} bytes different, never went on'
    pictures = [os.path.join(first, f'{shot}.ppm') for shot in ('before', 'row', 'suspending', 'kept')] + [''] * 2
    pictures += [os.path.join(second, f'{shot}.ppm') for shot in ('page', 'on1', 'on2', 'on3')]
    write_sheet(os.path.join(options.out, name + '.png'), pictures)
    if not options.keep:
        shutil.rmtree(folder)
    return f'{os.path.basename(rom)}: {result}'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('menu')
    parser.add_argument('out')
    parser.add_argument('roms', nargs='+')
    parser.add_argument('-j', '--jobs', type=int, default=1)
    parser.add_argument('--keep', action='store_true', help='keep the cards and logs')
    options = parser.parse_args()
    options.out = os.path.abspath(options.out)
    os.makedirs(options.out, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        for future in concurrent.futures.as_completed([pool.submit(test, rom, options) for rom in options.roms]):
            print(future.result(), flush=True)


if __name__ == '__main__':
    main()
