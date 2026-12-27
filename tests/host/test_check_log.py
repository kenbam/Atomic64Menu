#!/usr/bin/env python3
"""A run with drawing faults, or with a log that is empty or cut off, never passes."""
import os
import subprocess
import sys
import tempfile

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'emulator', 'check_log.py')
SCRIPT = 'wait 10\nmark one # mark\nrepeat 2\nmark two\nend\nshot a\n'
SEGMENT = 'SEG {} t= 1.00s fps= 60.0 frame p50= 16.7 p95= 16.7 max= 16.7ms | audio gaps=0 0.0ms peak=0 | sd rd=1(1KB) wr=0(0KB) busy=5ms\n'
SEGMENTS = [SEGMENT.format(name) for name in ('boot', 'one', 'two', 'two')]
FAULT = '[RDPQ_VALIDATION] ERROR: fill rectangle in 0x1234\n'


def run(stdout, events=None, check=(), script=SCRIPT):
    with tempfile.TemporaryDirectory() as out:
        for name, text in (('stdout.txt', stdout), ('events.log', stdout if events is None else events), ('script.txt', script)):
            if text != 'missing':
                with open(f'{out}/{name}', 'w') as f:
                    f.write(text)
        result = subprocess.run([sys.executable, TOOL, out, *check], capture_output=True, text=True, check=False)
        return result.returncode, result.stdout


rdp = ['rdp']
clean = 'LOG 5.0 RDP_CHECK is on\n' + ''.join(SEGMENTS)
assert run(clean, check=rdp) == (0, 'rdp check: 0 faults\n')
assert run(clean) == (0, '')
assert run('[WARN]: late\n' + clean + '[WARN]: later\n', clean, rdp)[0] == 0

# Faults, also in only one log, of the other check, without RIG_CHECK, or before the log is cut off
for faults in ((clean + FAULT, clean), (clean, FAULT + clean), (FAULT, ''), ('CANVAS wrong at 1,2: 0001, not 0002, 3 commands\n' + clean, clean)):
    for check in (rdp, []):
        assert run(*faults, check)[0] == 4, faults
code, text = run(FAULT * 3 + clean)
assert text.startswith('3 drawing faults, the first: [RDPQ_VALIDATION] ERROR: fill')

for check in (rdp, []):
    assert run('', check=check)[0] == 3
    assert run(clean, '', check)[0] == 3
    assert run(clean, 'missing', check)[0] == 3
    assert run('missing', clean, check)[0] == 3
    assert run('', clean, check)[0] == 3
    for length in (*range(40, len(clean), 40), *range(len(clean) - 9, len(clean))):
        assert run(clean, clean[:length], check)[0] == 3, length
    # Between two segments
    assert run(clean, clean.replace(SEGMENTS[0], ''), check)[0] == 3
    assert run(clean[:clean.rindex('SEG two')].replace('SEG two', 'SEG tw'), clean, check)[0] == 3

assert run(''.join(SEGMENTS), check=rdp)[0] == 3        # A build without the check
assert run(clean, check=['canvas'])[0] == 3
assert run(clean, script=SCRIPT + 'quit\nmark never\n')[0] == 0
assert run(clean, script=SCRIPT + 'mark three\n')[0] == 3
