#!/usr/bin/env python3
"""Shows where the CPU time went in a run made with RIG_PROFILE=1.

cpu_profile.py segments OUT_DIR ELF [NAME]    time per function in each segment, or in one
cpu_profile.py slow OUT_DIR ELF [COUNT]       time per function in the slowest frame of each segment
"""
import bisect
import collections
import os
import re
import struct
import subprocess
import sys


class Symbols:
    def __init__(self, elf):
        nm = os.path.join(os.environ['N64_INST'], 'bin', 'mips64-elf-nm')
        self.addresses, self.names = [], []
        for line in subprocess.check_output([nm, '-n', elf], text=True).splitlines():
            fields = line.split()
            if len(fields) == 3 and fields[1] in 'tTwW':
                self.addresses.append(int(fields[0], 16) & 0xFFFFFFFF)
                self.names.append(fields[2])

    def name(self, address):
        i = bisect.bisect_right(self.addresses, address) - 1
        if i < 0 or address - self.addresses[i] >= 0x10000:
            return hex(address)
        return self.names[i]


def read_samples(out):
    """Returns (milliseconds, program counter, return address) tuples in order of time."""
    with open(os.path.join(out, 'profile.bin'), 'rb') as f:
        data = f.read()
    return list(struct.iter_unpack('<III', data[:len(data) // 12 * 12]))


def read_lines(out, name):
    with open(os.path.join(out, name), errors='replace') as f:
        return f.read().splitlines()


def report(samples, symbols, count, unit, scale):
    functions = collections.Counter()
    callers = collections.defaultdict(collections.Counter)
    for _, pc, ra in samples:
        name = symbols.name(pc)
        functions[name] += 1
        callers[name][symbols.name(ra)] += 1
    for name, hits in functions.most_common(count):
        top = ', '.join(f'{caller} {100 * n // hits}%' for caller, n in callers[name].most_common(3))
        print(f'  {scale * hits / len(samples):6.1f}{unit}  {name:44s} <- {top}')


def show_segments(out, symbols, only=None):
    samples = read_samples(out)
    times = [s[0] for s in samples]
    start = 0
    for line in read_lines(out, 'stdout.txt'):
        match = re.match(r'SEG (.+?)\s+t=\s*([\d.]+)s', line)
        if not match:
            continue
        end = start + float(match[2]) * 1000
        if only in (None, match[1]):
            print(f'== {match[1]} {match[2]} s')
            part = samples[bisect.bisect_left(times, start):bisect.bisect_left(times, end)]
            report(part, symbols, 22 if only else 7, '%', 100)
        start = end


def show_slow_frames(out, symbols, count=5):
    samples = read_samples(out)
    times = [s[0] for s in samples]
    log = read_lines(out, 'events.log')
    frames = [re.match(r'SLOW at=(\d+) dur=(\d+) seg=(.+)', line) for line in log]
    frames = sorted(((int(m[2]), int(m[1]), m[3]) for m in frames if m), reverse=True)
    print(len(frames), 'slow frames')
    slowest = {}
    for duration, start, segment in frames:
        slowest.setdefault(segment, (duration, start))
    for segment, (duration, start) in list(slowest.items())[:int(count)]:
        print(f'== {segment} at {start} ms, {duration} ms')
        part = samples[bisect.bisect_left(times, start):bisect.bisect_left(times, start + duration)]
        report(part, symbols, 14, ' ms', duration)
        for line in log:
            match = re.match(r'LOG ([\d.]+) ', line)
            if match and start - 5 <= float(match[1]) <= start + duration:
                print('     ', line[:150])


if __name__ == '__main__':
    commands = {'segments': show_segments, 'slow': show_slow_frames}
    if len(sys.argv) not in (4, 5) or sys.argv[1] not in commands:
        sys.exit(__doc__)
    commands[sys.argv[1]](sys.argv[2], Symbols(sys.argv[3]), *sys.argv[4:])
