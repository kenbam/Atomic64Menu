#!/usr/bin/env python3
"""make_panel_letters.py: draws the letters of the panel in a game into src/suspend/resident/letters.h, from assets/fonts/Firple-Bold.ttf.

Only for another size or font. Needs ImageMagick. The letters are twice as large as in a picture with 320x240 pixels. Each pixel is already the
average of two by two, so a small picture takes every second one. Four bits for each, the left one first.
"""
import os
import subprocess

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
FONT = os.path.join(ROOT, 'assets/fonts/Firple-Bold.ttf').replace(os.sep, '/')
# Name, size of the font, distance of the letters
FONTS = ('LARGE', 34, 20), ('SMALL', 23, 14), ('TINY', 20, 12)
LETTERS = [chr(code) for code in range(ord(' '), ord('z') + 1)]


def draw(letter, size, step):
    if letter == ' ':
        return [bytes(step + 1)] * (size * 2 + 1)
    text = {'\\': '\\\\', '%': '%%'}.get(letter, letter)
    page = subprocess.run(['magick', '-size', f'{step}x{size * 2}', 'xc:black', '-density', '72', '-fill', 'white', '-font', FONT, '-pointsize', str(size),
                           '-gravity', 'North', '-annotate', '+0+0', text, '-colorspace', 'gray', '-depth', '8', 'gray:-'], stdout=subprocess.PIPE, check=True).stdout
    return [page[i:i + step] + b'\0' for i in range(0, len(page), step)] + [bytes(step + 1)]


def filled(lines):
    return [i for i, line in enumerate(lines) if max(line) > 100]


digits, sizes = '', []
for name, size, step in FONTS:
    pages = [draw(letter, size, step) for letter in LETTERS]
    base = max(filled(pages[LETTERS.index('E')])) + 1
    top = min(filled(page)[0] for letter, page in zip(LETTERS, pages) if letter.isalnum())
    top -= (base - top) % 2                 # They stand on a whole pixel in a small picture too
    lines = max(max(filled(page)) for letter, page in zip(LETTERS, pages) if letter.isalnum()) + 1 - top
    sizes.append(f'#define {name}_LETTERS'.ljust(32) + f'{{ {len(digits) // 8}, {step}, {lines} }}')
    print(name, 'stand on line', base - top)
    for page in pages:
        for y in range(top, top + lines):
            digits += ''.join(f'{(sum(page[y][x:x + 2]) + sum(page[y + 1][x:x + 2])) * 15 // 1020:X}' for x in range(step))
    digits += '0' * (-len(digits) % 8)

words = [f'0x{digits[i:i + 8]}' for i in range(0, len(digits), 8)]
rows = [f'LETTER_WORDS({", ".join(words[i:i + 12])})' for i in range(0, len(words), 12)]
with open(os.path.join(ROOT, 'src/suspend/resident/letters.h'), 'w', newline='\r\n') as f:
    f.write('\n'.join(['/* Made by tools/make_panel_letters.py from Firple Bold, see docs/licenses.txt. The letters from the space to z. */',
                       '/* For letters_t in screen.c */', *sizes, '', '#ifdef LETTER_WORDS', *rows, '#endif', '']))
print(len(digits) // 2, 'bytes')
