#!/usr/bin/env python3
"""Checks tools/check_handlers.py with small exception handlers."""
import os
import struct
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
from check_handlers import ERET, Program, check   # noqa: E402

BASE, GAME = 0x80300000, 0x80000120
K0, T0, T1 = 26, 8, 9
SW, LW, SD, LD = 0x2B, 0x23, 0x3F, 0x37
MFHI, MFLO, MTHI, MTLO, NOP = 0x4010, 0x4012, 0x01000011, 0x01000013, 0   # with $t0
CHANGE_T0 = 0x24080001                           # li $t0, 1
CHANGE_HI = 0x012A0018                           # mult $t1, $t2


def memory(op, register, offset=0):
    return op << 26 | K0 << 21 | register << 16 | offset


def jump(address):
    return 2 << 26 | (address & 0xFFFFFFF) >> 2


def program(folder, words, **symbols):
    """An ELF file with a section of code and its symbols."""
    names, table = b'\0', bytes(16)
    for name, index in symbols.items():
        table += struct.pack('>IIIBBH', len(names), BASE + index * 4, 0, 0, 0, 1)
        names += name.encode() + b'\0'
    parts, sections, at = [struct.pack(f'>{len(words)}I', *words), table, names], bytes(40), 52
    for (kind, flags, address, link), part in zip(((1, 6, BASE, 0), (2, 0, 0, 3), (3, 0, 0, 0)), parts):
        sections += struct.pack('>10I', 0, kind, flags, address, at, len(part), link, 0, 4, 0)
        at += len(part)
    header = b'\x7fELF\1\2\1'.ljust(16, b'\0') + struct.pack('>HHIIIIIHHHHHH', 2, 8, 1, 0, 0, at, 0, 52, 0, 0, 40, 4, 0)
    path = os.path.join(folder, 'a.elf')
    with open(path, 'wb') as f:
        f.write(header + b''.join(parts) + sections)
    return Program(path)


def main():
    with tempfile.TemporaryDirectory() as folder:
        def faults(words, **options):
            return sorted(text for _, text in check(program(folder, words, handler=0), BASE, **options)[0])

        good = [memory(SD, T0), CHANGE_T0, memory(LD, T0), ERET]
        assert faults(good) == []
        # The upper half is lost at either end
        assert faults([memory(SW, T0), CHANGE_T0, memory(LW, T0), ERET]) == [
            'leaves with a changed or shortened t0', 'stores t0 of the game with less than 64 bits']
        assert faults([memory(SD, T0), CHANGE_T0, memory(LW, T0), ERET]) == ['leaves with a changed or shortened t0']
        assert faults([CHANGE_T0, memory(SD, T0), memory(LD, T0), ERET]) == ['changes t0 without saving it']
        # Two registers in the wrong order, and two in one place
        swapped = [memory(SD, T0), memory(SD, T1, 8), CHANGE_T0, memory(LD, T0, 8), memory(LD, T1), ERET]
        assert faults(swapped) == ['leaves with a changed or shortened t0', 'leaves with a changed or shortened t1']
        assert faults([memory(SD, T0), memory(SD, T1), CHANGE_T0, memory(LD, T0), memory(LD, T1), ERET]) == [
            'leaves with a changed or shortened t0']
        # Only one of two ways restores it. The other one is a jump to the game, with an instruction behind it that still counts
        branch = 0x13400004                      # beqz $k0, to the second way
        ways = [memory(SD, T0), CHANGE_T0, branch, NOP, memory(LD, T0), ERET, NOP, jump(GAME), memory(LW, T0)]
        assert faults(ways, leave=[GAME]) == ['leaves with a changed or shortened t0']
        assert faults(ways[:-1] + [memory(LD, T0)], leave=[GAME]) == []
        assert faults([memory(SD, T0), MFHI, memory(SD, T0, 8), MFLO, memory(SD, T0, 16), CHANGE_HI,
                       memory(LD, T0, 8), MTHI, memory(LD, T0, 16), MTLO, memory(LD, T0), ERET]) == []
        assert faults([CHANGE_HI, ERET]) == [
            'changes hi without saving it', 'changes lo without saving it', 'leaves with a changed or shortened hi', 'leaves with a changed or shortened lo']
        # A jump through $k0
        away = [0x03400008, NOP]
        assert faults(away) == ['jumps through k0, which this check cannot follow'] and faults(away, jumps_leave=True) == []

        # Code that is copied runs somewhere else, and the game's handler replaces it later
        copied = program(folder, [NOP, *good[:-1], jump(GAME), NOP], early=1, end=6)
        entry = copied.add_entry(f'early={GAME:#x}:end')
        assert entry == GAME and check(copied, entry, leave=[GAME]) == (set(), 4)


if __name__ == '__main__':
    main()
