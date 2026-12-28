#!/usr/bin/env python3
"""Finds the crash screens of libdragon in the screenshots (.ppm) of the test rig. A release build shows a crash only on the screen.

crash_screen.py PICTURE...: prints the text of each crash screen
crash_screen.py --script FILE: adds shots to a script before it quits or resets, so that no crash goes unseen
crash_screen.py --run OUT_DIR: exit 3 if a shot of this run has a crash screen, and otherwise deletes the added shots
"""
import os
import re
import sys

WIDTH, HEIGHT = 640, 240
CHARACTER = 8
# The letters 32 to 126 of libdragon's font.h
FONT = bytes.fromhex(
    '0000000000000000183c3c18180018006c6c6c00000000006c6cfe6cfe6c6c00187ec07c06fc180000c6cc183066c600386c3876dccc7600'
    '30306000000000001830606060301800603018181830600000663cff3c6600000018187e1818000000000000001818300000007e00000000'
    '0000000000181800060c183060c080007ccedef6e6c67c00307030303030fc0078cc0c3860ccfc0078cc0c380ccc78001c3c6cccfe0c1e00'
    'fcc0f80c0ccc78003860c0f8cccc7800fccc0c183030300078cccc78cccc780078cccc7c0c18700000181800001818000018180000181830'
    '183060c06030180000007e007e0000006030180c183060003c660c18180018007cc6dededcc07c003078ccccfccccc00fc66667c6666fc00'
    '3c66c0c0c0663c00f86c6666666cf800fe6268786862fe00fe6268786860f0003c66c0c0ce663a00ccccccfccccccc007830303030307800'
    '1e0c0c0ccccc7800e6666c786c66e600f06060606266fe00c6eefefed6c6c600c6e6f6decec6c600386cc6c6c66c3800fc66667c6060f000'
    '7cc6c6c6d67c0e00fc66667c6c66e6007cc6e0780ec67c00fcb4303030307800ccccccccccccfc00cccccccccc783000c6c6c6c6d6fe6c00'
    'c6c66c386cc6c600cccccc7830307800fec68c183266fe007860606060607800c06030180c060200781818181818780010386cc600000000'
    '00000000000000ff30301800000000000000780c7ccc7600e060607c6666dc00000078ccc0cc78001c0c0c7ccccc7600000078ccfcc07800'
    '386c64f06060f000000076cccc7c0cf8e0606c766666e60030007030303078000c001c0c0ccccc78e060666c786ce6007030303030307800'
    '0000ccfefed6d6000000b8cccccccc00000078cccccc78000000dc66667c60f0000076cccc7c0c1e0000dc766260f00000007cc0701cf800'
    '1030fc30303418000000cccccccc76000000cccccc7830000000c6c6d6fe6c000000c66c386cc6000000cccccc7c0cf80000fc983064fc00'
    '1c3030e030301c001818180018181800e030301c3030e00076dc000000000000')
LETTERS = {FONT[i:i + CHARACTER]: chr(32 + i // CHARACTER) for i in range(0, len(FONT), CHARACTER)}
FOOTER = 226        # inspector.c: title in line 2, text from line 16 and column 48
INSPECTOR = (48, 68, [2, *range(16, 224, CHARACTER), FOOTER])
CONSOLE = (64, 64, range(8, 232, CHARACTER))    # console.h, for a crash of the RSP
ADDED = 'crash-check-'
RSP = re.compile(r'RSP CRASH \||-GP Registers--|-COP0 Registers--')


def read_ppm(path):
    """Pixels of a picture that has the size of a crash screen, otherwise None."""
    with open(path, 'rb') as f:
        header = f.readline(64).split()
        if len(header) != 4 or header[0] != b'P6' or int(header[1]) != WIDTH or int(header[2]) < HEIGHT:
            return None
        pixels = f.read(WIDTH * HEIGHT * 3)
    return pixels if len(pixels) == WIDTH * HEIGHT * 3 else None


def read_letter(pixels, x, y):
    rows = [pixels[at:at + CHARACTER * 3] for at in range((y * WIDTH + x) * 3, ((y + CHARACTER) * WIDTH + x) * 3, WIDTH * 3)]
    colors = {row[i:i + 3] for row in rows for i in range(0, CHARACTER * 3, 3)}
    if len(colors) == 1:
        return ' '
    if len(colors) == 2:
        for ink in colors:
            shape = bytes(sum((row[i * 3:i * 3 + 3] == ink) << (7 - i) for i in range(CHARACTER)) for row in rows)
            if shape in LETTERS:
                return LETTERS[shape]
    return '\x7f'


def read_line(pixels, x, y, count):
    return ''.join(read_letter(pixels, x + i * CHARACTER, y) for i in range(count)).rstrip()


def read_crash(pixels):
    """The lines of text of a crash screen, or None if the picture is something else."""
    left, count, lines = INSPECTOR
    if 'Inspector |' in read_line(pixels, left, FOOTER, count):
        return [read_line(pixels, left, y, count) for y in lines]
    left, count, lines = CONSOLE
    if len(set(pixels[i:i + 3] for i in range(0, WIDTH * CHARACTER * 3, 3))) > 1:     # The border is empty
        return None
    text = [read_line(pixels, left, y, count) for y in lines]
    return text if RSP.search('\n'.join(text)) else None


def find_crash(path):
    pixels = read_ppm(path)
    return pixels and read_crash(pixels)


def words_of(line):
    return line.split('#')[0].split()


def unroll(lines, times=1):
    """The lines without loops around a reset, which would write the same picture again and again."""
    out, at = [], 0
    while at < len(lines):
        words = words_of(lines[at])
        if words[:1] != ['repeat']:
            out.append(lines[at])
            at += 1
            continue
        end, depth = at + 1, 1
        while end < len(lines):
            depth += {'repeat': 1, 'end': -1}.get(' '.join(words_of(lines[end])[:1]), 0)
            if not depth:
                break
            end += 1
        inside = unroll(lines[at + 1:end])
        if any(words_of(line)[:1] in (['reset'], ['menu']) for line in inside):
            out += inside * max(1, int(words[1]) if len(words) > 1 else 1)
        else:
            out += lines[at:end + 1]
        at = end + 1
    return out


def add_shots(script):
    """The script with a shot at each point after which a crash screen would be gone."""
    lines = script.splitlines()
    if any(words_of(line)[:1] == ['shot'] and words_of(line)[1].startswith(ADDED) for line in lines):
        return script
    out, count = [], 0
    for line in [*unroll(lines), 'quit']:
        if words_of(line)[:1] in (['quit'], ['reset'], ['menu']):
            count += 1
            out.append(f'shot {ADDED}{count}')
        out.append(line)
    return '\n'.join(out) + '\n'


def pictures(out):
    """Name and path of each picture of a run, in the order of its script, without older ones in the same folder."""
    start = os.path.getmtime(os.path.join(out, 'script.txt')) - 2
    with open(os.path.join(out, 'script.txt'), encoding='utf-8', errors='replace') as f:
        steps = [words_of(line) for line in f]
    names = sorted(name for name in os.listdir(out) if name.endswith('.ppm') and os.path.getmtime(os.path.join(out, name)) >= start)
    seen = set()
    for step in steps:
        if len(step) < 2 or step[0] not in ('shot', 'record'):
            continue
        wanted = re.compile(re.escape(step[1]) + (r'-\d{4,}' if step[0] == 'record' else '') + r'\.ppm')
        for name in names:
            if wanted.fullmatch(name) and name not in seen:
                seen.add(name)
                yield name[:-4], os.path.join(out, name)


def describe(name, text):
    """One line: the shot, the error with its PC, and the function."""
    where = f'shot {name}' + (', just before the end or a reset' if name.startswith(ADDED) else '')
    lines = [line.strip() for line in text if line]
    if lines[0] not in ('CPU Exception', 'CPU Assertion', 'Uncaught C++ Exception'):
        page = re.search(r'Page \d+/\d+', lines[-1])
        if not page:
            return where, next((line for line in lines if line.startswith('RSP CRASH')), 'RSP crash')
        return where, f'{lines[0]}, {page[0]} of the crash screen. The PC is on page 1'
    trace = lines.index('Backtrace:') + 1 if 'Backtrace:' in lines else len(lines)
    return where, ' '.join(lines[1:2]) + (f' in {lines[trace]}' if trace < len(lines) - 1 else '')


def check_run(out):
    """None, or a line about the crash screen in this run: where it was first, and the error from the first shot that shows it."""
    crashes = []
    for name, path in pictures(out):
        text = find_crash(path)
        if text:
            crashes.append(describe(name, text))
            if 'The PC is on page 1' not in crashes[-1][1]:
                break
    if crashes:
        return f'CRASH SCREEN at {crashes[0][0]}: {crashes[-1][1]}'
    for name in os.listdir(out):
        if re.fullmatch(ADDED + r'\d+\.(ppm|png)', name):
            os.remove(os.path.join(out, name))
    return None


def main(words):
    if words[:1] == ['--script'] and len(words) == 2:
        with open(words[1], encoding='utf-8', errors='surrogateescape') as f:
            script = f.read()
        # A new file, because this one can be a link
        with open(words[1] + '.new', 'w', encoding='utf-8', errors='surrogateescape', newline='\n') as f:
            f.write(add_shots(script))
        os.replace(words[1] + '.new', words[1])
    elif words[:1] == ['--run'] and len(words) == 2:
        crash = check_run(words[1])
        if crash:
            print(crash)
            return 3
    elif not words or words[0].startswith('--'):
        sys.exit(__doc__)
    else:
        for path in words:
            text = find_crash(path)
            if text:
                print(f'{path}:', *filter(None, text), sep='\n    ')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
