#!/usr/bin/env python3
"""check_hot_code.py ELF LIST: every function in src/hot_code.ld is in the program, and all of them fit into the instruction cache together.

Reads the symbols of the ELF from N64_NM. A function that isn't there anymore has another name now, or was copied into its callers.
The compiler can split a function or make copies, name.part.0 or name.constprop.0. These have to be there too, only name.cold may be elsewhere.
"""
import os
import re
import subprocess
import sys

CACHE_BYTES = 16 * 1024


def main():
    elf, path = sys.argv[1:]
    with open(path) as f:
        lines = [line for line in f if line.lstrip().startswith('*')]
    names = re.findall(r'\.text\.(\w+)(?=[ )])', ''.join(lines)) + re.findall(r'/\* (\w+) \*/', ''.join(lines))
    places = {}
    for line in subprocess.check_output([os.environ['N64_NM'], '-S', elf], text=True).splitlines():
        fields = line.split()
        if len(fields) == 4 and fields[2] in 'tTwW' and '.cold' not in fields[3]:
            start = int(fields[0], 16) & 0xFFFFFFFF
            places.setdefault(fields[3].split('.')[0], []).append((start, start + int(fields[1], 16)))
    gone = [name for name in names if name not in places]
    first = min((places[name][0][0] for name in names[:1] if name in places), default=0)
    ends = {name: [end for _, end in places[name]] for name in names if name in places}
    far = [name for name in ends if not all(first < end <= first + CACHE_BYTES for end in ends[name])]
    for name in gone:
        print(f'{path}: {name} is not in the program')
    for name in far:
        print(f'{path}: {name} or a part of it is not within {CACHE_BYTES // 1024} KB of {names[0]}')
    if gone or far:
        sys.exit(1)
    print(f'    [HOT]  {len(names)} functions in {max(map(max, ends.values())) - first} bytes')


if __name__ == '__main__':
    main()
