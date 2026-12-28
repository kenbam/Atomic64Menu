#!/usr/bin/env python3
"""A crash screen in a picture fails the run, and no other picture does."""
import os
import subprocess
import sys
import tempfile

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'emulator')
sys.path.insert(0, TOOLS)
import crash_screen  # noqa: E402

WIDTH, HEIGHT = 640, 240
GROUND, TEXT, WHITE = (0, 40, 48), (128, 144, 144), (232, 232, 208)
SHAPES = {letter: shape for shape, letter in crash_screen.LETTERS.items()}


class Picture:
    def __init__(self, color, height=HEIGHT):
        self.height, self.pixels = height, bytearray(bytes(color) * (WIDTH * height))

    def box(self, x, y, width, height, color):
        for row in range(y, y + height):
            self.pixels[(row * WIDTH + x) * 3:(row * WIDTH + x + width) * 3] = bytes(color) * width

    def write(self, x, y, text, ink, paper):
        for i, letter in enumerate(text):
            for row, bits in enumerate(SHAPES[letter]):
                for column in range(8):
                    at = ((y + row) * WIDTH + x + i * 8 + column) * 3
                    self.pixels[at:at + 3] = bytes(ink if bits & 0x80 >> column else paper)

    def save(self, path):
        with open(path, 'wb') as f:
            f.write(b'P6 %d %d 255\n' % (WIDTH, self.height) + self.pixels)


def inspector(title, lines, page):
    picture = Picture(GROUND)
    picture.box(0, 0, WIDTH, 12, TEXT)
    picture.box(0, 224, WIDTH, 16, TEXT)
    picture.write(64, 2, title, GROUND, TEXT)
    for i, line in enumerate(lines):
        picture.write(48, 16 + i * 8, line, WHITE, GROUND)
    picture.write(64, 226, f'LibDragon Inspector | preview (2026-09-15, 39d0d60) | Page {page}/6', GROUND, TEXT)
    return picture


def console(lines):
    picture = Picture((0, 0, 0))
    for i, line in enumerate(lines):
        picture.write(64, 8 + i * 8, line, (248, 248, 248), (0, 0, 0))
    return picture


def run(script, pictures, old=()):
    """Exit code, output and the files that are left."""
    with tempfile.TemporaryDirectory() as out:
        path = f'{out}/script.txt'
        with open(path, 'w', encoding='utf-8') as f:
            f.write(script)
        subprocess.run([sys.executable, f'{TOOLS}/crash_screen.py', '--script', path], check=True)
        for name, picture in pictures.items():
            picture.save(f'{out}/{name}.ppm')
            if name in old:
                os.utime(f'{out}/{name}.ppm', (1, 1))
        result = subprocess.run([sys.executable, f'{TOOLS}/crash_screen.py', '--run', out], capture_output=True, text=True, check=False)
        assert not result.stderr, result.stderr
        return result.returncode, result.stdout.strip(), sorted(os.listdir(out))


NULL = 'NULL pointer dereference (read) exception at PC:800713C0'
crash = inspector('CPU Exception', [NULL, 'Exception address: 00000000', '', 'Backtrace:', '    look_text (src/menu/looks/look_text.c:233)', '    main (src/main.c:10)'], 1)
no_trace = inspector('CPU Exception', [NULL, 'Exception address: 00000000'], 1)
assertion = inspector('CPU Assertion', ['ASSERTION FAILED: ycur < 2048', '', 'Backtrace:', '    draw (src/menu/a.c:7)'], 1)
versions = inspector('Versions', ['libdragon.version:', '    branch: preview'], 5)
rsp = console(['RSP CRASH | rspq | rspq_wait (rspq.c:1)', 'PC:03c | STATUS:   3 [halt broke ]'])
scrolled = console(['s7:00000000 gp:00000000', '-' * 47 + 'COP0 Registers--'])
blue, white, black, dark = (Picture(color) for color in ((0, 0, 248), (248, 248, 248), (0, 0, 0), GROUND))
bars = Picture(GROUND)
bars.box(0, 0, WIDTH, 12, TEXT)
bars.box(0, 224, WIDTH, 16, TEXT)
words = console(['The menu writes about an RSP CRASH here', 'LibDragon Inspector'])
large = Picture((248, 248, 248), 480)

SCRIPT = 'wait 9\nshot a\npress A\nshot b # last\nquit\n'
function = 'look_text (src/menu/looks/look_text.c:233)'
assert run(SCRIPT, {'a': blue, 'b': crash})[:2] == (3, f'CRASH SCREEN at shot b: {NULL} in {function}')
assert run(SCRIPT, {'a': no_trace, 'b': versions})[:2] == (3, f'CRASH SCREEN at shot a: {NULL}')
assert run(SCRIPT, {'a': versions, 'b': crash})[:2] == (3, f'CRASH SCREEN at shot a: {NULL} in {function}')
assert run(SCRIPT, {'b': versions})[:2] == (3, 'CRASH SCREEN at shot b: Versions, Page 5/6 of the crash screen. The PC is on page 1')
assert run(SCRIPT, {'b': assertion})[1] == 'CRASH SCREEN at shot b: ASSERTION FAILED: ycur < 2048 in draw (src/menu/a.c:7)'
assert run(SCRIPT, {'b': rsp})[1] == 'CRASH SCREEN at shot b: RSP CRASH | rspq | rspq_wait (rspq.c:1)'
assert run(SCRIPT, {'b': scrolled})[:2] == (3, 'CRASH SCREEN at shot b: RSP crash')
assert run('record film 2\nwait 9\n', {'film-0000': blue, 'film-0001': crash})[1].startswith('CRASH SCREEN at shot film-0001: NULL')

# After the last shot of the script
code, text, files = run(SCRIPT, {'a': blue, 'b': white, 'crash-check-1': crash})
assert code == 3 and text.startswith('CRASH SCREEN at shot crash-check-1, just before the end or a reset: NULL') and 'crash-check-1.ppm' in files

for picture in (blue, white, black, dark, bars, words, large):
    assert run(SCRIPT, {'a': picture, 'b': picture, 'crash-check-1': picture}) == (0, '', ['a.ppm', 'b.ppm', 'script.txt'])
# Pictures of an earlier run
assert run(SCRIPT, {'a': blue, 'b': crash}, old=['b'])[0] == 0
assert run(SCRIPT, {'a': blue, 'other': crash})[0] == 0
assert run(SCRIPT, {})[0] == 0

# Shots before each end and reset. Only a loop with a reset is written out
add = crash_screen.add_shots
assert add('wait 9\n') == 'wait 9\nshot crash-check-1\nquit\n'
assert add('repeat 3\nshot a\nend\n') == 'repeat 3\nshot a\nend\nshot crash-check-1\nquit\n'
assert add('repeat 2\nrepeat 2\nwait 1\nend\nreset # now\nend\n') == \
    'repeat 2\nwait 1\nend\nshot crash-check-1\nreset # now\nrepeat 2\nwait 1\nend\nshot crash-check-2\nreset # now\nshot crash-check-3\nquit\n'
assert add('wait 9\nmenu\n').startswith('wait 9\nshot crash-check-1\nmenu\n')
assert add(add(SCRIPT)) == add(SCRIPT)
