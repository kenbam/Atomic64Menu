#!/usr/bin/env python3
"""check_log.py OUT_DIR [rdp|canvas]: fails if the menu crashed, if a run found drawing faults, or if its log doesn't show that it ran to its end.

Exit 5: a crash in the log. crash_screen.py finds those that are only on the screen. Exit 4: faults, also of a check that nobody asked for.
Exit 3: not checked. The log is empty or cut off, or a check that is in menu.n64 never ran, or with rdp or canvas, the build has no such check.
"""
import os
import re
import struct
import sys

PROOF = {'rdp': b'RDP_CHECK is on', 'canvas': b'CANVAS frame'}
# From rdpcheck.rs in the emulator, one line for each kind of fault
COMMANDS = b'RDPCHECK on: '
FAULT = re.compile(rb'RDPQ_VALIDATION|CANVAS wrong|RDPCHECK (?!on: )')
# The menu logs this every few seconds. Frames without blocks are slower but right.
DIRECT = re.compile(rb'CANVAS with 8 MB: (\d+) frames, (\d+) direct')
DIRECT_SHARE_MAX = 0.1  # The most in a walk of 9 minutes was 4 %, still with 59 to 60 fps. It changes a lot from run to run.
DIRECT_MIN = 20         # In a short run, a few are a large share
# A debug build writes its crash screens to the log too. Every one of the CPU has a backtrace.
CRASH = re.compile(rb'ASSERTION FAILED|RSP CRASH \||RDP CRASHED|Backtrace:')
SEGMENT = re.compile(rb'SEG .* busy=-?\d+ms')


def segments_of(script):
    """The emulator writes a line at every mark and one at the end."""
    counts, times = [0], []
    for line in script.splitlines():
        words = line.split('#')[0].split()
        if words[:1] == ['quit']:
            # What a loop did before counts once
            return sum(counts) + 1
        if words[:1] == ['mark']:
            counts[-1] += 1
        elif words[:1] == ['repeat']:
            counts.append(0)
            times.append(int(words[1]))
        elif words[:1] == ['end']:
            inside = counts.pop()
            counts[-1] += inside * max(1, times.pop())
    return counts[0] + 1


def read(path):
    try:
        with open(path, 'rb') as f:
            return f.read()
    except FileNotFoundError:
        return b''


def unpack(data):
    """Reads LZ4. Damaged data ends early."""
    out, at = bytearray(), 0

    def length(at, value):
        if value == 15:
            while data[at] == 255:
                at, value = at + 1, value + 255
            at, value = at + 1, value + data[at]
        return at, value

    try:
        while at < len(data):
            token = data[at]
            at, count = length(at + 1, token >> 4)
            out += data[at:at + count]
            at += count
            back = data[at] | data[at + 1] << 8
            at, count = length(at + 2, token & 15)
            count += 4
            if not 0 < back <= len(out):
                break
            piece = out[-back:][:count]
            out += (piece * (count // back + 1))[:count]
    except IndexError:
        pass
    return bytes(out)


def checks_in(rom):
    """The checks that a menu was built with. n64elfcompress packs the program, so their texts can't be found in the ROM itself."""
    start = rom.find(b'\x7fELF\x01\x02')
    if start < 0 or len(rom) < start + 52:
        return []
    table, entry, count = struct.unpack_from('>I10xHH', rom, start + 28)
    texts = []
    for i in range(count):
        at = start + table + i * entry
        if at + 32 > len(rom):
            break
        kind, offset, _, _, size, _, flags, _ = struct.unpack_from('>8I', rom, at)
        if kind == 1:
            data = rom[start + offset:start + offset + size]
            texts.append(unpack(data) if flags & 0x1000 else data)
    return [name for name, proof in PROOF.items() if any(proof in text for text in texts)]


def check(out, wanted=None):
    """Returns the exit code and a line that says why."""
    logs = {name: read(os.path.join(out, name)) for name in ('stdout.txt', 'events.log')}
    crashes = [line.strip() for log in logs.values() for line in log.splitlines() if CRASH.search(line)]
    if crashes:
        return 5, f"The menu crashed: {crashes[0].decode(errors='replace')[:200]}"
    # The same faults are in both, but one of them could be cut off
    faults = {name: [line for line in log.splitlines() if FAULT.search(line)] for name, log in logs.items()}
    found = max(faults.values(), key=len)
    if found:
        return 4, f"{len(found)} drawing faults, the first: {found[0].decode(errors='replace')[:200]}"
    counts = [tuple(map(int, last)) for log in logs.values() for last in DIRECT.findall(log)[-1:]]
    frames, direct = max(counts, default=(0, 0))
    if direct >= DIRECT_MIN and direct > frames * DIRECT_SHARE_MAX:
        return 4, f'{direct} of {frames} frames were drawn without blocks, because the memory was short'
    for name, log in logs.items():
        if not log.strip():
            return 3, f'NOT CHECKED: {name} is empty or missing'
    lines = logs['events.log'].split(b'\n')
    done = sum(1 for line in lines if SEGMENT.match(line))
    expected = segments_of(read(os.path.join(out, 'script.txt')).decode(errors='replace'))
    if lines[-1] or not SEGMENT.fullmatch(lines[-2].rstrip()) or done < expected:
        return 3, f'NOT CHECKED: events.log is cut off, it has {done} of {expected} segments'
    if lines[-2].rstrip() not in logs['stdout.txt']:
        return 3, 'NOT CHECKED: stdout.txt is cut off'
    built_in = checks_in(read(os.path.join(out, 'menu.n64')))
    if os.environ.get('RIG_RDP', '0') != '0' and COMMANDS not in logs['events.log']:
        return 3, 'NOT CHECKED: RIG_RDP is set, but this emulator has no such check'
    names = list(dict.fromkeys(([wanted] if wanted else []) + built_in))
    for name in names:
        if not any(PROOF[name] in log for log in logs.values()):
            why = 'but this build has the check' if name in built_in else 'so this build has no such check'
            return 3, f'NOT CHECKED: no "{PROOF[name].decode()}" in the log, {why}'
    return 0, ', '.join(f'{name} check: 0 faults' for name in names)


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3) or sys.argv[2:] and sys.argv[2] not in PROOF:
        sys.exit('check_log.py OUT_DIR [rdp|canvas]')
    code, text = check(*sys.argv[1:])
    if text:
        print(text)
    sys.exit(code)
