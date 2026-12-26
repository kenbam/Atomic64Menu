#!/usr/bin/env python3
"""compare.py OLD NEW FILES...

OLD and NEW are two source trees of the menu. Reads the cheat files, or all below a folder, with the code of both, and prints every
cheat that one of them doesn't show or whose program for the cheat engine differs. Run it after each change to cheat_list.c or
cheats.c. Needs gcc, on Linux.
"""
import collections
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TREE = os.path.abspath(os.path.join(HERE, '..', '..', '..'))


def build(tree, program):
    """The tests and libraries always come from this tree."""
    source, state = os.path.join(tree, 'src'), os.path.join(HERE, '..', 'state')
    with open(os.path.join(source, 'menu', 'cheat_list.h'), encoding='utf-8') as f:
        for_game = ['-DLIST_FOR_GAME'] if 'game_code' in f.read() else []
    subprocess.run([
        'gcc', '-std=gnu17', '-O1', '-g', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', *for_game, '-iquote', state, '-iquote', source, '-I', state, '-I', os.path.join(TREE, 'src', 'libs'),
        '-o', program, os.path.join(HERE, 'dump.c'), os.path.join(state, 'host.c'),
        *(os.path.join(source, name) for name in ('menu/cheat_list.c', 'utils/safe_file.c', 'utils/ini_file.c', 'utils/config_names.c')),
        os.path.join(TREE, 'src', 'libs', 'mini.c', 'src', 'mini.c')], check=True)


def cheats(tree, files):
    """{(file, name, how many times it was there before): (codes, programs)}"""
    found, seen = {}, collections.Counter()
    with tempfile.TemporaryDirectory() as folder:
        program = os.path.join(folder, 'dump')
        build(tree, program)
        for start in range(0, len(files), 200):
            out = subprocess.run([program, *files[start:start + 200]], check=True, stdout=subprocess.PIPE).stdout
            for line in out.decode('utf-8', 'replace').split('\n')[:-1]:
                file, name, codes, *programs = line.split('\t')
                found[file, name, seen[file, name]] = (codes, programs)
                seen[file, name] += 1
    return found


def differences(old, new):
    for key in [*old, *(key for key in new if key not in old)]:
        before, after = old.get(key), new.get(key)
        if before and after and before[1] == after[1]:
            continue
        if before and after:
            change = next(f'{a} -> {b}' for a, b in zip(before[1], after[1]) if a != b)
        else:
            change = 'only in OLD' if before else 'only in NEW'
        yield f'{key[0]}: {key[1]}: {change}: {(before or after)[0]}'


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    files = []
    for path in sys.argv[3:]:
        files += [path] if os.path.isfile(path) else sorted(
            os.path.join(folder, name) for folder, _, names in os.walk(path) for name in names if name.lower().endswith('.datel.txt'))
    old, new = cheats(sys.argv[1], files), cheats(sys.argv[2], files)
    found = list(differences(old, new))
    print(*found, sep='\n', end='\n' if found else '')
    print(f'{len(files)} files, {len(old)} cheats in OLD, {len(new)} in NEW, {len(found)} differ')
    sys.exit(bool(found))


if __name__ == '__main__':
    main()
