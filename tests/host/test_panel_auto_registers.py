#!/usr/bin/env python3
"""The registers after going on: what may differ, and what may not. The TLB entries are from Tetrisphere on a console."""
import os
import struct
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../console/panel_auto'))
import evidence as ev


def make_header(**values):
    header = bytearray(ev.HEADER_SIZE)
    for name, value in values.items():
        struct.pack_into('>I', header, ev.WORDS_OFFSET + 4 * ev.WORDS.index(name.replace('_', '.', 1)), value)
    return bytes(header)


def is_same(before, after):
    return not ev.compare_registers(make_header(**before), make_header(**after))


entry = dict(tlb1_mask=0x18000, tlb1_hi=0x4BA000, tlb1_lo0=0x911B, tlb1_lo1=0x83DF)
assert is_same(entry, {**entry, 'tlb1_hi': 0x4A2000})
assert is_same(dict(tlb1_mask=0x1E1E000, tlb1_hi=0x7FC000), dict(tlb1_mask=0x1E1E000, tlb1_hi=0x1E0000))
# Another address, another ASID, or a mask that got lost
assert not is_same(entry, {**entry, 'tlb1_hi': 0x422000})
assert not is_same(entry, {**entry, 'tlb1_hi': 0x4A2001})
assert not is_same(entry, {**entry, 'tlb1_hi': 0x4A2000, 'tlb1_mask': 0})
assert not is_same(entry, {**entry, 'tlb1_hi': 0x4A2000, 'tlb1_lo0': 0x9119})
# The picture has to be on right away
assert not is_same(dict(vi9=0x6C02EC), dict(vi9=0))
# Without a mask all of the address counts
assert not is_same(dict(tlb2_hi=0x409C000), dict(tlb2_hi=0x4098000))
