#!/usr/bin/env python3
"""make_cover_pack.py CARD [OVERLAY...]

Writes CARD/menu/covers.pack with a cover for every ROM and disk on the card, for the grid view.
Run it again after adding games or box art. Files in an OVERLAY folder win over those on the card.
A ROM can have its own cover in menu/metadata/rom/<CHECK CODE>. Disks have no such code: by-path.json in an OVERLAY or in
menu/metadata names their images, as {"path of the disk": "path of the image"}.
With -o FILE the pack goes to FILE, and the card is only read.
"""
import argparse
import contextlib
import json
import os
import struct
import sys
import unicodedata
import zlib

WIDTH, HEIGHT = 138, 106    # Same as in cover_pack.h
CLUSTER = 32768
MAGIC = b'CVP1'
GAMES = ('.z64', '.n64', '.v64', '.rom', '.ndd', '.d64')
SKIP = ('menu', 'system volume information', '$recycle.bin')


def read_nimg(path):
    with open(path, 'rb') as f:
        data = f.read()
    magic, width, height, size = struct.unpack('>4I', data[:16])
    if magic not in (0x4E494D47, 0x42584154) or size < width * height * 2 or len(data) < 16 + size:
        raise ValueError('not a native image')
    stride = size // height
    rows = []
    for y in range(height):
        line = struct.unpack_from(f'>{width}H', data, 16 + y * stride)
        rows.append([((p >> 11 & 31) * 255 // 31, (p >> 6 & 31) * 255 // 31, (p >> 1 & 31) * 255 // 31) for p in line])
    return rows


# What reading a damaged picture can raise
DAMAGED = (OSError, ValueError, LookupError, ArithmeticError, MemoryError, struct.error, zlib.error)


def read_png(path):
    with open(path, 'rb') as f:
        data = f.read()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('not a PNG')
    p, idat, palette, width, height = 8, b'', b'', 0, 0
    while p < len(data):
        size, kind = struct.unpack('>I4s', data[p:p + 8])
        body = data[p + 8:p + 8 + size]
        p += size + 12
        if kind == b'IHDR':
            width, height, depth, color, _, _, interlace = struct.unpack('>IIBBBBB', body)
        elif kind == b'PLTE':
            palette = body
        elif kind == b'IDAT':
            idat += body
    if not width or not height:
        raise ValueError('damaged')
    if depth != 8 or interlace:
        raise ValueError('only 8 bit PNGs without interlacing')
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color]
    stride = width * channels
    raw = zlib.decompressobj().decompress(idat, height * (stride + 1))
    if len(raw) < height * (stride + 1):
        raise ValueError('damaged')
    previous, rows, alpha = bytearray(stride), [], []
    for y in range(height):
        start = y * (stride + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride if kind else 0):
            a = line[i - channels] if i >= channels else 0
            b = previous[i]
            c = previous[i - channels] if i >= channels else 0
            if kind == 1:
                line[i] = (line[i] + a) & 255
            elif kind == 2:
                line[i] = (line[i] + b) & 255
            elif kind == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            else:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        previous = line
        if color == 3:
            rows.append([tuple(palette[v * 3:v * 3 + 3]) for v in line])
        elif channels <= 2:
            rows.append([(v, v, v) for v in line[::channels]])
        else:
            rows.append([tuple(line[i:i + 3]) for i in range(0, stride, channels)])
            if channels == 4:
                alpha.append(line[3::4])
    return without_border(rows, alpha) if alpha else rows


def without_border(rows, alpha):
    """Pictures of another shape often have a transparent border."""
    lines = [y for y, line in enumerate(alpha) if any(line)]
    columns = [x for x in range(len(rows[0])) if any(line[x] for line in alpha)]
    if not lines or not columns:
        raise ValueError('nothing to see')
    return [row[columns[0]:columns[-1] + 1] for row in rows[lines[0]:lines[-1] + 1]]


def weights(source, target):
    """For each target pixel the source pixels it covers, and how much of each."""
    result = []
    for i in range(target):
        start, end = i * source / target, (i + 1) * source / target
        if end - start < 1:     # Enlarging
            start = (start + end) / 2 - 0.5
            end = start + 1
        parts = []
        for j in range(int(start // 1), int(-(-end // 1))):
            share = min(end, j + 1) - max(start, j)
            if share > 1e-6:
                parts.append((min(max(j, 0), source - 1), share / (end - start)))
        result.append(parts)
    return result


def resize(rows, width, height):
    columns = weights(len(rows[0]), width)
    narrow = [[tuple(sum(row[j][c] * w for j, w in parts) for c in range(3)) for parts in columns] for row in rows]
    return [[tuple(sum(narrow[j][x][c] * w for j, w in parts) for c in range(3)) for x in range(width)]
            for parts in weights(len(rows), height)]


DITHER = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))


def encode(rows):
    scale = min(WIDTH / len(rows[0]), HEIGHT / len(rows))
    width, height = max(1, round(len(rows[0]) * scale)), max(1, round(len(rows) * scale))
    width -= width % 4      # Whole 8 bytes per line, as the console needs it
    out = bytearray()
    for y, row in enumerate(resize(rows, width, height)):
        for x, pixel in enumerate(row):
            r, g, b = (min(31, int(v * 31 / 255 + (DITHER[y & 3][x & 3] + 0.5) / 16)) for v in pixel)
            out += struct.pack('>H', r << 11 | g << 6 | b << 1 | 1)
    return width, height, bytes(out)


def read_header(path):
    """Returns game code, title and check code of a ROM in any byte order."""
    with open(path, 'rb') as f:
        header = bytearray(f.read(64).ljust(64, b'\0'))
    if header[:4] == b'\x37\x80\x40\x12':
        header[0::2], header[1::2] = header[1::2], header[0::2]
    elif header[:4] == b'\x40\x12\x37\x80':
        header[0::4], header[1::4], header[2::4], header[3::4] = header[3::4], header[2::4], header[1::4], header[0::4]
    title = header[0x20:0x34].split(b'\0')[0].decode('latin1')
    return header[0x3B:0x3F].decode('latin1'), title, header[0x10:0x18].hex().upper()


class Card:
    def __init__(self, roots):
        self.roots = roots      # The first one wins
        self.images = {}
        self.by_path = {}
        for root in reversed(roots):
            for name in ('menu/metadata/by-path.json', 'by-path.json'):
                if os.path.exists(os.path.join(root, name)):
                    try:
                        with open(os.path.join(root, name), encoding='utf8') as f:
                            self.by_path.update({key(path): str(image) for path, image in json.load(f).items()})
                    except (OSError, ValueError, AttributeError) as error:
                        print(f'Left out {os.path.join(root, name)}: {error}', file=sys.stderr)

    def find(self, relative):
        for root in self.roots:
            path = os.path.join(root, relative)
            if os.path.exists(path):
                return path
        return None

    def directory(self, code, title):
        """The menu's search order, see boxart.c."""
        if code[1:3] == 'ED':
            title = ''.join('_' if c in '/\\' or c < ' ' else c for c in title).rstrip()
            return f'menu/metadata/homebrew/{title}' if title else None
        if not code[:3].isalnum():
            return None
        for base in ('menu/metadata', 'menu/boxart'):
            parent = f'{base}/{code[0]}/{code[1]}/{code[2]}'
            if self.find(parent):
                for region in dict.fromkeys((code[3], 'E', 'P', 'J', 'U', 'A')):
                    if region.isalnum() and self.find(f'{parent}/{region}'):
                        return f'{parent}/{region}'
                return parent
        return None

    def cover(self, path, relative):
        """Returns the image for a game as (width, height, pixels), or None."""
        named = self.by_path.get(key(relative))
        if named:
            return self.load(named)
        if path.lower().endswith(('.ndd', '.d64')):
            return None
        code, title, check_code = read_header(path)
        # The folder of one exact ROM can have only texts.
        for directory in ('menu/metadata/rom/' + check_code, self.directory(code, title)):
            image = directory and (self.load(f'{directory}/boxart_front.png.nimg') or self.load(f'{directory}/boxart_front.png'))
            if image:
                return image
        return None

    def load(self, relative):
        image = self.find(relative)
        if image and image not in self.images:
            try:
                self.images[image] = encode((read_nimg if image.endswith('.nimg') else read_png)(image))
            except DAMAGED as e:
                print(f'{image}: {e if str(e) else "damaged"}', file=sys.stderr)
                self.images[image] = None
        return self.images.get(image)


def name_on_card(relative):
    """macOS shows the letters and accents of a name as separate characters. On the card they are one."""
    name = relative.replace(os.sep, '/')
    return unicodedata.normalize('NFC', name) if sys.platform == 'darwin' else name


def key(relative):
    value = 0xCBF29CE484222325
    for byte in name_on_card(relative).encode():
        byte += 32 if 65 <= byte <= 90 else 0
        value = (value ^ byte) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return value


def has_readable_name(relative):
    """The menu needs UTF-8. On Linux a name can have any bytes."""
    try:
        return bool(relative.encode())
    except UnicodeEncodeError:
        return False


def walk_games(root):
    """The paths of all ROMs and disks, from the root of the card."""
    for folder, folders, files in os.walk(root):
        folders[:] = sorted(f for f in folders if f.lower() not in SKIP and not f.startswith('.'))
        for name in sorted(files):
            if name.lower().endswith(GAMES) and not name.startswith('.'):
                yield os.path.relpath(os.path.join(folder, name), root)


def find_covers(card, root):
    """Returns the cover for each key, and the games without one."""
    found, missing = {}, []
    for relative in walk_games(root):
        path, cover = os.path.join(root, relative), None
        with contextlib.suppress(OSError):
            cover = card.cover(path, relative) if has_readable_name(relative) else None
        if cover:
            found[key(relative)] = cover
        else:
            missing.append(path)
    return found, missing


def write_pack(found):
    """Returns the file. Games with the same cover share its pixels."""
    offsets, pixels, position = {}, bytearray(), 8 + 16 * len(found)
    index = bytearray(MAGIC + struct.pack('>I', len(found)))
    start = position + -position % 512
    for value in sorted(found):
        width, height, data = found[value]
        if data not in offsets:
            # Inside one cluster of the card, so that it takes one read.
            left = -(start + len(pixels)) % CLUSTER
            pixels += bytes(left if left < len(data) else 0)
            offsets[data] = start + len(pixels)
            pixels += data + bytes(-len(data) % 512)
        index += struct.pack('>QIHH', value, offsets[data], width, height)
    return bytes(index.ljust(start, b'\0') + pixels)


def read_pack(data):
    """The opposite of write_pack()."""
    if data[:4] != MAGIC:
        return {}
    found = {}
    for value, offset, width, height in struct.iter_unpack('>QIHH', data[8:8 + 16 * struct.unpack_from('>I', data, 4)[0]]):
        pixels = data[offset:offset + width * height * 2]
        if len(pixels) == width * height * 2:
            found[value] = width, height, pixels
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('card')
    parser.add_argument('overlay', nargs='*')
    parser.add_argument('-o', '--output')
    arguments = parser.parse_args()
    sys.stdout.reconfigure(errors='replace')

    found, missing = find_covers(Card(arguments.overlay + [arguments.card]), arguments.card)
    data = write_pack(found)
    output = arguments.output or os.path.join(arguments.card, 'menu', 'covers.pack')
    with open(output + '.tmp', 'wb') as f:
        f.write(data)
    os.replace(output + '.tmp', output)
    print(f'{output}: {len(found)} games, {len({pixels for _, _, pixels in found.values()})} covers, {len(data)} bytes')
    for path in missing:
        print('no cover:', path)


if __name__ == '__main__':
    main()
