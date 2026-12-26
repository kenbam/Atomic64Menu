#!/usr/bin/env python3
"""make_previews.py LIBRARY_TEST_DIR OUT_DIR

Turns the clips of tools/emulator/library_test.py --clips into menu/previews/<first digit>/<check code>.clip, which the
menu plays on the page of a game. Uses the clip with the most movement of each game. Needs numpy.

A file has a header of 512 bytes ("CLP1", then width, height, frame count and frames per second, 16 bit each) and one block
per frame: 256 colors in RGBA5551, then the pixels, filled up to a multiple of 512 bytes. All numbers are big endian.
"""
import concurrent.futures
import gzip
import json
import os
import struct
import sys

import numpy as np

SOURCE = (120, 160)
CROP = 4                    # Many games leave the edge of the picture black
WIDTH, HEIGHT = 144, 108    # The size of the box art panel in the menu, a multiple of 8 wide
FPS = 15
BLOCK = (512 + WIDTH * HEIGHT + 511) // 512 * 512


def resize(frames):
    """Bilinear, on a float array (frame, y, x, color)."""
    for axis, size in ((1, HEIGHT), (2, WIDTH)):
        old = frames.shape[axis]
        position = np.clip((np.arange(size) + 0.5) * old / size - 0.5, 0, old - 1)
        low = position.astype(int)
        high = np.minimum(low + 1, old - 1)
        weight = (position - low).reshape([-1 if i == axis else 1 for i in range(4)])
        frames = frames.take(low, axis) * (1 - weight) + frames.take(high, axis) * weight
    return frames


def palette(colors, counts):
    """Median cut. Returns the palette index of each color, and the palette."""
    boxes = [np.arange(len(colors))]
    spread = [np.ptp(colors, axis=0).max() if len(colors) > 1 else 0]
    while len(boxes) < 256 and max(spread) > 0:
        i = int(np.argmax([s * np.sqrt(counts[b].sum()) for s, b in zip(spread, boxes)]))
        box = boxes.pop(i)
        spread.pop(i)
        channel = np.ptp(colors[box], axis=0).argmax()
        box = box[np.argsort(colors[box, channel], kind='stable')]
        total = np.cumsum(counts[box])
        cut = min(max(int(np.searchsorted(total, total[-1] / 2)), 1), len(box) - 1)
        for part in (box[:cut], box[cut:]):
            boxes.append(part)
            spread.append(np.ptp(colors[part], axis=0).max() if len(part) > 1 else 0)
    index, table = np.zeros(len(colors), np.uint8), np.zeros((256, 3))
    for i, box in enumerate(boxes):
        index[box] = i
        table[i] = np.average(colors[box], axis=0, weights=counts[box])
    return index, table


def encode(frame):
    rgb = np.clip(np.rint(frame * 31 / 255), 0, 31).astype(np.uint16)
    packed = (rgb[..., 0] << 10 | rgb[..., 1] << 5 | rgb[..., 2]).ravel()
    values, inverse, counts = np.unique(packed, return_inverse=True, return_counts=True)
    colors = np.stack([values >> 10, values >> 5 & 31, values & 31], axis=1).astype(float)
    index, table = palette(colors, counts)
    table = np.rint(table).astype(np.uint16)
    data = (table[:, 0] << 11 | table[:, 1] << 6 | table[:, 2] << 1 | 1).astype('>u2').tobytes() + index[inverse].tobytes()
    return data.ljust(BLOCK, b'\0')


def read(path):
    try:
        with gzip.open(path) as f:
            frames = np.frombuffer(f.read(), np.uint8).reshape(-1, *SOURCE, 3)
    except (OSError, ValueError, EOFError):
        return None, 0
    # A picture that is all one color, or that never moves, says nothing about the game.
    small = frames[:, ::4, ::4].astype(int)
    if len(frames) < 2 or (small.reshape(len(frames), -1).std(axis=1) < 6).mean() > 0.3:
        return None, 0
    return frames, (np.abs(np.diff(small, axis=0)).mean(axis=(1, 2, 3)) > 0.5).mean() + np.abs(np.diff(small, axis=0)).mean() / 100


def convert(folder, name, code, out):
    clips = [read(os.path.join(folder, 'clips', f'{name}-{kind}.rgb.gz')) for kind in ('demo', 'game')]
    frames, score = max(clips, key=lambda clip: clip[1])
    if score < 0.2:
        return f'nothing to show: {name}'
    frames = resize(frames[:, CROP:-CROP, CROP:-CROP].astype(np.float32))
    path = os.path.join(out, 'menu', 'previews', code[0], code + '.clip')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(struct.pack('>4s4H', b'CLP1', WIDTH, HEIGHT, len(frames), FPS).ljust(512, b'\0'))
        for frame in frames:
            f.write(encode(frame))
    return path


def check_code(path):
    with open(path, 'rb') as f:
        data = bytearray(f.read(0x18))
    if data[:4] == b'\x37\x80\x40\x12':
        data[0::2], data[1::2] = data[1::2], data[0::2]
    elif data[:4] == b'\x40\x12\x37\x80':
        data[0::4], data[1::4], data[2::4], data[3::4] = data[3::4], data[2::4], data[1::4], data[0::4]
    return data[0x10:0x18].hex().upper()


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    jobs = {}
    with open(os.path.join(sys.argv[1], 'results.jsonl')) as f:
        for result in map(json.loads, f):
            if result['ok']:
                jobs.setdefault(check_code(result['rom']), result['name'])
    with concurrent.futures.ProcessPoolExecutor() as pool:
        for line in pool.map(convert, *zip(*((sys.argv[1], name, code, sys.argv[2]) for code, name in jobs.items()))):
            print(line, flush=True)


if __name__ == '__main__':
    main()
