#!/usr/bin/env python3
"""Pictures name their emulator, and pictures from two emulators are not compared."""
import os
import shutil
import subprocess
import sys
import tempfile

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'emulator')


def tool(name, *words):
    result = subprocess.run([sys.executable, f'{TOOLS}/{name}', *words], capture_output=True, text=True)
    return result.returncode, result.stdout + result.stderr


def shot(folder, emulator, name='s1', dot=(9, 9, 9)):
    """A run with one picture, as run.sh leaves it."""
    os.makedirs(folder, exist_ok=True)
    if emulator:
        with open(f'{folder}/emulator.txt', 'w', encoding='utf-8') as f:
            f.write(emulator + '\n')
    with open(f'{folder}/{name}.ppm', 'wb') as f:
        f.write(b'P6 4 3 255\n' + bytes(5 * 3) + bytes(dot) + bytes(6 * 3))
    assert tool('ppm_to_png.py', f'{folder}/{name}.ppm') == (0, '')


with tempfile.TemporaryDirectory() as root:
    a, same, other, line, rebuilt, old = (f'{root}/{n}' for n in ('a', 'same', 'other', 'line', 'rebuilt', 'old'))
    shot(a, 'gopher64-t aaaa')
    shot(same, 'gopher64-t aaaa')
    shot(other, 'gopher64-t aaaa', dot=(9, 9, 8))
    shot(line, 'gopher64-line bbbb')
    shot(rebuilt, 'gopher64-t cccc')
    shot(old, None)
    assert tool('compare_pictures.py', a, same) == (0, '1 compared\n')
    code, text = tool('compare_pictures.py', a, other)
    assert code == 1 and 's1.png: 1 pixels, x 1 to 1, y 1 to 1' in text, text

    for b in (line, rebuilt):
        for words in ((a, b), ('--check', a, b), (f'{a}/s1.png', f'{b}/s1.png'), ('--emulator', 'gopher64-t', a, b)):
            code, text = tool('compare_pictures.py', *words)
            assert code == 2 and 'NOT COMPARED: two emulators' in text, (words, text)

    # Pictures from before the emulator was written down: only with its name
    code, text = tool('compare_pictures.py', a, old)
    assert code == 2 and "doesn't say which emulator" in text, text
    assert tool('compare_pictures.py', '--emulator', 'gopher64-t', a, old)[0] == 0
    assert tool('compare_pictures.py', '--emulator', 'gopher64-t', old, line)[0] == 2

    # A picture that was copied out of its folder still knows it
    shutil.copy(f'{line}/s1.png', f'{root}/copy.png')
    assert tool('compare_pictures.py', '--check', f'{a}/s1.png', f'{root}/copy.png')[0] == 2
    assert tool('compare_pictures.py', '--check', f'{line}/s1.png', f'{root}/copy.png')[0] == 0

    # A second run in the same folder with another emulator leaves the older picture as it was
    before = os.stat(f'{a}/s1.ppm').st_mtime - 60
    os.utime(f'{a}/s1.ppm', (before, before))
    shot(a, 'gopher64-line bbbb', 's2')
    assert tool('ppm_to_png.py', f'{a}/s1.ppm') == (0, '')
    assert tool('compare_pictures.py', f'{a}/s1.png', f'{same}/s1.png')[0] == 0
    assert tool('compare_pictures.py', '--check', f'{a}/s2.png', f'{line}/s1.png')[0] == 0

    code, text = tool('compare_pictures.py', a, line)
    assert code == 2, 'the folder has a picture of each'
    os.remove(f'{same}/s1.png')
    assert tool('compare_pictures.py', other, same)[0] == 2, 'no picture in common'

print('ok compare pictures')
