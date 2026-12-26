"""Makes shell.png and parts.png for Atomic. Needs numpy, and ImageMagick for the writing on the board.
The build uses the pictures, not this.

shell.png is a see-through console with its circuit board: 0 is black, 150 the color of the plastic, 255 white.
It has half of the lines, because thinner ones flicker on an interlaced screen."""
import struct
import subprocess
import sys
import zlib

import numpy as np

W, H = 640, 480
rng = np.random.default_rng(64)
Y, X = np.mgrid[0:H, 0:W].astype(np.float32)
FONT = sys.path[0] + "/BarlowSemiCondensed-SemiBold.ttf"


def save(name, channels):
    """Gray, or gray with alpha"""
    pixels = np.stack([np.clip(c, 0, 255).astype(np.uint8) for c in channels], -1)
    rows = b"".join(b"\0" + row.tobytes() for row in pixels)
    size = struct.pack(">IIBBBBB", pixels.shape[1], pixels.shape[0], 8, 4 if len(channels) == 2 else 0, 0, 0, 0)
    with open(f"{sys.argv[1]}/{name}.png", "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        for kind, data in (b"IHDR", size), (b"IDAT", zlib.compress(rows, 9)), (b"IEND", b""):
            f.write(struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data)))


def mask(distance, soft=1.2):
    return np.clip(0.5 - distance / soft, 0, 1)


def box(x0, y0, x1, y1, r, x=X, y=Y):
    """Distance to a rounded rectangle, negative inside"""
    qx = np.abs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r
    qy = np.abs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r


def blur(a, times):
    for _ in range(times):
        p = np.pad(a, 1, mode="edge")
        a = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:] + 4 * p[1:-1, 1:-1]) / 8
    return a


class Board:
    def __init__(self):
        self.a = np.full((H, W), 62, np.float32) + blur(rng.normal(0, 16, (H, W)).astype(np.float32), 6)

    def put(self, k, value):
        self.a += (value - self.a) * k

    def rect(self, x0, y0, x1, y1, value, r=1.0):
        self.put(mask(box(x0, y0, x1, y1, r)), value)

    def line(self, points, width, value):
        k = np.zeros((H, W), np.float32)
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            dx, dy = x1 - x0, y1 - y0
            t = np.clip(((X - x0) * dx + (Y - y0) * dy) / max(1e-3, dx * dx + dy * dy), 0, 1)
            k = np.maximum(k, mask(np.hypot(X - x0 - t * dx, Y - y0 - t * dy) - width / 2))
        self.put(k, value)

    def bus(self, points, count, gap=6, width=2.2, value=112):
        """Parallel lines with corners of 45 degrees, and a hole at each end"""
        for i in range(count):
            o = (i - (count - 1) / 2) * gap
            path = []
            for j, (x, y) in enumerate(points):
                if j == 0 or j == len(points) - 1:
                    a, b = (points[0], points[1]) if j == 0 else (points[-2], points[-1])
                    d = np.hypot(b[0] - a[0], b[1] - a[1])
                    path.append((x - (b[1] - a[1]) / d * o, y + (b[0] - a[0]) / d * o))
                else:
                    (px, py), (nx, ny) = points[j - 1], points[j + 1]
                    a1, a2 = np.arctan2(y - py, x - px), np.arctan2(ny - y, nx - x)
                    half = (a2 - a1 + np.pi) % (2 * np.pi) - np.pi
                    r = o / np.cos(half / 2)
                    path.append((x - np.sin(a1 + half / 2) * r, y + np.cos(a1 + half / 2) * r))
            self.line(path, width, value)
            for x, y in (path[0], path[-1]):
                self.hole(x, y)

    def hole(self, x, y, r=3.6):
        d = np.hypot(X - x, Y - y)
        self.put(mask(d - r), 156)
        self.put(mask(d - r * 0.42), 18)

    def text(self, x, y, size, words, value, turn=0):
        raw = subprocess.run(["convert", "-background", "black", "-fill", "white", "-font", FONT, "-pointsize", str(size),
                              "label:" + words, "-rotate", str(turn), "-depth", "8", "pgm:-"], capture_output=True, check=True).stdout
        _, dims, _, pixels = raw.split(b"\n", 3)
        w, h = map(int, dims.split())
        k = np.zeros((H, W), np.float32)
        part = np.frombuffer(pixels, np.uint8).reshape(h, w)[:H - y, :W - x]
        k[y:y + part.shape[0], x:x + part.shape[1]] = part / 255
        self.put(k, value)

    def chip(self, x, y, w, h, words, pitch=9, sides="lrtb"):
        for i in range(int((w - 10) // pitch)):
            px = x + 7 + i * pitch
            for side, py in (("t", y - 8), ("b", y + h - 1)):
                if side in sides:
                    self.rect(px, py, px + 4.6, py + 9, 158)
        for i in range(int((h - 10) // pitch)):
            py = y + 7 + i * pitch
            for side, px in (("l", x - 8), ("r", x + w - 1)):
                if side in sides:
                    self.rect(px, py, px + 9, py + 4.6, 158)
        self.rect(x, y, x + w, y + h, 26, 3)
        self.put(mask(np.abs(box(x + 3, y + 3, x + w - 3, y + h - 3, 2)) - 1.0) * 0.6, 62)
        self.put(mask(np.hypot(X - x - 12, Y - y - 12) - 4), 58)
        for i, line in enumerate(words):
            self.text(int(x + 10), int(y + h / 2 - 12 + i * 17), 17 if i == 0 else 14, line, 104 if i == 0 else 78)

    def can(self, x, y, r=13):
        """An electrolytic capacitor from above"""
        d = np.hypot(X - x, Y - y)
        self.put(mask(d - r - 2), 24)
        self.put(mask(d - r), 128)
        self.put(mask(np.abs(d - r + 2) - 1), 178)
        self.put(mask(np.abs(X - x) - 1.2) * mask(d - r + 5), 74)
        self.put(mask(np.abs(Y - y) - 1.2) * mask(d - r + 5), 74)
        self.put(mask(d - r) * mask(X - x + r * 0.45), 40)

    def part(self, x, y, upright=False):
        """A resistor with its two ends"""
        w, h = (7, 14) if upright else (14, 7)
        self.rect(x, y, x + w, y + h, 160)
        if upright:
            self.rect(x, y + 3.5, x + w, y + h - 3.5, 30, 0)
        else:
            self.rect(x + 3.5, y, x + w - 3.5, y + h, 30, 0)


def board():
    b = Board()
    # Between the parts, so that lines go from one to the next
    b.bus([(20, 8), (20, 96), (52, 128), (52, 210)], 5)
    b.bus([(180, 150), (232, 150), (262, 120), (262, 20), (330, 20)], 6)
    b.bus([(8, 250), (8, 330), (40, 362), (120, 362)], 4)
    b.bus([(300, 210), (340, 210), (372, 178), (372, 70), (408, 34), (630, 34)], 5)
    b.bus([(412, 60), (412, 330), (440, 358), (560, 358)], 4, 6)
    b.bus([(290, 300), (296, 300), (296, 420)], 3)
    b.bus([(628, 50), (628, 200), (606, 222), (606, 340)], 4, 6)
    b.bus([(240, 330), (260, 350), (330, 350), (352, 328), (352, 250), (430, 250)], 5)
    b.bus([(440, 252), (600, 252)], 3, 7)
    b.bus([(70, 14), (230, 14)], 4, 6)
    b.bus([(80, 40), (180, 40), (200, 60), (200, 84)], 3)
    b.bus([(330, 40), (330, 100), (310, 120), (310, 180)], 4)
    b.bus([(425, 70), (425, 90), (450, 115), (450, 150)], 3)
    b.bus([(590, 70), (590, 180)], 3)
    b.chip(72, 92, 104, 104, ["CPU-NUS A", "NEC 1996"])
    b.chip(88, 236, 128, 104, ["RCP-NUS", "SGI 1995"], 8)
    b.chip(472, 92, 92, 92, ["TMEM", "4 KB"], 8)
    b.chip(464, 286, 116, 44, ["RDRAM18-NUS"], 9, "tb")
    b.chip(330, 384, 110, 30, ["PIF-NUS"], 9, "t")
    for x, y in ((240, 206), (276, 228), (36, 392), (440, 206), (596, 398), (248, 386), (604, 60)):
        b.can(x, y)
    for x, y, upright in ((60, 214, 0), (82, 214, 0), (104, 214, 0), (228, 260, 1), (228, 282, 1), (244, 282, 1), (436, 376, 0), (458, 376, 0),
                          (480, 376, 0), (580, 206, 0), (580, 220, 0), (428, 180, 1), (270, 60, 1), (286, 60, 1), (150, 214, 0), (556, 62, 0),
                          (534, 62, 0), (150, 62, 0), (128, 62, 0), (106, 62, 0), (140, 376, 0), (162, 376, 0), (396, 230, 1), (396, 270, 1)):
        b.part(x, y, upright)
    b.text(204, 180, 15, "NUS-CPU-04", 150)
    b.text(60, 356, 15, "MADE IN JAPAN", 140)
    b.text(500, 204, 13, "U9", 150)
    b.text(520, 340, 13, "U4  U5", 140)
    for _ in range(46):
        x, y = rng.integers(6, W - 6), rng.integers(6, 396)
        if 40 < b.a[y, x] < 86:
            b.hole(x, y)
    # Under the names of the buttons there is only the metal shield.
    low = mask(-(Y - 404), 10)
    plate = 74 + 7 * np.sin(X * 2 * np.pi / 32) * mask(np.abs(Y - 466) - 8, 6)
    b.a = b.a * (1 - low) + plate * low
    return blur(b.a, 2)


def shell():
    a = board()
    # Lighter where it bends towards the light, and thicker plastic at the sides
    a = a * 0.86 + 16
    a *= 1.10 - 0.34 * np.clip(Y / H, 0, 1) - 0.10 * (np.abs(X / W - 0.5) * 2) ** 2
    slope = Y + 0.10 * X
    a += 30 * np.exp(-((slope - 34) / 30) ** 2) + 30 * np.exp(-((slope - 80) / 5) ** 2) + 10 * np.exp(-((slope - 96) / 12) ** 2)
    a += 16 * np.exp(-((slope - 470) / 26) ** 2)
    edge = box(2, 2, W - 2, H - 2, 28)
    a += np.exp(-((edge + 5) / 3) ** 2) * np.where(Y < H / 2, 92, 34) + np.exp(-((edge + 13) / 8) ** 2) * 20
    a = a * mask(edge, 2.5) + 3
    half = (np.pad(a, ((1, 1), (0, 0)), mode="edge")[0:-2:2] + 2 * a[::2] + np.pad(a, ((1, 1), (0, 0)), mode="edge")[2::2]) / 4
    # Rounded to the colors of the screen, this looks smoother.
    bayer = (np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16 - 0.47) * 7
    return half + np.tile(bayer, (H // 8, W // 4))


def grid(w, h):
    return np.mgrid[0:h, 0:w].astype(np.float32)[::-1] + 0.5


def frame():
    """The edge of a recess with the light from above. Black and white with alpha, so it fits every color."""
    x, y = grid(48, 48)
    d = box(1, 1, 47, 47, 14, x, y)
    gy, gx = np.gradient(d)
    down = gy * 0.88 + gx * 0.47         # 1 at the lower right
    rim = np.exp(-((d + 0.5) / 1.5) ** 2) * np.clip(0.22 + down, 0, 1) * 0.70
    lip = np.exp(-((d - 0.6) / 1.1) ** 2) * np.clip(-down, 0, 1) * 0.34
    shade = np.exp(-(np.maximum(0, -d - 1) / 5) ** 2) * mask(d) * (0.50 * np.clip(-down, 0, 1) + 0.16)
    light = np.maximum(rim, lip)
    alpha = light + shade * (1 - light)
    return light / np.maximum(alpha, 1e-3) * 255, alpha * 255


def pill(w, h):
    """Gel with a reflection of the window"""
    x, y = grid(w, h)
    d = box(1, 1, w - 1, h - 1, h / 2 - 1, x, y)
    v = 176 + 56 * (1 - y / h)
    v += 70 * mask(box(6, 3, w - 6, h * 0.46, h * 0.2, x, y), 3) * (1 - y / h)
    v += 46 * np.exp(-((y - h * 0.84) / (h * 0.12)) ** 2)
    v -= 120 * np.exp(-(d / 1.5) ** 2)
    return v, mask(d) * 255


def screw(size):
    """The one that nobody had the tool for"""
    x, y = grid(size, size)
    c, r = size / 2, size / 2 - 1
    d, turn = np.hypot(x - c, y - c), np.arctan2(y - c, x - c)
    v = 26 + 150 * mask(d - r + 2.2) - 118 * mask(d - r * 0.66)
    v += 60 * np.exp(-((d - r + 1.6) / 1.1) ** 2) * (np.cos(turn + 2.2))
    v += 120 * mask(d - r * (0.40 + 0.07 * np.cos(turn * 6)))
    return v, mask(d - r) * 235


def ring(size):
    x, y = grid(size, size)
    d = box(1, 1, size - 1, size - 1, 9, x, y)
    v = 238 - 90 * np.clip(y / size - 0.35, 0, 1) - 80 * np.exp(-((d + 4) / 1.0) ** 2)
    return v, mask(np.abs(d + 2.2) - 2.2) * 255


def star(size):
    x, y = grid(size, size)
    c = size / 2
    turn = (np.arctan2(x - c, c - y) + np.pi / 5) % (2 * np.pi / 5) - np.pi / 5
    d, r = np.hypot(x - c, y - c - 0.6), c - 0.5
    # The straight edge between a point and the notch next to it
    a = np.abs(turn)
    edge = (d * np.cos(a) - r) * np.sin(np.pi / 5) * 0.42 + d * np.sin(a) * (1 - 0.42 * np.cos(np.pi / 5))
    return 255 - 70 * y / size, mask(edge / 0.66) * 255


def lamp(size):
    x, y = grid(size, size)
    c = size / 2
    d = np.hypot(x - c, y - c)
    v = 150 - 8 * d + 160 * np.exp(-(np.hypot(x - c + 2, y - c + 2.4) / 2.0) ** 2)
    return v, mask(d - c + 1) * 255


def parts():
    gray, alpha = np.zeros((2, 128, 64), np.float32)
    for x, y, (v, a) in ((0, 0, frame()), (0, 48, pill(64, 24)), (0, 72, pill(24, 24)), (24, 72, screw(20)), (44, 72, star(20)),
                         (0, 96, ring(32)), (32, 96, lamp(16))):
        h, w = v.shape
        gray[y:y + h, x:x + w] = v
        alpha[y:y + h, x:x + w] = a
    return [gray, alpha]


def cartridge():
    """A see-through one with room for a name on its label"""
    w, h = 112, 76
    x, y = grid(w, h)
    top = 3 + 9 * ((x - w / 2) / (w / 2)) ** 2
    d = np.maximum(np.maximum(np.abs(x - w / 2) - w / 2 + 1.5, top - y), y - h + 2)
    v = 104 + 60 * (1 - y / h)
    for side in -1, 1:
        seam = np.abs(x - w / 2 - side * 42) - 0.8
        v = np.where(seam < 0.8, 60, v)
        v += 46 * np.exp(-((x - w / 2 - side * 42 - 2.2) / 1.2) ** 2)
        for line in range(5):       # Grip
            v -= 40 * mask(np.abs(y - 48 - line * 5) - 1) * mask(np.abs(x - w / 2 - side * 49) - 4)
    v += 80 * np.exp(-((d + 1.6) / 1.3) ** 2) * np.where(y < h / 2, 1, -0.5)
    v += 30 * np.exp(-((y - top - 9 - x * 0.08) / 3) ** 2)
    alpha = mask(d) * (178 + 60 * np.exp(-((d + 1) / 2.5) ** 2))
    label = box(w / 2 - 38, 10, w / 2 + 38, 66, 4, x, y)
    v = np.where(label < 1.6, 40, v)
    k = mask(label)
    return [v * (1 - k) + (252 - 22 * y / h) * k, alpha * (1 - k) + 255 * k]


if __name__ == "__main__":
    save("shell", [shell()])
    save("parts", parts())
    save("cartridge", cartridge())
