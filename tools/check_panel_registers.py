#!/usr/bin/env python3
"""check_panel_registers.py ELF...: the panel of src/suspend gives a game all 64 bits of its registers back.

Follows every path of the finished program from the exception handler in stub.S to where the handler of the game starts, through
the guard, the lists for transfer and entry.S. check_handlers.py can't do that, because this code jumps through registers and
saves some of them in other files than it loads them. Knows which value every register and every 64-bit variable has.
panel_main is C. It may change everything but $sp.
"""
import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_handlers import FREE, HI, LO, NAMES, Program   # noqa: E402

GAME = 0x80000120                       # MOVED_VECTOR in stub.S
MOVE_VECTOR = 0xA0000190                # the watch goes on with an instruction that only uses $k0 and $k1
STUB_CODE = 0x18
SP = 29
UNCACHED = 0x20000000
CARTRIDGE = 0xB0000000


def signed(w):
    return (w & 0xFFFF ^ 0x8000) - 0x8000


def number(value):
    return value if isinstance(value, int) else None


def calculate(w, a, b):
    """The result of an instruction, or None if it isn't known."""
    op, function, shift = w >> 26, w & 63, w >> 6 & 31
    if op == 0x0F:                      # lui
        return (w & 0xFFFF) << 16
    if op == 0 and function == 0:       # sll
        return None if b is None else b << shift & 0xFFFFFFFF
    if a is None:
        return None
    if op == 9:                         # addiu
        return a + signed(w) & 0xFFFFFFFF
    if op == 0x0C:                      # andi
        return a & w & 0xFFFF
    if op == 0x0D:                      # ori
        return a | w & 0xFFFF
    if op == 0x0E:                      # xori
        return a ^ w & 0xFFFF
    if op == 0 and b is not None:
        return {0x21: a + b & 0xFFFFFFFF, 0x25: a | b, 0x2D: a + b & 0xFFFFFFFF}.get(function)
    return None


def check(program):
    """Returns the faults, and how often each of the ways out was found."""
    symbols = program.symbols
    panel, panel_main, transfer = symbols['panel_start'], symbols['panel_main'], symbols['transfer']
    overlay = symbols['overlay_cart_uncached']
    faults, seen, visits, loops = set(), set(), {}, set()
    ways = {'game': 0, 'panel_main': 0, 'other program': 0}

    def word(address):
        if overlay <= address < overlay + 0x2000:
            address += panel - overlay
        return program.word(address)

    # The registers of the game are ('game', number). None is a value that nobody knows.
    game = tuple(('game', register) if register else 0 for register in range(34))
    todo = [(symbols['stub'] + STUB_CODE, game, frozenset(), None)]
    while todo:
        pc, registers, memory, after = todo.pop()
        visits[pc] = visits.get(pc, 0) + 1
        if pc in loops and visits[pc] > 4:      # Forget the counters, or it would follow every round
            counters = (8, 9, 27) if pc >= CARTRIDGE else (9, 27)
            registers = tuple(None if register in counters and number(value) is not None else value for register, value in enumerate(registers))
        at = (pc, registers, memory, after)
        if at in seen:
            continue
        seen.add(at)
        if len(seen) > 200000:
            raise ValueError('too many paths')
        if pc in (GAME, MOVE_VECTOR):
            ways['game'] += 1
            faults.update(f'{NAMES[register]} is not what the game had in it' for register in range(34)
                if register not in FREE and registers[register] != game[register])
            continue
        w = word(pc)
        if w is None:
            faults.add(f'{pc:08X}: runs into something that is not code of this program')
            continue

        op, rs, rt, rd, function = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w & 63
        now, variables = list(registers), dict(memory)
        base = number(now[rs])
        address = None if base is None else (base + signed(w)) & 0xFFFFFFFF
        cached = None if address is None else address & ~UNCACHED
        target = taken = None
        likely = False
        if op == 0 and function == 8:                   # jr
            target = base
            if target is None:
                faults.add(f'{pc:08X}: jumps to an unknown address')
                continue
            taken = True
        elif op in (2, 3):                              # j, jal
            target, taken = pc & 0xF0000000 | (w & 0x3FFFFFF) << 2, True
        elif op in (4, 5, 0x14, 0x15):                  # beq, bne and the likely ones
            target, likely = (pc + 4 + signed(w) * 4) & 0xFFFFFFFF, op >= 0x14
            if target <= pc:
                loops.add(target)
            if rs == rt:
                taken = not op & 1
            elif base is not None and number(now[rt]) is not None:
                taken = (base == now[rt]) != bool(op & 1)
        elif op == 0 and function in (0x10, 0x12):      # mfhi, mflo
            now[rd] = now[HI if function == 0x10 else LO]
        elif op == 0 and function in (0x11, 0x13):      # mthi, mtlo
            now[HI if function == 0x11 else LO] = now[rs]
        elif op == 0 and function in (0x25, 0x2D) and 0 in (rs, rt):    # move
            now[rd] = now[rs or rt]
        elif op == 0:
            now[rd] = calculate(w, base, number(now[rt]))
            if 0x18 <= function <= 0x1F:
                now[HI] = now[LO] = None
        elif 9 <= op <= 0x0F and op not in (0x0A, 0x0B):
            now[rt] = calculate(w, base, None)
        elif op == 0x3F and cached is not None:         # sd
            variables[cached] = now[rt]
        elif op == 0x37:                                # ld
            now[rt] = variables.get(cached)
        elif op == 0x2B:                                # sw
            if now[rt] == game[rt] and rt:
                faults.add(f'{pc:08X}: stores {NAMES[rt]} of the game with 32 bits')
            if cached is not None:
                variables.pop(cached & ~7, None)
        elif op in (0x20, 0x21, 0x22, 0x23, 0x25, 0x26):    # lb, lh, lwl, lw, lhu, lwr
            now[rt] = None
            if transfer <= pc < transfer + 0x90 and base is not None and base >= CARTRIDGE:
                now[rt] = word(address)
                if now[rt] is None:                     # the list of the other program, resident.elf or state.elf
                    ways['other program'] += 1
                    continue
        elif op == 0x10 and rs == 0:                    # mfc0
            now[rt] = None
        elif op != 0x2F and not (op == 0x10 and rs == 4):   # cache, mtc0
            faults.add(f'{pc:08X}: this check does not know {w:08X}')
        now[0] = 0

        now, variables = tuple(now), frozenset(variables.items())
        if after == panel_main:
            ways['panel_main'] += 1
            todo.append((pc + 4, tuple(value if register in (0, SP) else None for register, value in enumerate(now)), variables, None))
        elif after is not None:
            todo.append((after, now, variables, None))
        elif target is None:
            todo.append((pc + 4, now, variables, None))
        else:
            if taken is not False:
                todo.append((pc + 4, now, variables, target))
            if taken is not True:
                todo.append((pc + 8, now, variables, None) if likely else (pc + 4, now, variables, pc + 8))
    faults.update(f'found no way to the {name}' for name in ('game', 'panel_main') if not ways[name])
    return faults, ways


def main():
    bad = 0
    for path in sys.argv[1:]:
        faults, ways = check(Program(path))
        print(f'{path}: {", ".join(f"{count} ways to the {name}" for name, count in ways.items())}, {len(faults)} faults')
        for text in sorted(faults):
            print('  ' + text)
        bad += len(faults)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()
