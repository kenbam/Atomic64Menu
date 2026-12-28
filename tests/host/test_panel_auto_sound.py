#!/usr/bin/env python3
"""The automatic test of the panel has to notice sound that comes late or runs out, and gaps."""
import contextlib
import io
import os
import struct
import sys
import tempfile
import types

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../console/panel_auto'))
import consoles   # noqa: E402
import evidence   # noqa: E402
import panel_auto   # noqa: E402
import plan   # noqa: E402

READS = 60


def note(number, what, seconds, played, waiting, longest):
    ticks = seconds * panel_auto.TICKS_PER_SECOND
    return evidence.Note(struct.pack('>20I', number, what, ticks, *[0] * 13, played, waiting, longest, READS))


def passes(call, gaps=(), suspended=()):
    test = panel_auto.Test(types.SimpleNamespace(), types.SimpleNamespace(get_gaps=lambda session: [gap if len(gap) > 2 else (*gap, []) for gap in gaps]))
    test.session = 1
    test.suspended = set(suspended)
    with contextlib.redirect_stdout(io.StringIO()):
        call(test)
    assert len(test.points) == 1
    return test.points[0][1]


def ahead(*later):
    first = READS * 1000, 0, 1000
    notes = [note(1, plan.OPENED, 10, *first), note(2, plan.CLOSED, 10, *first), note(3, plan.OPENED, 14, *later)]
    return passes(lambda test: test.check_sound_ahead('', notes))


assert ahead(READS * 1000, 0, 1000)
assert ahead(READS * 900, 0, 1000)
assert not ahead(READS * 1000, READS, 1000)     # One more buffer waits
assert not ahead(0, 0, 0)
assert passes(panel_auto.Test.check_gaps, [(3.6, 6), (60.0, 40)])
assert not passes(panel_auto.Test.check_gaps, [(7.0, 3), (3.1, 186)])
assert not passes(panel_auto.Test.check_gaps, [(3.6, 30)])
assert passes(panel_auto.Test.check_gaps, [(7.0, 3), (1.3, 41)], suspended=[1])         # Only the last second before the game leaves
assert not passes(panel_auto.Test.check_gaps, [(7.0, 41), (1.3, 3)], suspended=[1])
assert passes(panel_auto.Test.check_gaps, [(1.3, 41, [0.6] * 40)], suspended=[1])
assert not passes(panel_auto.Test.check_gaps, [(1.3, 2, [5.1])], suspended=[1])         # One that everyone hears
assert not passes(panel_auto.Test.check_gaps, [(1.3, 61, [1.8] * 60)], suspended=[1])   # Too much in all
with tempfile.TemporaryDirectory() as folder:
    os.mkdir(os.path.join(folder, 'emulator-1'))
    with open(os.path.join(folder, 'emulator-1', 'events.log'), 'w') as f:
        f.write('GAP at=10.0 dur=500.00\nWATCHLO 1000.0 00000000 pc=1\nWATCHLO 1000.0 00000181 pc=2\nPANEL changed bytes=0\n'
                'GAP at=998.0 dur=1800.00\nGAP at=1020.0 dur=0.50\nGAP at=1040.0 dur=6.00\nWATCHLO 2000.0 00000000 pc=3\nGAP at=2002.0 dur=300.00\n')
    [(seconds, gaps, lengths)] = consoles.Emulator.get_gaps(types.SimpleNamespace(out=folder), 1)
    assert round(seconds, 3) == 1.002 and gaps == 4 and lengths == [0.5, 6.0]


def shows(*pictures, black=()):
    """Each picture is what the note says: 0, or 1 if the N64 saw an empty one. Black has the ones that are empty on the PC."""
    notes = [evidence.Note(struct.pack('>20I', number, plan.OPENED, 0, 0, empty, *[0] * 15)) for number, empty in enumerate(pictures, 1)]

    def call(test):
        test.black = {number: str(number) for number in black}
        test.check_pictures('', notes)
    return passes(call)


assert shows(0, 0)
assert shows(0, 1, 0, black=[2])
assert shows(1, 1, 1, 1, 1, 0, black=range(1, 6))
assert not shows()
assert not shows(0, 0, 0, black=[2])            # The panel took another place than the TV
assert not shows(0, 1, black=[2])               # Nobody knows whether it would have come back
assert not shows(1, 1, 1, 1, 1, 1, 0, black=range(1, 7))


def last_line(*pictures):
    test = panel_auto.Test(None, None)
    test.black = {number: str(number) for number, empty in enumerate(pictures, 1) if empty}
    with contextlib.redirect_stdout(io.StringIO()) as text:
        test.check_pictures('', [evidence.Note(struct.pack('>20I', number, plan.OPENED, 0, 0, empty, *[0] * 15)) for number, empty in enumerate(pictures, 1)])
        test.finish('')
    return text.getvalue().splitlines()[-1]


assert 'empty picture 2 times' in last_line(0, 1, 1, 0)
assert 'empty' not in last_line(0, 0)
