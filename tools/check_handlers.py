#!/usr/bin/env python3
"""check_handlers.py ELF ENTRY[=ADDRESS[:END]]...: code that interrupts a game gives every register back with all 64 bits.

Follows all paths of the finished program from each ENTRY, a symbol or an address, to eret or to a jump out of it. Finds registers
that are changed without being saved, saved with 32 bits (sw), or not restored with ld from the same place. The same for HI and LO.
A place is a register and an offset. The value of that register is not followed.
ADDRESS is where code runs that is copied before it runs, and END the symbol behind it.

--leave ADDRESS   the handler of the game: what jumps there leaves. An ENTRY can be at the same address, for code that is there before
--jumps-leave     so does jr $k0 or jr $k1
"""
import argparse
import struct
import sys

NAMES = 'zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp s8 ra hi lo'.split()
FREE = {0, 26, 27}
HI, LO = 32, 33
ERET = 0x42000018
LOST = 'overwritten'


class Program:
    def __init__(self, path):
        with open(path, 'rb') as f:
            data = self.data = f.read()
        if data[:4] != b'\x7fELF' or data[5] != 2:
            raise ValueError(f'{path} is not an ELF for the N64')
        wide = data[4] == 2
        header = struct.unpack_from('>16sHHIQQQIHHHHHH' if wide else '>16sHHIIIIIHHHHHH', data)
        self.sections = [struct.unpack_from('>IIQQQQIIQQ' if wide else '>IIIIIIIIII', data, header[6] + i * header[11]) for i in range(header[12])]
        self.symbols = {}
        self.copies = []    # (where it runs, end, where it is in the program)
        for section in self.sections:
            if section[1] != 2:
                continue
            names = self.sections[section[6]][4]
            for at in range(section[4], section[4] + section[5], 24 if wide else 16):
                if wide:
                    name, _, _, index, value, _ = struct.unpack_from('>IBBHQQ', data, at)
                else:
                    name, value, _, _, _, index = struct.unpack_from('>IIIBBH', data, at)
                if index:
                    self.symbols[data[names + name:data.index(b'\0', names + name)].decode()] = value & 0xFFFFFFFF

    def add_entry(self, text):
        """The address where an entry runs."""
        name, _, place = text.partition('=')
        start = self.symbols[name] if name in self.symbols else int(name, 0)
        if not place:
            return start
        address, _, end = place.partition(':')
        address = int(address, 0)
        self.copies.append((address, address + (self.symbols[end] - start if end else 0x1000), start))
        return address

    def word(self, address):
        """None where the program has no code."""
        for start, end, source in self.copies:
            if start <= address < end:
                address = source + address - start
                break
        for section in self.sections:
            start = section[3] & 0xFFFFFFFF
            if section[1] == 1 and section[2] & 2 and start <= address < start + section[5]:
                return struct.unpack_from('>I', self.data, section[4] + address - start)[0]
        return None


def run(w, state, fault):
    """One instruction without its jump. The state is the saved registers with their places, and the set of changed ones."""
    saved, dirty = dict(state[0]), state[1]
    op, rs, rt, rd, function = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w & 63
    place = rs, w & 0xFFFF
    writes, restored = [], []
    if op == 0:
        if function in (0x10, 0x12):                # mfhi, mflo: saves them while they are still the old ones
            source = HI if function == 0x10 else LO
            writes = [rd]
            if source not in dirty:
                saved[source] = None
        elif function in (0x11, 0x13):              # mthi, mtlo
            restored = [HI if function == 0x11 else LO]
        elif 0x18 <= function <= 0x1F:
            writes = [HI, LO]
        elif function not in (0x08, 0x0C, 0x0D, 0x0F) and not 0x30 <= function <= 0x36:
            writes = [rd]
    elif op == 1:
        writes = [31] if rt & 0x10 else []
    elif op == 3:
        writes = [31]
    elif op == 0x37:                                # ld
        restored = [rt]
    elif 8 <= op <= 0xF or 0x18 <= op <= 0x1B or op in (0x30, 0x34, 0x38, 0x3C) or 0x20 <= op <= 0x27:
        writes = [rt]
    elif 0x28 <= op <= 0x2E or op == 0x3F:          # stores, the last one is sd
        for register in [r for r, there in saved.items() if there == place and r != rt]:
            saved[register] = LOST
        if op == 0x3F and rt not in dirty:
            saved[rt] = place
        elif op != 0x3F and rt not in FREE and rt not in dirty and rt not in saved:
            fault(f'stores {NAMES[rt]} of the game with less than 64 bits')
            saved[rt] = None
    elif op == 0x10 and rs in (0, 1):
        writes = [rt]
    elif op in (0x11, 0x31, 0x35, 0x39, 0x3D):
        fault('uses the floating point unit')
    for register in restored:
        if register in saved and (op != 0x37 or saved[register] in (None, place)):
            dirty = dirty - {register}
        else:
            writes.append(register)
    for register in writes:
        if register not in FREE:
            if register not in saved:
                fault(f'changes {NAMES[register]} without saving it')
                saved[register] = None
            dirty = dirty | {register}
    return frozenset(saved.items()), dirty


def check(program, entry, leave=(), jumps_leave=False):
    """Returns the faults as {(address, text)} and the number of instructions."""
    faults, seen = set(), set()
    start = (entry, (frozenset(), frozenset()), ())
    todo = [start]

    def left(pc, state):
        faults.update((pc, f'leaves with a changed or shortened {NAMES[register]}') for register in state[1])

    while todo:
        at = todo.pop()
        if at in seen:
            continue
        seen.add(at)
        if len(seen) > 500000:
            raise ValueError('too many paths')
        pc, state, calls = at
        if pc in leave and at != start:
            left(pc, state)
            continue
        w, delay = program.word(pc), program.word(pc + 4)
        if w is None or w == 0xFFFFFFFF:
            faults.add((pc, 'runs into something that is not code of this program'))
            continue
        if w == ERET:
            left(pc, state)
            continue
        op, rs, rt, function = w >> 26, w >> 21 & 31, w >> 16 & 31, w & 63
        state = run(w, state, lambda text: faults.add((pc, text)))
        if not (1 <= op <= 7 or 0x14 <= op <= 0x17 or op == 0 and function in (8, 9)):
            todo.append((pc + 4, state, calls))
            continue
        if delay is None:
            faults.add((pc, 'ends in a jump'))
            continue
        after = run(delay, state, lambda text: faults.add((pc + 4, text)))
        near = pc + 4 + ((w & 0xFFFF ^ 0x8000) - 0x8000) * 4
        if op in (2, 3):
            todo.append((pc & 0xF0000000 | (w & 0x3FFFFFF) << 2, after, calls + (pc + 8,) if op == 3 else calls))
        elif op == 0:
            if function == 8 and rs == 31 and calls:
                todo.append((calls[-1], after, calls[:-1]))
            elif function == 8 and rs in (26, 27) and jumps_leave:
                left(pc, after)
            else:
                faults.add((pc, f'jumps through {NAMES[rs]}, which this check cannot follow'))
        elif op == 1 and rt & 0x10:                 # bal and the others with a link
            todo += [(near, after, calls + (pc + 8,)), (pc + 8, after, calls)]
        else:
            likely = op >= 0x14 or op == 1 and rt & 2
            todo.append((near, after, calls))
            if not (op == 4 and rs == rt):
                todo.append((pc + 8, state if likely else after, calls))
    return faults, len({x[0] for x in seen})


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('elf')
    parser.add_argument('entries', nargs='+', metavar='ENTRY')
    parser.add_argument('--leave', type=lambda text: int(text, 0), action='append', default=[])
    parser.add_argument('--jumps-leave', action='store_true')
    options = parser.parse_args()
    program = Program(options.elf)
    entries = [(text.partition('=')[0], program.add_entry(text)) for text in options.entries]
    bad = 0
    for name, address in entries:
        faults, count = check(program, address, options.leave, options.jumps_leave)
        print(f'{name}: {count} instructions, {len(faults)} faults')
        for place, text in sorted(faults):
            print(f'  {place:08X}: {text}')
        bad += len(faults)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()
