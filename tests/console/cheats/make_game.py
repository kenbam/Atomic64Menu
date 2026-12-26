#!/usr/bin/env python3
"""make_game.py CODE IPL3_ROM OUT: puts a header, the IPL3 of a game with CIC 6102 and the checksum in front of the test game.

The cheat engine only knows the IPL3 of real games. It belongs to Nintendo, so take it from a game of your own and don't share OUT.
"""
import struct
import sys

M = 0xFFFFFFFF


def checksum(data):
    """What the IPL3 of the CIC 6102 compares with the header."""
    t1 = t2 = t3 = t4 = t5 = t6 = 0xF8CA4DDC
    for (d,) in struct.iter_unpack('>I', data):
        if (t6 + d) & M < t6:
            t4 = (t4 + 1) & M
        t6 = (t6 + d) & M
        t3 ^= d
        shift = d & 31
        r = ((d << shift) | (d >> (32 - shift))) & M
        t5 = (t5 + r) & M
        t2 ^= r if t2 > d else t6 ^ d
        t1 = (t1 + (t5 ^ d)) & M
    return t6 ^ t4 ^ t3, t5 ^ t2 ^ t1


code_path, rom_path, out_path = sys.argv[1:]
with open(code_path, 'rb') as f:
    code = f.read()
with open(rom_path, 'rb') as f:
    rom = f.read(0x1000 + 0x100000)
if rom[:4] != b'\x80\x37\x12\x40':
    sys.exit('The ROM has to be a .z64 file')
# Shows that the IPL3 is the right one and that the checksum is computed as it does
if checksum(rom[0x1000:]) != struct.unpack('>2I', rom[0x10:0x18]):
    sys.exit('This is not a game with CIC 6102')
header = struct.pack('>4I2I8x20s7x4sB', 0x80371240, 0xF, 0x80000400, 0, *checksum(code.ljust(0x100000, b'\0')), b'CHEAT TEST', b'NZZE', 0)
assert len(header) == 0x40
with open(out_path, 'wb') as f:
    f.write(header + rom[0x40:0x1000] + code)
