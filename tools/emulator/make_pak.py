"""Makes or changes Controller Pak images for the test rig.

make_pak.py FILE --banks 1 "MARIO KART 64:121" "QUAKE:10"    a new pak with these saves
make_pak.py FILE --add "MARIO KART 64:121"                   what a game does: it adds or replaces a save
make_pak.py FILE --list
--seed 1 makes the same file every time. Without it, no two paks are the same.
"""
import argparse
import os
import random
import struct

PAGE = 256
BANK = 32768


def header_pages(banks):
    return 3 + 2 * banks


def new_pak(banks):
    data = bytearray(banks * BANK)
    ident = random_bytes(24) + struct.pack('>HBB', 1, banks, 0)
    total = sum(struct.unpack('>14H', ident)) & 0xFFFF
    ident += struct.pack('>HH', total, (0xFFF2 - total) & 0xFFFF)
    for offset in (0x20, 0x60, 0x80, 0xC0):
        data[offset:offset + 32] = ident
    for bank in range(banks):
        for page in range(header_pages(banks) if bank == 0 else 1, 128):
            struct.pack_into('>H', data, (1 + bank) * PAGE + page * 2, 3)
    update_checksums(data, banks)
    return data


def update_checksums(data, banks):
    for bank in range(banks):
        table = (1 + bank) * PAGE
        first = header_pages(banks) if bank == 0 else 1
        data[table + 1] = sum(data[table + first * 2:table + PAGE]) & 0xFF
        copy = table + banks * PAGE
        data[copy:copy + PAGE] = data[table:table + PAGE]


def encode(name):
    out = bytearray(16)
    for i, c in enumerate(name[:16]):
        out[i] = 0x0F if c == ' ' else 0x10 + ord(c) - 48 if c.isdigit() else 0x1A + ord(c) - 65
    return out


def decode(raw):
    return ''.join('' if c == 0 else ' ' if c == 0x0F else chr(48 + c - 0x10) if c < 0x1A else chr(65 + c - 0x1A)
                   if c < 0x34 else '?' for c in raw)


def notes(data):
    banks = data[0x20 + 26]
    start = (1 + 2 * banks) * PAGE
    for index in range(16):
        header = start + index * 32
        if any(data[header:header + 4]):
            links = [struct.unpack_from('>H', data, header + 6)[0]]
            while links[-1] != 1:
                links.append(struct.unpack_from('>H', data, PAGE + (links[-1] >> 8) * PAGE + (links[-1] & 0xFF) * 2)[0])
            yield index, decode(data[header + 16:header + 32]), links[:-1]


def add_note(data, name, pages):
    banks = data[0x20 + 26]
    index = None
    for i, old, links in notes(data):
        if old == name:
            index = i
            for link in links:
                struct.pack_into('>H', data, PAGE + (link >> 8) * PAGE + (link & 0xFF) * 2, 3)
    used = {i for i, _, _ in notes(data)}
    index = min(set(range(16)) - used) if index is None else index
    free = [(bank << 8) | page for bank in range(banks) for page in range(header_pages(banks) if bank == 0 else 1, 128)
            if struct.unpack_from('>H', data, (1 + bank) * PAGE + page * 2)[0] == 3][:pages]
    assert len(free) == pages, 'the pak is full'
    for link, following in zip(free, free[1:] + [1]):
        struct.pack_into('>H', data, PAGE + (link >> 8) * PAGE + (link & 0xFF) * 2, following)
        offset = (link >> 8) * BANK + (link & 0xFF) * PAGE
        data[offset:offset + PAGE] = random_bytes(PAGE)
    header = (1 + 2 * banks) * PAGE + index * 32
    data[header:header + 32] = b'NKTE01' + struct.pack('>HB', free[0], 2) + bytes(7) + encode(name)
    update_checksums(data, banks)


parser = argparse.ArgumentParser()
parser.add_argument('file')
parser.add_argument('saves', nargs='*')
parser.add_argument('--banks', type=int, default=1)
parser.add_argument('--add', action='store_true')
parser.add_argument('--list', action='store_true')
parser.add_argument('--seed', type=int)
args = parser.parse_intermixed_args()
random_bytes = os.urandom if args.seed is None else random.Random(args.seed).randbytes

pak = bytearray(open(args.file, 'rb').read()) if args.add or args.list else new_pak(args.banks)
for save in args.saves:
    save_name, size = save.rsplit(':', 1)
    add_note(pak, save_name, int(size))
if args.list:
    print(f'{args.file}: {len(pak) // BANK} banks, label {bytes(pak[:12])}')
    for _, note_name, chain in notes(pak):
        print(f'  {note_name}: {len(chain)} pages')
else:
    open(args.file, 'wb').write(pak)
