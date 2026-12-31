#!/usr/bin/env python3
"""check_panel_stack.py [--calls BYTES] ELF...: the stack of the panel in src/suspend is large enough.

Follows all code of the finished program from panel_main on, and adds up what each function takes from $sp.
With --calls, it may call functions of another program, and they need at most so many.
"""
import argparse
import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_handlers import Program   # noqa: E402


def check(program, calls):
    """Returns the bytes that the deepest calls need."""
    functions = {address for name, address in program.symbols.items() if not name.startswith(('.', '$'))}
    depths = {}

    def follow(function, callers):
        """The most that a function and everything it calls take."""
        if function in callers:
            raise ValueError(f'{function:08X} calls itself')
        if function in depths:
            return depths[function]
        most, seen, todo = 0, set(), [(function, 0)]
        while todo:
            pc, depth = todo.pop()
            if (pc, depth) in seen:
                continue
            seen.add((pc, depth))
            w, slot = program.word(pc), program.word(pc + 4)
            if w is None:
                raise ValueError(f'{pc:08X} is not code')
            op, change = w >> 26, 0
            if w >> 16 == 0x27BD:                   # addiu $sp, $sp
                change = -((w & 0xFFFF ^ 0x8000) - 0x8000)
            most = max(most, depth + change)
            after = depth
            if slot is not None and slot >> 16 == 0x27BD:
                after -= (slot & 0xFFFF ^ 0x8000) - 0x8000
            branch = (pc + 4 + ((w & 0xFFFF ^ 0x8000) - 0x8000) * 4) & 0xFFFFFFFF
            if op == 0 and w & 63 == 9:             # jalr
                if calls is None:
                    raise ValueError(f'{pc:08X} calls an unknown function')
                most = max(most, after + calls)
                todo.append((pc + 8, after))
                continue
            if op == 0 and w & 63 == 8:             # jr
                continue
            if op in (2, 3):                        # j, jal
                target = pc & 0xF0000000 | (w & 0x3FFFFFF) << 2
                if op == 3 or target in functions:
                    most = max(most, after + follow(target, callers | {function}))
                if op == 3:
                    todo.append((pc + 8, after))
                elif target not in functions:
                    todo.append((target, after))
            elif op == 1 or 4 <= op <= 7 or 0x14 <= op <= 0x17 or op == 0x11 and w >> 21 & 31 == 8:
                always = op == 4 and not w >> 16 & 0x3FF
                if op == 1 and w >> 20 & 1:         # bal
                    most = max(most, after + follow(branch, callers | {function}))
                elif branch in functions and branch != function:
                    most = max(most, after + follow(branch, callers | {function}))
                else:
                    todo.append((branch, after))
                if not always:
                    todo.append((pc + 8, after))
            else:
                todo.append((pc + 4, depth + change))
        depths[function] = most
        return most

    return follow(program.symbols['panel_main'], frozenset())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--calls', type=int)
    parser.add_argument('elf', nargs='+')
    options = parser.parse_args()
    bad = False
    for path in options.elf:
        program = Program(path)
        need = program.symbols['stack_frame'] + check(program, options.calls)
        have = program.symbols['stack_end'] - program.symbols['stack_start']
        print(f'{path}: needs {need} of {have} bytes for the stack')
        bad |= need > have
    if bad:
        print('The stack of the panel is too small, see resident.ld')
    sys.exit(bad)


if __name__ == '__main__':
    main()
