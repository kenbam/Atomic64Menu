#!/usr/bin/env python3
"""What the RDP does in the frames that a build with -DRDP_TRACE wrote to the log.

    rdp_cost.py events.log [--top N] [--mark NAME]

The time is an estimate, see COSTS. "hidden" is what a later opaque command covers, also if others were blended over it before.
"""
import argparse
import re
from collections import Counter, defaultdict
from math import ceil, floor

CLOCK = 62.5e6
# Clocks for each pixel, line of a rectangle and texel word of 8 bytes. Fitted to frames measured on a console.
COSTS = {'fill': 0.25, 'copy': 0.5, 'plain': 1.1, 'blend': 3.5}
LINE, LOAD_WORD, COMMAND = 6.0, 4.0, 8.0
SIZES = {0: 0.5, 1: 1, 2: 2, 3: 4}
FORMATS = {0: 'RGBA', 1: 'YUV', 2: 'CI', 3: 'IA', 4: 'I'}
WIDTH, HEIGHT = 640, 480


def bits(word, low, high):
    return (word >> low) & ((1 << (high - low + 1)) - 1)


def signed(value, size):
    return value - (1 << size) if value >> (size - 1) else value


def length(command):
    return {0x24: 2, 0x25: 2, 8: 4, 9: 6, 10: 12, 11: 14, 12: 12, 13: 14, 14: 20, 15: 22}.get(command, 1)


def triangle_spans(w):
    """Left and right end of each line."""
    left_major = bits(w[0], 55, 55)
    yl, ym, yh = (signed(bits(w[0], a, a + 13), 14) / 4 for a in (32, 16, 0))
    xl, xh, xm = (signed(bits(w[i], 32, 63), 32) / 65536 for i in (1, 2, 3))
    dl, dh, dm = (signed(bits(w[i], 0, 31), 32) / 65536 for i in (1, 2, 3))
    for y in range(int(floor(yh)), int(ceil(yl))):
        at = y + 0.5
        if at < yh or at >= yl:
            continue
        major = xh + dh * (at - floor(yh))
        minor = xm + dm * (at - floor(yh)) if at < ym else xl + dl * (at - ym)
        yield (y, major, minor) if left_major else (y, minor, major)


class Frame:
    def __init__(self):
        self.target = None
        self.draws = []         # kind, name, pixels, clocks, area
        self.loads = defaultdict(lambda: [0, 0, 0.0])
        self.counts = defaultdict(int)
        self.drawn = 0
        self.owner = [[()] * WIDTH for _ in range(HEIGHT)]       # All draws that are seen in a pixel
        self.hidden = defaultdict(int)


class Reader:
    def __init__(self):
        self.modes = self.combine = 0
        self.clip = (0, 0, 640, 480)
        self.texture = ('', 0, 0)
        self.color = (0, 0, 2)

    def read(self, words):
        frame = Frame()
        frame.target = self.color
        i = 0
        while i < len(words):
            command = bits(words[i], 56, 61)
            size = length(command)
            w = words[i:i + size]
            i += size
            if len(w) < size:
                break
            self.run(frame, command, w)
            if command == 0x29:
                yield frame
                frame = Frame()
                frame.target = self.color

    def kind(self):
        cycle = bits(self.modes, 52, 53)
        if cycle == 3:
            return 'fill'
        if cycle == 2:
            return 'copy'
        return ('blend' if bits(self.modes, 6, 6) else 'plain') + ('2' if cycle == 1 else '')

    def draw(self, frame, spans, area, textured, shape):
        kind = self.kind()
        pixels = lines = 0
        index = len(frame.draws)
        on_screen = self.color[1] == WIDTH
        reads = kind.startswith('blend')
        see_through = bits(self.modes, 0, 0)
        for y, x0, x1 in spans:
            x0, x1 = max(self.clip[0], int(round(x0))), min(self.clip[2], int(round(x1)))
            if y < self.clip[1] or y >= self.clip[3] or x0 >= x1 or y >= HEIGHT:
                continue
            pixels += x1 - x0
            lines += 1
            if on_screen:
                x1 = min(x1, WIDTH)
                frame.drawn += x1 - x0
                row = frame.owner[y]
                if not reads and not see_through:
                    for seen, n in Counter(row[x0:x1]).items():
                        for old in seen:
                            frame.hidden[old] += n
                    row[x0:x1] = [(index,)] * (x1 - x0)
                else:
                    row[x0:x1] = [seen + (index,) for seen in row[x0:x1]]
        cost = COSTS[kind.rstrip('2')] * (2 if kind.endswith('2') else 1)
        clocks = pixels * cost * self.color[2] / 2 + lines * LINE + COMMAND
        name = shape + (' ' + self.texture[0] if textured else '')
        frame.draws.append((kind, name, pixels, clocks, area))

    def run(self, frame, command, w):
        a = w[0]
        if command == 0x2F:
            self.modes = a
        elif command == 0x2D:
            self.clip = tuple(bits(a, n, n + 11) // 4 for n in (44, 32, 12, 0))
        elif command == 0x3F:
            self.color = (bits(a, 0, 25), bits(a, 32, 41) + 1, SIZES[bits(a, 51, 52)])
            frame.target = self.color
        elif command == 0x3D:
            size = bits(a, 51, 52)
            width = bits(a, 32, 41) + 1
            self.texture = (f'{FORMATS.get(bits(a, 53, 55), "?")}{int(SIZES[size] * 8)} w{width}', bits(a, 0, 25), SIZES[size])
        elif command in (0x34, 0x33, 0x30):
            if command == 0x34:
                s0, t0, s1, t1 = (bits(a, n, n + 11) // 4 for n in (44, 32, 12, 0))
                per_line = int(ceil((s1 - s0 + 1) * self.texture[2] / 8))
                count, rows = per_line * (t1 - t0 + 1), t1 - t0 + 1
            elif command == 0x33:
                count, rows = int((bits(a, 12, 23) - bits(a, 44, 55) + 1) * self.texture[2] / 8), 1
            else:
                count, rows = (bits(a, 14, 23) - bits(a, 46, 55) + 1), 1
            load = frame.loads[('tlut' if command == 0x30 else 'load') + ' ' + self.texture[0]]
            load[0] += 1
            load[1] += count * 8
            load[2] += count * LOAD_WORD + rows * LINE + COMMAND
        elif command in (0x24, 0x25, 0x36):
            x1, y1, x0, y0 = (bits(a, n, n + 11) / 4 for n in (44, 32, 12, 0))
            if bits(self.modes, 53, 53):       # copy and fill include the last pixel
                x1, y1 = floor(x1) + 1, floor(y1) + 1
            x0, y0, x1, y1 = (int(ceil(v - 0.25)) for v in (x0, y0, x1, y1))
            self.draw(frame, ((y, x0, x1) for y in range(y0, y1)), (x0, y0, x1, y1), command != 0x36, 'rect')
        elif 8 <= command <= 15:
            spans = list(triangle_spans(w))
            area = (int(min(s[1] for s in spans)), spans[0][0], int(max(s[2] for s in spans)) + 1, spans[-1][0] + 1) if spans else (0, 0, 0, 0)
            self.draw(frame, spans, area, bool(command & 2), 'tri')
        elif command in (0x26, 0x27, 0x28):
            frame.counts[{0x26: 'sync load', 0x27: 'sync pipe', 0x28: 'sync tile'}[command]] += 1
        frame.counts['commands'] += 1


def clocks_of(frame):
    return sum(d[3] for d in frame.draws) + sum(l[2] for l in frame.loads.values())


def show(frame, mark, top):
    total = clocks_of(frame)
    different = sum(WIDTH - row.count(()) for row in frame.owner)
    print(f'\n{mark}: {total / CLOCK * 1000:.1f} ms estimated, {frame.drawn} pixels = {frame.drawn / WIDTH / HEIGHT:.2f} screens, {different} different')
    print('  ' + ', '.join(f'{n} {name}' for name, n in sorted(frame.counts.items())))
    groups = defaultdict(lambda: [0, 0, 0.0, 0])
    for index, (kind, name, pixels, clocks, _) in enumerate(frame.draws):
        group = groups[(kind, name)]
        group[0] += 1
        group[1] += pixels
        group[2] += clocks
        group[3] += frame.hidden[index]
    for (kind, name), (n, pixels, clocks, hidden) in sorted(groups.items(), key=lambda g: -g[1][2]):
        print(f'  {clocks / CLOCK * 1000:5.2f} ms {kind:7}{name:20}{n:5} x {pixels:7} pixels, {hidden:6} hidden')
    for name, (n, size, clocks) in sorted(frame.loads.items(), key=lambda g: -g[1][2]):
        print(f'  {clocks / CLOCK * 1000:5.2f} ms {name:27}{n:5} x {size:7} bytes')
    for index, (kind, name, pixels, clocks, area) in sorted(enumerate(frame.draws), key=lambda d: -d[1][3])[:top]:
        print(f'    #{index:4} {clocks / CLOCK * 1000:5.2f} ms {kind:7}{name:20}{area} {pixels} pixels, {frame.hidden[index]} hidden')


def read_log(path):
    """Mark and commands of each frame in the log. The line of a mark comes after its frames."""
    frames, words = [], None
    for line in open(path, encoding='utf-8', errors='replace'):
        found = re.search(r'RDPTRACE (begin (\d+)|end|[0-9a-f]+)', line)
        if not found:
            if line.startswith('SEG '):
                yield from ((line.split()[1], frame) for frame in frames)
                frames = []
            continue
        if found.group(2):
            words, count = [], int(found.group(2))
        elif found.group(1) == 'end':
            if words is not None and len(words) >= count:
                frames.append(words[:count])
            words = None
        elif words is not None:
            text = found.group(1)
            words += [int(text[i:i + 16], 16) for i in range(0, len(text), 16)]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('log')
    parser.add_argument('--top', type=int, default=0, help='the most expensive commands of a frame')
    parser.add_argument('--mark', help='only frames after this mark')
    parser.add_argument('--all', action='store_true', help='every frame, not only the longest one after each mark')
    options = parser.parse_args()
    longest = {}
    reader = Reader()
    for mark, words in read_log(options.log):
        for frame in reader.read(words):
            if (options.mark and mark != options.mark) or not frame.draws:
                continue
            if options.all:
                show(frame, mark, options.top)
            elif mark not in longest or clocks_of(frame) > clocks_of(longest[mark]):
                longest[mark] = frame
    for mark, frame in longest.items():
        show(frame, mark, options.top)


if __name__ == '__main__':
    main()
