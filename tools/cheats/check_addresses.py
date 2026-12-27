#!/usr/bin/env python3
"""check_addresses.py DUMPS LISTS REPORT

Prints the cheats that write into the machine code of the running game. DUMPS has its memory (CHECK_CODE-NAME.ram, from the
emulator), LISTS and REPORT are from make_cheat_files.py. "value" changes a part of an instruction, "instruction" all of it.
Both can be right: look at the machine code before and after.
"""
import csv
import glob
import os
import struct
import sys

from cheat_codes import read_list

MASK = 0x7FFFFF
AROUND = 64                 # Bytes before and after that have to look like code
FUNCTIONS = {0, 2, 3, 4, 6, 7, 8, 9, 12, 13, 16, 17, 18, 19, 24, 25, 26, 27, 32, 33, 34, 35, 36, 37, 38, 39, 42, 43, 45, 47, 56, 60, 62, 63}
OPS = {*range(1, 18), 20, 21, 22, 23, *range(32, 39), 40, 41, 42, 43, 46, 49, 53, 57, 61}
COMMON = {*range(16), 32, 33, 35, 36, 37, 40, 41, 43}      # Tables of floats can look like the others
JUMPS, LUI = (2, 3), 15


def is_instruction(word):
    op = word >> 26
    if op == 0:
        return word & 63 in FUNCTIONS
    if op == LUI:
        return word >> 21 & 31 == 0
    if op in JUMPS:
        return word & 0x3FFFFFF < 0x200000      # Within 8 MB
    return op in OPS


def is_code(memory, address):
    start = max(0, (address & MASK & ~3) - AROUND)
    words = [word for word, in struct.iter_unpack('>I', memory[start:start + 2 * AROUND])]
    used = [word for word in words if word]
    return (len(used) >= 20 and len(set(words)) >= 16 and all(map(is_instruction, used))
            and sum(word >> 26 in COMMON for word in used) >= 0.7 * len(used))


def new_instructions(cheat, memory):
    """If each word that changes gets the upper half of an instruction, with the lower half new or as it was."""
    halves = {address & MASK: value for address, value, size in cheat.writes() if size == 2}
    for address, _, size in cheat.writes():
        word = address & MASK & ~3
        if size == 1 or address & 1 or word not in halves or word + 4 > len(memory):
            return False
        low = halves.get(word + 2, struct.unpack_from('>H', memory, word + 2)[0])
        if not is_instruction(halves[word] << 16 | low):
            return False
    return True


def check(cheat, memories):
    for memory in memories:
        if any(is_code(memory, address) for address, _, _ in cheat.writes()):
            return 'instruction' if new_instructions(cheat, memory) else 'value'
    return None


def main():
    dumps, lists, report = sys.argv[1:]
    with open(report, encoding='utf-8') as f:
        rows = list(csv.DictReader(f, delimiter='\t'))
    missing = 0
    for row in rows:
        path = os.path.join(lists, row['ROM'] + '.datel.txt')
        if not os.path.exists(path):
            continue
        memories = []
        for dump in sorted(glob.glob(os.path.join(dumps, row['check code'] + '-*.ram'))):
            with open(dump, 'rb') as f:
                memories.append(f.read())
        missing += not memories
        with open(path, encoding='utf-8') as f:
            for cheat in read_list(f.read()):
                found = check(cheat, memories)
                if found:
                    print(found, row['check code'], f'{cheat.codes[0][0]:08X}', row['ROM'], cheat.name, sep='\t', flush=True)
    print(f'{missing} games have no memory dump.')


if __name__ == '__main__':
    main()
