#!/usr/bin/env python3
"""check_flashing.py FOLDER... [--fields N]: looks for flashing that can cause seizures.

FOLDER has the .ppm pictures of one "record NAME 1" of the emulator, in the order of their names. Use a script in
flashing/ or your own: at least 10 seconds, and a hard, fast beat for everything that moves with the music.

A flash is a change to clearly lighter and back, or to clearly darker and back, as in WCAG 2.3.1: 10 % of the brightness of white,
while the darker one is below 80 %. A change to saturated red and back counts too. It fails if a quarter of the screen
flashes more than three times in one second. Places count together even if they don't flash at the same moment.
"""
import argparse
import functools
import glob
import sys

COLUMNS, ROWS, SAMPLES = 32, 24, 10     # Places on the screen, and pixels per place in each direction. With fewer, a thin line that moves flickers
BRIGHTER, DARK_ENOUGH = 0.1, 0.8
RED_SHARE, REDDER = 0.8, 20
FLASHES_MAX, AREA_MAX = 3, 0.25
LINEAR = [(v / 255 / 12.92) if v <= 10 else ((v / 255 + 0.055) / 1.055) ** 2.4 for v in range(256)]


class Swing:
    """Counts how often one value goes up and down by at least a step."""
    def __init__(self, step, is_flash):
        self.step, self.is_flash = step, is_flash
        self.low = self.high = None
        self.direction = 0
        self.times = []         # Of each change. Two are one flash.

    def add(self, value, time):
        if self.low is None:
            self.low = self.high = value
        if self.direction <= 0 and value >= self.low + self.step and self.is_flash(self.low, value):
            self.times.append(time)
            self.direction, self.high = 1, value
        elif self.direction >= 0 and value <= self.high - self.step and self.is_flash(value, self.high):
            self.times.append(time)
            self.direction, self.low = -1, value
        self.low = min(self.low, value) if self.direction <= 0 else value
        self.high = max(self.high, value) if self.direction >= 0 else value


@functools.lru_cache(maxsize=4)     # The same picture often comes again
def get_places(data):
    """Returns (brightness, red) for each place on the screen."""
    kind, width, height, _ = data[:32].split()[:4]
    if kind != b'P6':
        sys.exit('A picture is not from the emulator.')
    width, height = int(width), int(height)
    start = len(data) - width * height * 3
    places = []
    for row in range(ROWS):
        for column in range(COLUMNS):
            light = red = 0
            for i in range(SAMPLES * SAMPLES):
                x = (column * SAMPLES + i % SAMPLES) * width // (COLUMNS * SAMPLES)
                y = (row * SAMPLES + i // SAMPLES) * height // (ROWS * SAMPLES)
                at = start + (y * width + x) * 3
                r, g, b = LINEAR[data[at]], LINEAR[data[at + 1]], LINEAR[data[at + 2]]
                light += 0.2126 * r + 0.7152 * g + 0.0722 * b
                if r > 0 and r / (r + g + b) >= RED_SHARE:
                    red += max(0, r - g - b) * 320
            places.append((light / SAMPLES ** 2, red / SAMPLES ** 2))
    return places


def find_worst(paths, seconds):
    """Returns (share of the screen, second) for the second in which most places flash too often."""
    light = [Swing(BRIGHTER, lambda dark, bright: dark < DARK_ENOUGH) for _ in range(COLUMNS * ROWS)]
    red = [Swing(REDDER, lambda less, more: True) for _ in range(COLUMNS * ROWS)]
    before = None
    for i, path in enumerate(paths):
        with open(path, 'rb') as f:
            places = get_places(f.read())
        if places is before:
            continue
        before = places
        for place, (brightness, redness) in enumerate(places):
            light[place].add(brightness, i * seconds)
            red[place].add(redness, i * seconds)
    worst = (0, 0)
    for swings in (light, red):
        counts = [0] * len(paths)       # Places that flash too often in the second that begins with this picture
        for swing in swings:
            for i in {i for first, last in zip(swing.times, swing.times[FLASHES_MAX * 2:])
                      for i in range(max(0, int((last - 1) / seconds) + 1), round(first / seconds) + 1)}:
                counts[i] += 1
        count = max(counts)
        worst = max(worst, (count / len(swings), -counts.index(count)))
    return worst[0], -worst[1] * seconds


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folders', nargs='+')
    parser.add_argument('--fields', type=int, default=1, help='how many fields apart the pictures are, as after "record NAME"')
    args = parser.parse_args()
    failed = False
    for folder in args.folders:
        paths = sorted(glob.glob(f'{folder}/*-[0-9]*.ppm'))
        seconds = args.fields * 1001 / 60000
        if len(paths) * seconds < 10:
            sys.exit(f'{folder} has {len(paths) * seconds:.1f} seconds. 10 are needed.')
        share, time = find_worst(paths, seconds)
        bad = share >= AREA_MAX
        failed |= bad
        print(f'{"FLASHES" if bad else "ok"} {folder}: {share:.0%} of the screen flashes more than {FLASHES_MAX} times in one second, the most at {time:.1f} s')
    sys.exit(failed)


if __name__ == '__main__':
    main()
