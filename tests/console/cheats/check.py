#!/usr/bin/env python3
"""Compares what the test game saw with what the codes in starter.c should do.

check.py console ROM...     start each ROM once on a console, see tools/console/console.py for what that needs
check.py log NAME LOG       the same for a log: PAGE lines of an emulator, or BEAT lines read from the SC64. NAME is that of the ROM
"""
import os
import re
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'console'))

RESULTS = 0x033FF000    # Where game.c writes them, as the SC64 counts
F = 0x11111111
# What it is, the value with the cheats, and without them
PAGES = [
    [('8 bit', 0x11AB1111, F), ('16 bit', 0xBEEF1111, F), ('16 bit at an odd address', 0x11CAFE11, F),
     ('repeated 1 and 2', 0x10001001, F), ('repeated 3 and 4', 0x10021003, F), ('behind the last repetition', F, F)],
    [('D0, not equal', F, F), ('D0, equal', 0x77111111, F), ('D1, not equal', F, F), ('D1, equal', 0x56781111, F),
     ('D2, equal', F, F), ('D2, not equal', 0x99111111, F)],
    [('D3, equal', F, F), ('D3, not equal', 0x34561111, F), ('written before the start', lambda v: v >> 16 == 0x4321 and v & 0xFF == 0x65, None),
     ('the same later, must not come back', F, F), ('memory size', 0x400000, None), ('unexpected exceptions', 0, 0)],
    # The game overwrites the cheats while it runs
    [('registers that changed', 0, 0), ('HI or LO changed', 0, 0), ('the cheats are back', 0x43484541, 0)],
]


def read_console(rom):
    """[(page, round, values)] of about a minute."""
    import console
    os.environ.pop('CARD_WRITES', None)
    console.boot(rom)
    reads = []
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'results')
        for _ in range(12):
            subprocess.run([console.DEPLOYER, 'dump', hex(RESULTS), '32', path], check=True, stdout=subprocess.DEVNULL)
            with open(path, 'rb') as f:
                magic, position, *values = struct.unpack('>8I', f.read())
            if magic == 0x42454154:
                reads.append((position // 1000000, position % 1000000, values))
            time.sleep(3)
    return reads


def read_log(path):
    reads = []
    with open(path, encoding='utf8', errors='replace') as f:
        for line in f:
            beat = re.search(r'BEAT n=(\d+) fields=(\w+) loops=(\w+) mode=(\w+) underruns=(\w+) sp=(\w+) dp=(\w+)', line)
            page = re.search(r'([\d.]+) PAGE (\d)((?: [0-9A-F]{8}){6})', line)
            if beat:
                # A small number is shown as the name of a screen of the menu. NONE is 0
                values = [int(v) if v.isdigit() else 0 if v == 'NONE' else -1 for v in beat.groups()[1:5]] + [int(v, 16) for v in beat.groups()[5:]]
                reads.append((int(beat[1]) // 1000000, int(beat[1]) % 1000000, values))
            elif page:
                reads.append((int(page[2]), float(page[1]), [int(v, 16) for v in page[3].split()]))
    return reads


def check(name, reads):
    print(f'== {name}')
    # The memory of the SC64 keeps the numbers of an earlier start
    if len({position for _, position, _ in reads}) < 2:
        print('  HANGS, the numbers do not move')
        return False
    good = True
    for number, page in enumerate(PAGES):
        for i, (what, with_cheats, without) in enumerate(page):
            values = sorted({v[i] for p, _, v in reads if p == number})
            expected = without if name.startswith('no_cheats') else with_cheats
            right = expected is None or bool(values) and all(expected(v) if callable(expected) else v == expected for v in values)
            good = good and right
            result = 'not checked' if expected is None else 'ok' if right else 'WRONG' if values else 'NOT SEEN'
            print(f"  {result:12}{what}: {' '.join(f'{v:08X}' for v in values)}")
    return good


if __name__ == '__main__':
    command, args = (sys.argv[1:2] or [''])[0], sys.argv[2:]
    if command == 'console' and args:
        results = [check(os.path.basename(rom), read_console(rom)) for rom in args]
    elif command == 'log' and len(args) == 2:
        results = [check(args[0], read_log(args[1]))]
    else:
        sys.exit(__doc__)
    sys.exit(not all(results))
