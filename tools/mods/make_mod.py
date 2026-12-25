#!/usr/bin/env python3
"""make_mod.py ORIGINAL PATCHED "Name of the mod" MENU_FOLDER

Compares two ROMs and writes the difference to MENU_FOLDER/mods/<check code>/<name>.ips,
where the menu finds it for that exact ROM. Apply the mod's own patch on the PC first.
"""
import os
import sys

MAX_SIZE = 64 * 1024 * 1024 - 128 * 1024
BLOCK = 4096


def read_rom(path):
    """Returns the ROM in big-endian order, whatever its extension says."""
    with open(path, 'rb') as f:
        data = bytearray(f.read())
    if data[:4] == b'\x37\x80\x40\x12':
        data[0::2], data[1::2] = data[1::2], data[0::2]
    elif data[:4] == b'\x40\x12\x37\x80':
        data[0::4], data[1::4], data[2::4], data[3::4] = data[3::4], data[2::4], data[1::4], data[0::4]
    if data[:1] != b'\x80':
        sys.exit(f'{path} is not an N64 ROM')
    return bytes(data)


def changes(old, new):
    """Yields (offset, bytes) for each changed part. Parts less than 8 bytes apart are joined."""
    old = old.ljust(len(new), b'\xff')
    start = end = None
    for block in range(0, len(new), BLOCK):
        if old[block:block + BLOCK] == new[block:block + BLOCK]:
            continue
        for i in range(block, min(block + BLOCK, len(new))):
            if old[i] == new[i]:
                continue
            if start is not None and (i - end >= 8 or i - start >= 0xFFFF):
                yield start, new[start:end]
                start = None
            if start is None:
                start = i
            end = i + 1
    if start is not None:
        yield start, new[start:end]


def make_ips(old, new):
    out = bytearray(b'IPS32')
    # The cartridge memory after the original holds old data, so an added part is written completely.
    added = max(0, len(new) - len(old))
    for offset, data in changes(old, new[:len(new) - added]):
        if offset == 0x45454F46:    # Reads as the end of the file
            offset, data = offset - 1, new[offset - 1:offset] + data
        if len(data) > 8 and data == data[:1] * len(data):
            out += offset.to_bytes(4, 'big') + b'\0\0' + len(data).to_bytes(2, 'big') + data[:1]
        else:
            out += offset.to_bytes(4, 'big') + len(data).to_bytes(2, 'big') + data
    for offset in range(len(old), len(new), 0x8000):
        data = new[offset:offset + 0x8000]
        if data == data[:1] * len(data):
            out += offset.to_bytes(4, 'big') + b'\0\0' + len(data).to_bytes(2, 'big') + data[:1]
        else:
            out += offset.to_bytes(4, 'big') + len(data).to_bytes(2, 'big') + data
    return bytes(out + b'EEOF')


def apply_ips(old, patch, size):
    """Applies a mod the way the menu does."""
    out = bytearray(old.ljust(size, b'\xaa'))
    p = 5
    while patch[p:p + 4] != b'EEOF':
        offset, length = int.from_bytes(patch[p:p + 4], 'big'), int.from_bytes(patch[p + 4:p + 6], 'big')
        p += 6
        if length:
            out[offset:offset + length] = patch[p:p + length]
            p += length
        else:
            length = int.from_bytes(patch[p:p + 2], 'big')
            out[offset:offset + length] = patch[p + 2:p + 3] * length
            p += 3
    return bytes(out[:size])


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    old, new, name = read_rom(sys.argv[1]), read_rom(sys.argv[2]), sys.argv[3]
    if len(new) > MAX_SIZE:
        sys.exit('The patched ROM is too large. Copy it to the card as a ROM of its own.')
    if len(name.encode()) > 95 or any(c in '<>:"/\\|?*' for c in name):
        sys.exit('The name is too long or has characters that a file name cannot have.')
    if old[0x40:0x1000] != new[0x40:0x1000]:
        print('Warning: the boot code differs. The game may need its CIC type set in the menu.')
    if len(new) < len(old):
        new += old[len(new):]
    patch = make_ips(old, new)
    if apply_ips(old, patch, len(new)) != new:
        sys.exit('The mod does not give the patched ROM. Nothing was written.')
    folder = os.path.join(sys.argv[4], 'mods', old[0x10:0x18].hex().upper())
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, name + '.ips')
    with open(path, 'wb') as f:
        f.write(patch)
    print(f'{path}: {len(patch)} bytes')


if __name__ == '__main__':
    main()
