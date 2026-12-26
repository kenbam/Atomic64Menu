#!/usr/bin/env python3
"""correct_names.py LISTS OUT CHANGES

Corrects the names in all cheat files below LISTS with spelling.txt, and changes nothing else. Files with corrections go to OUT, in
the same folders. CHANGES gets a line for each name, with the old and the new one. A name that would become the same as another one
in its file gets a number, "Infinite Lives (2)". Check the result with
tests/host/cheat_programs/compare.py --names LISTS OUT.
"""
import collections
import os
import sys

from cheat_codes import BROKEN_CODE, CODE, is_broken_code
from cheat_names import correct_name


def name_place(line):
    """Where the name in a line starts and ends, or None."""
    start = len(line) - len(line.lstrip())
    if line[start:start + 1] == ':':
        start += 1
        start += len(line[start:]) - len(line[start:].lstrip())
    code = line[start:].rstrip()
    match = CODE.fullmatch(code)
    before = match.start(3) if match else BROKEN_CODE.match(code).end() if is_broken_code(code) else len(code)
    return (start + before, start + len(code)) if before < len(code) else None


def correct_names(names, game):
    """{old: new} for the names of a file. Names that were different stay different, or the menu would show two cheats as one."""
    new = {name: name for name in names if correct_name(name, game) == name}
    before = {name.casefold(): name.casefold() for name in new}
    for old in names:
        if old in new:
            continue
        corrected = numbered = correct_name(old, game)
        number = 2
        while numbered in new.values() or before.get(numbered.casefold(), old.casefold()) != old.casefold():
            numbered = f'{corrected} ({number})'
            number += 1
        new[old] = numbered
        before[numbered.casefold()] = old.casefold()
    return new


def correct_list(text, game):
    """The new text, and {old: new} for all names."""
    lines = text.split('\n')
    places = [name_place(line) for line in lines]
    new = correct_names(list(dict.fromkeys(line[place[0]:place[1]] for line, place in zip(lines, places) if place)), game)
    for i, place in enumerate(places):
        if place:
            start, end = place
            lines[i] = lines[i][:start] + new[lines[i][start:end]] + lines[i][end:]
    return '\n'.join(lines), new


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    lists, out, changes = sys.argv[1:]
    names = files = 0
    with open(changes, 'w', encoding='utf-8', newline='\n') as table:
        table.write('file\told\tnew\n')
        for folder, _, found in sorted(os.walk(lists)):
            for file in sorted(name for name in found if name.lower().endswith('.datel.txt')):
                path = os.path.join(folder, file)
                with open(path, encoding='utf-8', errors='surrogateescape', newline='') as f:
                    old = f.read()
                text, new = correct_list(old, file)
                for name in sorted(new):
                    if new[name] != name:
                        table.write(f'{file}\t{name}\t{new[name]}\n')
                        names += 1
                if text != old:
                    files += 1
                    target = os.path.join(out, os.path.relpath(path, lists))
                    os.makedirs(os.path.dirname(target), exist_ok=True)
                    with open(target, 'w', encoding='utf-8', errors='surrogateescape', newline='') as f:
                        f.write(text)
    print(f'{names} names in {files} files')


if __name__ == '__main__':
    main()
