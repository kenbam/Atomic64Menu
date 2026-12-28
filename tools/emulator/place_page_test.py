#!/usr/bin/env python3
"""place_page_test.py MENU_ROM OUT_DIR ROM_A ROM_B

Opens the page of ROM_A, then the one of ROM_B, and presses buttons from its first frame on. What happens must only depend on the
place in ROM_B: the page must not use what it knew of ROM_A, and no button may change after it is shown. The card is slow and has
texts for ROM_B, so that its page takes long. Both games need a save on the cartridge and have to work with suspend_test.py, which
makes their places. The ROMs are only read.
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys

import suspend_test
from library_test import make_card

OPEN_B = ['draw 1', 'wait 600', 'press A 6 200', 'shot page-a', 'press B 6 100', 'press D 3 2']
END = ['wait 1500', 'shot result', 'quit']
# The page takes no input while it opens, so A comes again and again
AGAIN = [*OPEN_B, *['press A 2 5'] * 60, *END]
ONCE = [*OPEN_B, 'press A 3 60', 'press A 3 60', *END]
FRAMES = 40
EVERY_FRAME = [*OPEN_B, 'press A 2 1', *(step for i in range(FRAMES) for step in (f'shot frame{i}', 'wait 1')), 'wait 300', 'shot final', 'quit']
TEXTS = ('description', 'hook', 'why_play', 'vibe', 'notable', 'context', 'play_curator_note', 'tags', 'warnings', 'museum_card')
CONFIG = ('[menu]\nschema_revision=1\nfirst_run=0\nsoundfx_enabled=0\nbgm_enabled=0\ndefault_directory=/A\n'
          'loading_progress_bar_enabled=0\n')


def names(image, folder):
    listing = subprocess.run(['mdir', '-/', '-b', '-i', image, folder], capture_output=True, text=True).stdout
    return [line.rsplit('/', 1)[-1] for line in listing.splitlines()]


def changed_card(image, out):
    later = image + '.later'
    subprocess.run([sys.executable, os.path.join(suspend_test.HERE, 'card_state.py'), image, os.path.join(out, 'card.state'), later], check=True)
    return later


def make_place(options, rom, letter):
    """Returns the files of a suspended game: its place, and its save if it has one."""
    folder = os.path.join(options.out, 'place-' + letter)
    os.makedirs(folder)
    image = os.path.join(folder, 'card.img')
    make_card(image, rom, options.texts)
    later = changed_card(image, suspend_test.run(options, folder, 'suspend', image, suspend_test.SUSPEND))
    place = names(later, '::/menu/suspended')[0]
    files = {}
    for source, target in ((f'::/menu/suspended/{place}', f'menu/suspended/{place}'), ('::/A/saves/game.sav', f'A/saves/{letter}.sav')):
        copy = os.path.join(folder, os.path.basename(target))
        subprocess.run(['mcopy', '-n', '-i', later, source, copy], check=True)
        files[target] = copy
    return files


def play(options, name, files, steps, look):
    folder = os.path.join(options.out, name)
    os.makedirs(folder)
    image = os.path.join(folder, 'card.img')
    config, text = os.path.join(folder, 'config.ini'), os.path.join(folder, 'text.txt')
    for path, content in ((config, f'{CONFIG}look={look}\n'), (text, 'A text. ' * 200)):
        with open(path, 'w') as f:
            f.write(content)
    code = suspend_test.read(options.roms[1])[0x3B:0x3F].decode()
    extra = [(options.roms[1], 'A/b.z64'), (options.texts[0][0], 'A/a.ini'), (options.texts[0][0], 'A/b.ini'), (config, 'menu/config.ini')]
    extra += [(text, f'menu/metadata/{"/".join(code)}/{name}.txt') for name in TEXTS]
    make_card(image, options.roms[0], extra + [(source, target) for target, source in files.items()])
    subprocess.run(['mren', '-i', image, '::/A/game.z64', 'a.z64'], check=True)
    later = changed_card(image, suspend_test.run(options, folder, 'play', image, steps, 'RIG_SD_READ_US=8000'))
    return names(later, '::/menu/suspended'), subprocess.run(['mtype', '-i', later, '::/menu/history.ini'], capture_output=True, text=True).stdout


def buttons(path):
    """Where the look Friday Night has its buttons, as lines of (red, green, blue)."""
    with open(path, 'rb') as f:
        assert f.readline() == b'P6 640 480 255\n'
        width, data = 640, f.read()
    return [[tuple(data[i:i + 3]) for i in range((y * width + 345) * 3, (y * width + 600) * 3, 3)] for y in range(285, 397)]


def is_page(lines):
    """The selected button is yellow."""
    return sum(r > 220 and 170 < g < 220 and b < 80 for line in lines for r, g, b in line) > 1500


def is_same(lines, others):
    """A picture can be a line higher than the next one."""
    def differences(shift):
        pairs = [(a, b) for y in range(2, len(lines) - 2) for a, b in zip(lines[y], others[y + shift])]
        return sum(max(abs(p - q) for p, q in zip(a, b)) > 60 for a, b in pairs) / len(pairs)
    return min(map(differences, (-1, 0, 1))) < 0.02


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('menu')
    parser.add_argument('out')
    parser.add_argument('roms', nargs=2)
    parser.add_argument('-j', '--jobs', type=int, default=1)
    options = parser.parse_args()
    options.out = os.path.abspath(options.out)
    shutil.rmtree(options.out, ignore_errors=True)
    os.makedirs(options.out)
    options.texts = []
    for name, target, text in (('game.ini', 'A/game.ini', 'in_game_panel=1\n'), ('config.ini', 'menu/config.ini', CONFIG)):
        with open(os.path.join(options.out, name), 'w') as f:
            f.write(text)
        options.texts.append((os.path.join(options.out, name), target))

    pool = concurrent.futures.ThreadPoolExecutor(options.jobs)
    a, b = pool.map(lambda rom, letter: make_place(options, rom, letter), options.roms, 'ab')
    place_b = next(target for target in b if target.endswith('.state')).rsplit('/', 1)[-1]
    newer = os.path.join(options.out, 'newer.sav')
    save = bytearray(suspend_test.read(b['A/saves/b.sav']))
    save[0] ^= 1
    with open(newer, 'wb') as f:
        f.write(save)

    shown = pool.submit(play, options, 'buttons', b, EVERY_FRAME, 1)
    cases = (
        ('only A has a place', a, AGAIN, 0, False, True),
        ('only B has a place', b, AGAIN, 0, True, True),
        ('B has a newer save, so it asks', {**a, **b, 'A/saves/b.sav': newer}, ONCE, 0, False, False))
    played = pool.map(lambda case: play(options, case[0].replace(' ', '-').replace(',', ''), *case[1:4]), cases)
    failed = False
    for (name, *_, goes_on, starts), (found, history) in zip(cases, played):
        went_on, started = place_b.replace('.state', '.used') in found, 'b.z64' in history
        ok = went_on == goes_on and started == starts
        failed |= not ok
        print(f'{"ok" if ok else "FAILED"}: {name}: B {"started" if started else "did not start"}{", from its place" if went_on else ""}', flush=True)

    shown.result()
    shots = os.path.join(options.out, 'buttons', 'play')
    final = buttons(os.path.join(shots, 'final.ppm'))
    pages = [lines for lines in (buttons(os.path.join(shots, f'frame{i}.ppm')) for i in range(FRAMES)) if is_page(lines)]
    changed = sum(not is_same(lines, final) for lines in pages)
    ok = is_page(final) and pages and not changed
    failed |= not ok
    print(f'{"ok" if ok else "FAILED"}: buttons of B: {changed} of {len(pages)} pictures have other ones than the last', flush=True)
    sys.exit(failed)


if __name__ == '__main__':
    main()
