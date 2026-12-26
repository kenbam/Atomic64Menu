"""Draws attract_a_button.png: python3 attract_a_button.py"""
import math
import os
import struct
import zlib

SIZE, FINE = 28, 8      # Each pixel is the average of 8 x 8
STROKES = (((14, 7.5), (9.2, 20.5)), ((14, 7.5), (18.8, 20.5)), ((11.2, 16.4), (16.8, 16.4)))


def distance(x, y, a, b):
    """To the line from a to b."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    t = min(1, max(0, ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy)))
    return math.hypot(x - a[0] - t * dx, y - a[1] - t * dy)


def color(x, y):
    """A round button with light from above, or None."""
    edge = math.hypot(x - 14, y - 14)
    if edge > 13.5:
        return None
    if min(distance(x, y, *stroke) for stroke in STROKES) < 1.35:
        return 8, 16, 60
    light = 1.12 - 0.02 * y if edge < 11.8 else 0.62
    return 40 * light, 110 * light, 235 * light


rows = b''
for py in range(SIZE):
    rows += b'\0'
    for px in range(SIZE):
        found = [color(px + (i % FINE + 0.5) / FINE, py + (i // FINE + 0.5) / FINE) for i in range(FINE * FINE)]
        inside = [c for c in found if c]
        rows += bytes(round(min(255, sum(c[i] for c in inside) / len(inside))) if inside else 0 for i in range(3))
        rows += bytes([round(255 * len(inside) / len(found))])
with open(os.path.splitext(os.path.abspath(__file__))[0] + '.png', 'wb') as f:
    f.write(b'\x89PNG\r\n\x1a\n')
    for kind, data in ((b'IHDR', struct.pack('>IIBBBBB', SIZE, SIZE, 8, 6, 0, 0, 0)), (b'IDAT', zlib.compress(rows, 9)), (b'IEND', b'')):
        f.write(struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data)))
