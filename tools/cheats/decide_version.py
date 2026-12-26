#!/usr/bin/env python3
"""decide_version.py DUMPS REPORT CARD OUT

For ROMs no database knows, or only a few cheats of. REPORT is from make_cheat_files.py without --checked. DUMPS has the
memory of the running games (CHECK_CODE-1.ram and -2.ram, from the emulator). The code of a game names the addresses of its
variables. Codes for the right version write to many of these addresses, codes for another version to hardly any. Compares each version in the old cheat file with the same list moved by a few bytes, and writes the
cheats of the version that fits to OUT, for make_cheat_files.py --checked.
"""
import array
import csv
import json
import os
import sys

from cheat_codes import problem, read_list
from old_lists import SURE, places, split_versions, usable

SIZES = {0x20: 1, 0x24: 1, 0x28: 1, 0x21: 2, 0x25: 2, 0x29: 2, 0x23: 4, 0x27: 4, 0x2B: 4, 0x31: 4, 0x39: 4, 0x35: 8, 0x37: 8, 0x3D: 8, 0x3F: 8}
STORES = (0x28, 0x29, 0x2B, 0x31, 0x35, 0x39, 0x3D, 0x3F)    # Or loads that leave the integer registers alone
ADDIU, ORI, LUI = 0x09, 0x0D, 0x0F
NEAR = 48                   # A register keeps its address for this many instructions at most
SHIFTS = [step * sign for step in (0x40, 0x80, 0x100, 0x1C0, 0x300, 0x480, 0x700, 0xA00) for sign in (1, -1)]
MASK = 0x7FFFFF


def named_addresses(data):
    """Every byte that the code loads, stores or points to with a fixed address."""
    words = array.array('I', data[:len(data) & ~3])
    if sys.byteorder == 'little':
        words.byteswap()
    out, value, since = set(), [None] * 32, [0] * 32
    for i, word in enumerate(words):
        op = word >> 26
        if op == LUI:
            target, high = word >> 16 & 31, word & 0xFFFF
            value[target] = high << 16 if 0x8000 <= high <= 0x8080 or 0xA000 <= high <= 0xA080 else None
            since[target] = i
        elif op in SIZES or op in (ADDIU, ORI):
            source, target = word >> 21 & 31, word >> 16 & 31
            base = value[source] if i - since[source] < NEAR else None
            offset = word & 0xFFFF
            if op == ORI:
                address = None if base is None or base & 0xFFFF else base | offset
            else:
                address = None if base is None else base + offset - (0x10000 if offset & 0x8000 else 0)
            if address is not None:
                size = SIZES.get(op, 1)
                out.update(range(address & MASK & ~(size - 1), (address & MASK & ~(size - 1)) + size))
            if op in (ADDIU, ORI):
                value[target], since[target] = address, i
            elif op not in STORES:
                value[target] = None
    return out


def score(addresses, named):
    """Share of the addresses that the code names, and the share for the same list a little further on."""
    if not addresses:
        return 0, 0
    share = lambda shift: sum((a & MASK) + shift in named for a in addresses) / len(addresses)    # noqa: E731
    return share(0), sum(map(share, SHIFTS)) / len(SHIFTS)


def fits(share, other, count):
    """At least twice, and more often than chance does with three standard deviations, or clearly above it in a short list."""
    if share * count < 2 or share < 1.5 * other:
        return False
    chance = max((other * (1 - other) / count) ** 0.5, 0.5 / count)
    return share - other >= 3 * chance or share >= 0.1 and share >= 2.5 * other


def main():
    dumps, report, card, out = sys.argv[1:]
    found = {}
    with open(report, encoding='utf-8') as f:
        rows = [row for row in csv.DictReader(f, delimiter='\t') if row['before'] != '0' and int(row['after']) < 24]
    for row in rows:
        paths = [os.path.join(dumps, f"{row['check code']}-{i}.ram") for i in (1, 2)]
        if not all(map(os.path.exists, paths)):
            continue
        named = set()
        for path in paths:
            with open(path, 'rb') as f:
                named |= named_addresses(f.read())
        with open(os.path.join(card, row['ROM'] + '.datel.txt'), encoding='utf-8', errors='replace') as f:
            old = [cheat for cheat in read_list(f.read()) if not problem(cheat, 'NDP')]
        add, line = [], []
        groups = split_versions(old)
        for i, group in enumerate(groups):
            addresses = places(group)
            share, other = score(addresses, named)
            good = fits(share, other, len(addresses)) and (i > 0 or len(groups) == 1 or share >= SURE)
            line.append(f'{len(group)} cheats {share:.2f} against {other:.2f}{" yes" if good else ""}')
            if good:
                add += usable(group)
        print(row['ROM'], '|', ' | '.join(line[:6]), flush=True)
        if add:
            found[row['check code']] = {'add': [{'name': cheat.name, 'codes': cheat.codes} for cheat in add]}
    with open(out, 'w', encoding='utf-8') as f:
        json.dump(found, f, indent=1)


if __name__ == '__main__':
    main()
