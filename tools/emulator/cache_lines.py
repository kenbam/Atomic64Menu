#!/usr/bin/env python3
"""cache_lines.py OUT_DIR ELF PREFIX: which functions push each other out of the instruction cache, from a run with RIG_PROFILE=1 RIG_CACHE_LINES=MS

RIG_CACHE_LINES=42000 writes every cache line that the program runs through from 42 s on, for 100 ms. Set it to a time when the
script shows what should be faster. Only what runs between the first and the last function of a frame whose name begins with
PREFIX is counted, scene3d for the 3D box, because the rest is mostly waiting for the next frame. For each function, per frame:
misses, how often one of its lines began, and its lines.

src/hot_code.ld puts functions next to each other. The ones for it have many visits, few lines, and more than a few misses.
"""
import array
import bisect
import collections
import os
import subprocess
import sys

LINES = 16 * 1024 // 32
NEXT_FRAME = 20000      # So many lines without a function of PREFIX


def main():
    out, elf, prefix = sys.argv[1:]
    functions = []
    nm = os.path.join(os.environ['N64_INST'], 'bin', 'mips64-elf-nm')
    for line in subprocess.check_output([nm, '-n', elf], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1] in 'tTwW' and int(fields[0], 16) >= 0x80000000:
            functions.append((int(fields[0], 16) & 0x1FFFFFFF, fields[2]))
    trace = array.array('I')
    with open(os.path.join(out, 'cache_lines.bin'), 'rb') as f:
        trace.frombytes(f.read())

    # The function at the end of the line, which can also have the end of the one before
    names = {line: functions[bisect.bisect_right(functions, (line * 32 + 28, '~')) - 1][1] for line in set(trace)}
    frames = []
    for i, line in enumerate(trace):
        if names[line].startswith(prefix):
            if not frames or i - frames[-1][1] > NEXT_FRAME:
                frames.append([i, i])
            frames[-1][1] = i
    frames = frames[1:-1]       # The first and the last one can be cut off
    if not frames:
        sys.exit(f'No whole frame with {prefix}')

    visits, misses = collections.Counter(), collections.Counter()
    for first, last in frames:
        cache = [None] * LINES
        for line in trace[first:last + 1]:
            visits[line] += 1
            if cache[line % LINES] != line:
                cache[line % LINES] = line
                misses[line] += 1

    rows = collections.defaultdict(lambda: [0, 0, 0])
    for line, times in visits.items():
        row = rows[names[line]]
        row[0] += misses[line]
        row[1] += times
        row[2] += 1
    print(f'{sum(misses.values()) // len(frames)} misses per frame in {len(frames)} frames, {len(visits) * 32 // 1024} KB of code')
    for name, (missed, times, lines) in sorted(rows.items(), key=lambda row: -row[1][0])[:40]:
        print(f'{missed // len(frames):7} {times // len(frames):8} {lines:4}  {name}')


if __name__ == '__main__':
    main()
