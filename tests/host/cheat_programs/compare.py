#!/usr/bin/env python3
"""compare.py OLD NEW FILES...

OLD and NEW are two source trees of the menu. Reads the cheat files, or all below a folder, with the code of both, and prints every
cheat that one of them doesn't show or whose program for the cheat engine differs. Run it after each change to cheat_list.c or
cheats.c. Needs gcc, on Linux.

compare.py --names LISTS CORRECTED

CORRECTED has files of the folder LISTS with other names for the cheats. Checks that every cheat of them is in the same place and
has the same codes and program as before.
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
        header = f.read()
    options = ['-DLIST_FOR_GAME'] if 'game_code' in header else []
    options += ['-DLIST_CAN_FAIL'] if 'bool *has_failed);\n\n/**\n * @brief Read only' in header else []
    options += ['-DLIST_HAS_NOTE'] if '*note;' in header else []
    subprocess.run([
        'gcc', '-std=gnu17', '-O1', '-g', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', *options, '-iquote', state, '-iquote', source, '-I', state, '-I', os.path.join(TREE, 'src', 'libs'),
        '-o', program, os.path.join(HERE, 'dump.c'), os.path.join(state, 'host.c'),
        *(os.path.join(source, name) for name in ('menu/cheat_list.c', 'utils/safe_file.c', 'utils/ini_file.c', 'utils/config_names.c')),
        os.path.join(TREE, 'src', 'libs', 'mini.c', 'src', 'mini.c')], check=True)


def notes(tree, files):
    with tempfile.TemporaryDirectory() as folder:
        program = os.path.join(folder, 'dump')
        build(tree, program)
        return subprocess.run([program, '--notes', *files], check=True, stdout=subprocess.PIPE).stdout.split(b'\n')[:-1]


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
            changed = [(a, b) for a, b in zip(before[1], after[1]) if a != b]
            games = 'all games' if len(changed) == len(before[1]) else ' '.join(a.split()[0] for a, _ in changed)
            change = ' -> '.join(program.split(' ', 1)[1] for program in changed[0]) + f' ({games})'
        else:
            change = 'only in OLD' if before else 'only in NEW'
        yield f'{key[0]}: {key[1]}: {change}: {(before or after)[0]}'


def compare_names(lists, corrected):
    paths = sorted(os.path.relpath(os.path.join(folder, name), corrected) for folder, _, names in os.walk(corrected)
                   for name in names if name.lower().endswith('.datel.txt'))
    by_file = []
    for top in (lists, corrected):
        found = collections.defaultdict(list)
        for (file, _, _), cheat in cheats(TREE, [os.path.join(top, path) for path in paths]).items():
            found[os.path.relpath(file, top)].append(cheat)
        by_file.append(found)
    old, new = by_file
    different = [path for path in paths if old[path] != new[path]]
    print(*different, sep='\n', end='\n' if different else '')
    print(f'{len(paths)} files, {sum(map(len, new.values()))} cheats, {len(different)} files differ')
    return different


def main():
    if len(sys.argv) == 4 and sys.argv[1] == '--names':
        sys.exit(bool(compare_names(*sys.argv[2:])))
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
