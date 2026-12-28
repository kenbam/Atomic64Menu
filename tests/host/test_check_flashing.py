#!/usr/bin/env python3
"""Flashing is found, and slow changes, small areas and the edge of what is allowed are not."""
import os
import subprocess
import sys
import tempfile

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'emulator', 'check_flashing.py')
WIDTH, HEIGHT = 128, 96
BLACK, GRAY, WHITE, RED, DARK_RED = b'\0\0\0', b'\x40\x40\x40', b'\xff\xff\xff', b'\xff\0\0', b'\x40\0\0'


def is_quiet(width, height, get_line):
    with tempfile.TemporaryDirectory() as folder:
        for i in range(700):
            with open(f'{folder}/a-{i:04}.ppm', 'wb') as f:
                f.write(b'P6\n%d %d\n255\n' % (width, height) + get_line(i) * height)
        return subprocess.run([sys.executable, TOOL, folder], stdout=subprocess.DEVNULL).returncode == 0


def is_ok(times_per_second, colors, share=1.0):
    wide = int(WIDTH * share)
    return is_quiet(WIDTH, HEIGHT, lambda i: colors[int(i * 1001 / 60000 * times_per_second * 2) % 2] * wide + BLACK * (WIDTH - wide))


def lines_are_ok(times_per_second):
    """Lines of 2 pixels, one in every place, that move to the next place so often."""
    return is_quiet(640, 24, lambda i: b''.join(WHITE if (x - int(i / 60 * times_per_second * 20)) % 20 < 2 else BLACK for x in range(640)))


assert not is_ok(15, (BLACK, WHITE))
assert not is_ok(4, (BLACK, WHITE))
assert is_ok(2.9, (BLACK, WHITE))
assert is_ok(15, (BLACK, GRAY))             # Under 10 % of white
assert is_ok(15, (BLACK, WHITE), 0.2)
assert not is_ok(15, (BLACK, WHITE), 0.25)
assert not is_ok(4, (DARK_RED, RED))
assert lines_are_ok(1)
