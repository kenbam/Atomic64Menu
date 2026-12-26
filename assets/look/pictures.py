"""Makes wood.png and glow.png. Needs numpy. The build uses the pictures, not this."""
import struct
import sys
import zlib

import numpy as np


def save(name, gray):
    height, width = gray.shape
    rows = b"".join(b"\0" + row.tobytes() for row in np.clip(gray, 0, 255).astype(np.uint8))
    chunks = [(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)), (b"IDAT", zlib.compress(rows, 9)), (b"IEND", b"")]
    with open(f"{sys.argv[1]}/{name}.png", "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        for kind, data in chunks:
            f.write(struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data)))


# The grain is at least 4 lines high, because thinner lines flicker on an interlaced screen.
y, x = np.mgrid[0:32, 0:128].astype(np.float32)
turn = 2 * np.pi
wave = 2.0 * np.sin(x * turn / 128) + 0.8 * np.sin(x * 2 * turn / 128 + 1)
wood = 128 + 46 * np.sin(y * turn / 16 + wave) + 26 * np.sin(y * turn / 10.67 + 1.3 * wave + 2)
save("wood", wood)

y, x = (np.mgrid[0:64, 0:64].astype(np.float32) - 31.5) / 31.5
distance = np.clip(1 - np.sqrt(x * x + y * y), 0, 1)
save("glow", 255 * distance * distance * (3 - 2 * distance))
