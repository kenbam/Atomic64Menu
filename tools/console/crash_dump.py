#!/usr/bin/env python3
"""Reads what a menu built with FEATURE_CRASH_DUMP left in the SC64, while the crash screen is on.

    crash_dump.py read OUT.bin              copies it from the SC64 (SC64_DEPLOYER is the tool)
    crash_dump.py show OUT.bin menu.elf     prints registers and the functions on the stack (NM is nm for the N64)

The copy is the whole memory of the console, so keep it private: it has settings and file names from the card.
"""
import bisect, os, struct, subprocess, sys

ADDRESS, SIZE, MAGIC = 0x00400000, 8 << 20, b"CRAS"
KINDS = {1: "exception", 2: "assertion", 3: "RSP crash"}
NAMES = "zr at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp fp ra".split()


def read(path):
    subprocess.run([os.environ["SC64_DEPLOYER"], "dump", hex(ADDRESS), str(SIZE), path], check=True)


class Symbols:
    def __init__(self, elf):
        lines = subprocess.run([os.environ.get("NM", "mips64-elf-nm"), "-n", elf], capture_output=True, text=True, check=True).stdout.splitlines()
        self.all = [(int(a, 16) & 0xFFFFFFFF, kind, name) for a, kind, name in (l.split(" ", 2) for l in lines if l[0] != " ")]
        self.starts = [s[0] for s in self.all]
        self.code_end = max(a for a, kind, _ in self.all if kind in "tT")

    def name(self, address, code=False):
        i = bisect.bisect_right(self.starts, address) - 1
        if i < 0 or (code and not (address < self.code_end and self.all[i][1] in "tT")) or address - self.starts[i] > 0x10000:
            return ""
        return f"{self.all[i][2]}+0x{address - self.starts[i]:x}"

    def address(self, name):
        return next((a for a, _, n in self.all if n == name), None)


def show(path, elf):
    memory = open(path, "rb").read()
    symbols = Symbols(elf)
    at = (symbols.address("crash") or 0) & 0x7FFFFF
    if memory[at:at + 4] != MAGIC:
        sys.exit("No crash of this menu in the copy")
    kind, stack, caller = struct.unpack_from(">3I", memory, at + 4)
    print(KINDS.get(kind, kind), "in", symbols.name(caller), f"({caller:08x})")
    print("SP registers", *(f"{v:08x}" for v in struct.unpack_from(">8I", memory, at + 16)))
    print("DP registers", *(f"{v:08x}" for v in struct.unpack_from(">4I", memory, at + 48)))
    if kind == 1:
        registers = struct.unpack_from(">32Q", memory, at + 64)
        for i, value in enumerate(registers):
            print(f"  {NAMES[i]} {value:016x} {symbols.name(value & 0xFFFFFFFF)}")
    print("Stack, words that point into code:")
    for address in range(stack & 0x7FFFFC, min((stack & 0x7FFFFC) + 0x1000, SIZE), 4):
        value = struct.unpack_from(">I", memory, address)[0]
        name = symbols.name(value, code=True)
        if name and value % 4 == 0:
            print(f"  {address | 0x80000000:08x} {value:08x} {name}")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "read":
        read(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == "show":
        show(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
