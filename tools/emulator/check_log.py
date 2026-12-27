#!/usr/bin/env python3
"""check_log.py OUT_DIR [rdp|canvas]: fails if a run found drawing faults, or if its log doesn't show that it ran to its end.

Exit 4: faults, also of a check that nobody asked for. Exit 3: not checked. The log is empty or cut off, or with rdp or
canvas, the build has no such check.
"""
import os
import re
import sys

PROOF = {'rdp': b'RDP_CHECK is on', 'canvas': b'CANVAS frame'}
FAULT = re.compile(rb'RDPQ_VALIDATION|CANVAS wrong')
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


def check(out, wanted=None):
    """Returns the exit code and a line that says why."""
    logs = {name: read(os.path.join(out, name)) for name in ('stdout.txt', 'events.log')}
    # The same faults are in both, but one of them could be cut off
    faults = {name: [line for line in log.splitlines() if FAULT.search(line)] for name, log in logs.items()}
    found = max(faults.values(), key=len)
    if found:
        return 4, f"{len(found)} drawing faults, the first: {found[0].decode(errors='replace')[:200]}"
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
    if wanted and not any(PROOF[wanted] in log for log in logs.values()):
        return 3, f'NOT CHECKED: no "{PROOF[wanted].decode()}" in the log, so this build has no such check'
    return 0, f'{wanted} check: 0 faults' if wanted else ''


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3) or sys.argv[2:] and sys.argv[2] not in PROOF:
        sys.exit('check_log.py OUT_DIR [rdp|canvas]')
    code, text = check(*sys.argv[1:])
    if text:
        print(text)
    sys.exit(code)
