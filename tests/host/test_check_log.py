#!/usr/bin/env python3
"""A run with a crash or drawing faults, or with a log that is empty or cut off, never passes."""
import os
import struct
import subprocess
import sys
import tempfile

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'emulator', 'check_log.py')
SCRIPT = 'wait 10\nmark one # mark\nrepeat 2\nmark two\nend\nshot a\n'
SEGMENT = 'SEG {} t= 1.00s fps= 60.0 frame p50= 16.7 p95= 16.7 max= 16.7ms | audio gaps=0 0.0ms peak=0 | sd rd=1(1KB) wr=0(0KB) busy=5ms\n'
SEGMENTS = [SEGMENT.format(name) for name in ('boot', 'one', 'two', 'two')]
FAULT = '[RDPQ_VALIDATION] ERROR: fill rectangle in 0x1234\n'


def run(stdout, events=None, check=(), script=SCRIPT, rom=None):
    with tempfile.TemporaryDirectory() as out:
        if rom is not None:
            with open(f'{out}/menu.n64', 'wb') as f:
                f.write(rom)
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

# Crash screens, also in only one log, and after faults
for crash in ('ASSERTION FAILED: ycur < 2048\n', 'RSP CRASH | rspq | rspq_wait (rspq.c:1)\nCrash symptom: wait loop timed out (200 ms)\n',
              'Backtrace:\n    main+0x4c (src/main.c:10)\n'):
    for logs in ((crash + clean, clean), (clean, crash + clean), (FAULT + crash + clean, clean), (crash, '')):
        for check in (rdp, []):
            code, text = run(*logs, check)
            assert code == 5 and text.startswith('The menu crashed: ' + crash[:10]), logs

direct = 'CANVAS with {} MB: {} frames, {} direct\n'
for frames, count, code in ((100, 19, 0), (100, 20, 4), (30000, 3000, 0), (30000, 3001, 4)):
    # Only the last line counts
    log = direct.format(8, 50, 40) + direct.format(8, frames, count) + clean
    assert run(log)[0] == code, (frames, count)
    assert run(clean, log)[0] == code, (frames, count)
    assert run(log.replace('8 MB', '4 MB'))[0] == 0

# The check of the commands in the emulator
commands = 'LOG 9.0 RDPCHECK on: 500 frames, 9 lists, 99 commands, heap true\n'
assert run('LOG 8.0 RDPCHECK HANG: empty scissor #1 at=8 x\n' + commands + clean)[0] == 4
os.environ['RIG_RDP'] = '1'
assert run(commands + clean)[0] == 0
assert run(clean)[0] == 3
del os.environ['RIG_RDP']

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


def more(count):
    return b'' if count < 15 else b'\xff' * ((count - 15) // 255) + bytes([(count - 15) % 255])


def sequence(literals, size):
    return bytes([min(len(literals), 15) << 4 | min(size, 15)]) + more(len(literals)) + literals


def pack(text):
    """LZ4 that copies each piece of 4 bytes or more that was there before, so a text is in pieces as in a real ROM."""
    out, literals, at = b'', b'', 0
    while at < len(text):
        size, back = 0, 0
        for start in range(at):
            count = 0
            while at + count < len(text) and text[start + count] == text[at + count]:
                count += 1
            if count > size:
                size, back = count, at - start
        if size < 4:
            literals += text[at:at + 1]
            at += 1
            continue
        out += sequence(literals, size - 4) + struct.pack('<H', back) + more(size - 4)
        literals = b''
        at += size
    return out + sequence(literals, 0)


def make_rom(program, flags):
    """Header, loader and program, as n64elfcompress writes them."""
    table = struct.pack('>8I', 0x64E36341, 0, 0, 0, 0, 0, 5, 8) + struct.pack('>8I', 1, 116, 0, 0, len(program), 9999, flags, 4096)
    elf = b'\x7fELF\x01\x02\x01\x00' + bytes(8) + struct.pack('>HHIIIIIHHHHHH', 2, 8, 1, 0, 52, 0, 0, 52, 32, 2, 40, 0, 0)
    return bytes(0x1E00) + elf + table + program


WORDS = b'A menu, RDP_, CHECK, is on, CANVAS and frame' + b'x' * 700
ROMS = {name: [make_rom(pack(WORDS + text), 0x1005), make_rom(WORDS + text, 5)]
        for name, text in (('none', b''), ('rdp', b'RDP_CHECK is on\n'), ('canvas', b'CANVAS frame %d: %d wrong\n'))}
assert b'RDP_CHECK is on' not in ROMS['rdp'][0] and b'CANVAS frame' not in ROMS['canvas'][0]
silent = ''.join(SEGMENTS)
canvas = 'LOG 9.0 CANVAS frame 60: 0 wrong\n' + silent

# A build with a check has to show that it ran, also without RIG_CHECK
for rom in ROMS['rdp']:
    assert run(clean, rom=rom) == (0, 'rdp check: 0 faults\n')
    assert run(silent, rom=rom) == (3, 'NOT CHECKED: no "RDP_CHECK is on" in the log, but this build has the check\n')
    assert run(canvas, check=['canvas'], rom=rom)[0] == 3
    assert run(FAULT + silent, rom=rom)[0] == 4
for rom in ROMS['canvas']:
    assert run(canvas, rom=rom) == (0, 'canvas check: 0 faults\n')
    assert run(silent, rom=rom)[0] == 3
    assert run(clean, check=rdp, rom=rom)[0] == 3
for rom in ROMS['none']:
    assert run(silent, rom=rom) == (0, '')
    assert run(silent, check=rdp, rom=rom)[0] == 3
# Other ROMs, and damaged ones
short = ROMS['none'][0]
for rom in (b'', bytes(9999), b'\x7fELF\x01\x02', *(short[:length] for length in range(0x1E00, len(short), 5))):
    assert run(silent, rom=rom) == (0, ''), len(rom)
