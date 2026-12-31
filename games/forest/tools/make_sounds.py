"""Makes the sounds of the forest from numbers: the brook, water that falls, a fire, and the evening. Needs numpy and ffmpeg."""
import pathlib
import subprocess

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent.parent
RATE = 48000
rng = np.random.default_rng(1217)


def noise(n, low, high, tilt=0.0):
    """Noise between two frequencies with soft edges. Tilt is how much louder low notes are. Its end fits to its start."""
    f = np.fft.rfftfreq(n, 1 / RATE)
    shape = 1 / (1 + (low / np.maximum(f, 1)) ** 6) / (1 + (f / high) ** 6) * np.maximum(f, 20) ** -tilt
    x = np.fft.irfft(np.fft.rfft(rng.standard_normal(n)) * shape, n)
    return x / np.sqrt(np.mean(x ** 2))


def swell(n, slow, depth):
    """Something that comes and goes, without a seam at the end."""
    t = np.arange(n) / n * 2 * np.pi
    x = sum(np.sin(k * t + rng.uniform(0, 6.28)) / (1 + 0.3 * k) for k in range(1, slow + 1))
    return 1 + depth * x / np.abs(x).max()


def add(out, at, sound, loud):
    out[(at + np.arange(len(sound))) % len(out)] += sound * loud


def bubbles(out, count, low, high, loud):
    """Each bubble rings, and its note climbs. Many of them are what makes water sound like water."""
    for _ in range(count):
        pitch = np.exp(rng.uniform(np.log(low), np.log(high)))
        t = np.arange(int(RATE * 26 / pitch)) / RATE
        ring = np.sin(2 * np.pi * pitch * t * (1 + rng.uniform(0.5, 4) * t)) * np.exp(-t * pitch / 5.5) * np.minimum(t / 0.0015, 1)
        add(out, rng.integers(len(out)), ring, loud * rng.uniform(0.15, 1) ** 2)


def save(name, x, peak):
    x = x if x.ndim == 2 else x[:, None]
    x = x * (10 ** (peak / 20) / np.abs(x).max())
    raw = (np.clip(x, -1, 1) * 32767).round().astype("<i2").tobytes()
    path = ROOT / "sounds" / f"{name}.ogg"
    path.parent.mkdir(exist_ok=True)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(RATE), "-ac", str(x.shape[1]), "-i", "-", "-c:a", "libvorbis", "-q:a", "5", "-fflags", "+bitexact", path], input=raw, check=True)
    print(f"{name}: {len(x) / RATE:.1f} s, {path.stat().st_size // 1024} KB")


def brook():
    n = 19 * RATE
    x = 0.22 * noise(n, 250, 5000, 0.5) * swell(n, 9, 0.3) + 0.08 * noise(n, 1500, 9000, 0.3) * swell(n, 14, 0.4)
    bubbles(x, 5200, 380, 2600, 1.1)
    bubbles(x, 700, 170, 420, 1.3)
    save("brook", x, -3)


def fall():
    n = 13 * RATE
    x = 0.75 * noise(n, 180, 7000, 0.45) * swell(n, 11, 0.12) + 0.2 * noise(n, 60, 260, 0.3) * swell(n, 9, 0.3)
    bubbles(x, 5500, 260, 1700, 1.5)
    save("fall", x, -3)


def fire():
    n = 23 * RATE
    x = 0.07 * noise(n, 40, 500, 0.7) * swell(n, 16, 0.5) + 0.018 * noise(n, 900, 7000, 0.3) * swell(n, 20, 0.7)
    where = 0
    while where < n:
        # Cracks come in groups, and few are loud
        for _ in range(rng.integers(1, 7)):
            long = int(RATE * rng.uniform(0.003, 0.014))
            t = np.arange(long) / long
            pop = rng.standard_normal(long) * np.exp(-t * 7) + 0.8 * np.sin(t * rng.uniform(20, 90)) * np.exp(-t * 5)
            add(x, where + int(rng.exponential(0.05) * RATE), pop, 0.05 + 0.55 * rng.random() ** 5)
        where += int(rng.exponential(0.22) * RATE)
    save("fire", x, -3)


def evening():
    """Wind in the needles, crickets far away, and an owl once in a while, left and right."""
    n = 41 * RATE
    t = np.arange(n) / RATE
    wind = [0.5 * noise(n, 90, 900, 0.8) * swell(n, 5, 0.7) for _ in range(2)]
    out = np.stack(wind, 1) * 0.16
    for pitch, rate, pan, loud in ((4310, 2.44, 0.25, 0.010), (4620, 2.93, 0.8, 0.007), (4050, 1.95, 0.55, 0.006)):
        rate = round(rate * 41) / 41  # whole chirps in the loop
        beat = (t * rate) % 1
        chirp = np.sin(2 * np.pi * pitch * t) * np.where(beat < 0.32, np.sin(np.pi * beat / 0.32 * 3) ** 2, 0) * swell(n, 4, 0.6)
        out += chirp[:, None] * loud * np.array([1 - pan, pan])
    for start in (9.0, 29.5):
        for at, long, pitch in ((0, 0.42, 392), (0.95, 0.16, 385), (1.22, 0.16, 385), (1.50, 0.75, 398)):
            s = np.arange(int(long * RATE)) / RATE
            shape = np.sin(np.pi * np.minimum(1, s / long)) ** 0.8
            hoot = np.sin(2 * np.pi * pitch * s * (1 - 0.03 * s / long) + 0.25 * np.sin(2 * np.pi * 5 * s)) * shape
            # Far away between trees, so it comes back a few times
            for late, loud in ((0, 1), (0.13, 0.4), (0.27, 0.28), (0.46, 0.17), (0.71, 0.09)):
                where = (int((start + at + late) * RATE) + np.arange(len(s))) % n
                out[where] += hoot[:, None] * loud * 0.028 * np.array([0.85, 0.45])
    save("evening", out, -9)


for make in (brook, fall, fire, evening):
    make()
