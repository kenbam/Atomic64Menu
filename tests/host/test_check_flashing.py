#!/usr/bin/env python3
"""Flashing is found, and slow changes, small areas and the edge of what is allowed are not."""
import os
import subprocess
import sys
import tempfile

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'emulator', 'check_flashing.py')
WIDTH, HEIGHT = 128, 96
BLACK, GRAY, WHITE, RED, DARK_RED = b'\0\0\0', b'\x40\x40\x40', b'\xff\xff\xff', b'\xff\0\0', b'\x40\0\0'


def is_ok(times_per_second, colors, share=1.0):
    with tempfile.TemporaryDirectory() as folder:
        for i in range(700):
            color = colors[int(i * 1001 / 60000 * times_per_second * 2) % 2]
            wide = int(WIDTH * share)
            with open(f'{folder}/a-{i:04}.ppm', 'wb') as f:
                f.write(b'P6\n%d %d\n255\n' % (WIDTH, HEIGHT) + (color * wide + BLACK * (WIDTH - wide)) * HEIGHT)
        return subprocess.run([sys.executable, TOOL, folder], stdout=subprocess.DEVNULL).returncode == 0


assert not is_ok(15, (BLACK, WHITE))
assert not is_ok(4, (BLACK, WHITE))
assert is_ok(2.9, (BLACK, WHITE))
assert is_ok(15, (BLACK, GRAY))             # Under 10 % of white
assert is_ok(15, (BLACK, WHITE), 0.2)
assert not is_ok(15, (BLACK, WHITE), 0.25)
assert not is_ok(4, (DARK_RED, RED))
