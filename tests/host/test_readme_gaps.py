#!/usr/bin/env python3
"""Checks that make_zip.py finds everything in the README that is not filled in yet."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'setup'))
from make_zip import find_gaps     # noqa: E402

FULL = """| On a real N64, version 1.0.0, December 27, 2026 | Classic | Poster |
| --- | --- | --- |
| A list, at rest | 60 (0) | 60 (1) |
"""

assert find_gaps(FULL) == []
assert len(find_gaps(FULL.replace('1.0.0', 'VERSION'))) == 1
assert len(find_gaps(FULL.replace('December 27, 2026', 'DATE'))) == 1
assert len(find_gaps(FULL.replace('60 (0)', ''))) == 1
assert len(find_gaps(FULL.replace(' 60 (1) ', ''))) == 1
