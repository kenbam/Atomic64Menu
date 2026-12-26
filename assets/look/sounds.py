"""Makes the sound effects of the looks, and settings.wav: python3 sounds.py. They are calculated, there are no recordings in them."""
import math
import os
import random
import struct
import wave

RATE = 44100


def sound(seconds):
    return [0.0] * int(seconds * RATE)


def tone(out, start, frequency, fade, level, bend=0.0):
    """A knock: a sine that dies away in `fade` seconds."""
    phase = 0.0
    for i in range(int(start * RATE), len(out)):
        t = i / RATE - start
        phase += 2 * math.pi * frequency * (1 + bend * math.exp(-t / fade)) / RATE
        out[i] += level * math.sin(phase) * math.exp(-t / fade)


def noise(out, start, length, low, high, level, shape):
    """Noise between two frequencies. `shape` goes from 0 to 1 and gives the level."""
    slow = fast = 0.0
    a, b = 1 - math.exp(-2 * math.pi * low / RATE), 1 - math.exp(-2 * math.pi * high / RATE)
    for i in range(int(start * RATE), min(len(out), int((start + length) * RATE))):
        fast += b * (random.uniform(-1, 1) - fast)
        slow += a * (fast - slow)
        out[i] += level * (fast - slow) * shape((i / RATE - start) / length)


def save(name, out, peak):
    top = max(abs(v) for v in out)
    end = int(0.004 * RATE)
    out = [v * peak / top * min(1.0, (len(out) - i) / end) for i, v in enumerate(out)]
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "sounds", name + ".wav")
    with wave.open(path, "wb") as f:
        f.setparams((1, 2, RATE, 0, "NONE", ""))
        f.writeframes(b"".join(struct.pack("<h", int(v * 32767)) for v in out))


def note(out, start, length, parts, fade):
    """A struck bar. `parts` are its frequencies with their levels, and the higher ones die away sooner."""
    first = parts[0][0]
    for i in range(int(start * RATE), min(len(out), int((start + length) * RATE))):
        t = i / RATE - start
        edge = min(1.0, t / 0.002) * (1 - (t / length) ** 2)
        out[i] += edge * sum(level * math.sin(2 * math.pi * f * t) * math.exp(-t / fade * (f / first) ** 0.5) for f, level in parts)


def falling(x):
    return (1 - x) ** 2


def settings():
    out = sound(0.17)
    for start, length, frequency in ((0, 0.075, 988), (0.051, 0.115, 1175)):
        note(out, start, length, ((frequency, 1.0), (frequency * 2.55, 0.25), (frequency * 3, 0.16), (frequency * 5, 0.05)), 0.12)
    save("settings", out, 0.255)


def friday():
    random.seed(64)

    # A finger on a plastic case
    out = sound(0.045)
    noise(out, 0, 0.006, 900, 7000, 1.0, falling)
    tone(out, 0, 1750, 0.006, 0.5)
    tone(out, 0, 620, 0.009, 0.5)
    save("friday_cursorsound", out, 0.20)

    # A tape goes into the machine
    out = sound(0.24)
    noise(out, 0, 0.09, 400, 2600, 0.5, lambda x: x * (1 - x) * 4)
    for start, level in ((0.085, 0.8), (0.150, 1.0)):
        tone(out, start, 95, 0.030, level, 0.8)
        tone(out, start, 1300, 0.006, level * 0.3)
        noise(out, start, 0.012, 500, 5000, level, falling)
    save("friday_enter", out, 0.55)

    # The box goes back on the shelf
    out = sound(0.17)
    noise(out, 0, 0.10, 500, 3800, 0.7, lambda x: x * x)
    tone(out, 0.098, 170, 0.018, 0.9, 0.5)
    noise(out, 0.098, 0.010, 600, 4000, 0.8, falling)
    save("friday_back", out, 0.42)

    # The cash register says no
    out = sound(0.30)
    for start in (0.0, 0.15):
        for i in range(int(start * RATE), int((start + 0.115) * RATE)):
            t = i / RATE - start
            edge = min(1.0, t / 0.004, (0.115 - t) / 0.004)
            out[i] += edge * sum(math.sin(2 * math.pi * 165 * n * t) / n for n in (1, 3, 5, 7))
    save("friday_error", out, 0.13)

    # A check mark with a pen
    out = sound(0.15)
    noise(out, 0, 0.045, 1200, 5200, 0.7, lambda x: x * (1 - x) * 4)
    noise(out, 0.060, 0.085, 1500, 6500, 1.0, lambda x: x * (1 - x) * 4)
    save("friday_settings", out, 0.30)


settings()
friday()
