#!/usr/bin/env python3
"""The automatic test of the panel has to notice sound that comes late or runs out, and gaps."""
import contextlib
import io
import os
import struct
import sys
import types

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../console/panel_auto'))
import evidence   # noqa: E402
import panel_auto   # noqa: E402
import plan   # noqa: E402

READS = 60


def note(number, what, seconds, played, waiting, longest):
    ticks = seconds * panel_auto.TICKS_PER_SECOND
    return evidence.Note(struct.pack('>20I', number, what, ticks, *[0] * 13, played, waiting, longest, READS))


def passes(call, gaps=()):
    test = panel_auto.Test(types.SimpleNamespace(), types.SimpleNamespace(get_gaps=lambda session: gaps))
    test.session = 1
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
