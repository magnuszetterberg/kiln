"""Makes all sounds of the reef from numbers, and the picture of a bubble. usage: make_sounds.py

What a reef sounds like: a carpet of tiny snaps from shrimps, soft grunts of fish below it, and the deep hum of the sea. In
front of it is the breath of the diver: a long, soft hiss through the regulator, and then a stream of bubbles.
"""
import pathlib
import subprocess
import sys

import numpy as np

from make_ground import png

ROOT = pathlib.Path(__file__).resolve().parent.parent
RATE = 48000
rng = np.random.default_rng(2026)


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


def add(out, at, sound, pan, loud):
    """Mixes a short sound in, around the end of the loop. Pan goes from -1 for left to 1 for right."""
    where = (at + np.arange(len(sound))) % len(out)
    a = (pan + 1) * np.pi / 4
    late = int(abs(pan) * 0.0006 * RATE)  # the far ear hears it later
    left, right = (late, 0) if pan > 0 else (0, late)
    out[(where + left) % len(out), 0] += sound * loud * np.cos(a)
    out[(where + right) % len(out), 1] += sound * loud * np.sin(a)


def bubble(pitch, long, rise):
    """A bubble rings like a tiny bell, whose note climbs as it opens up."""
    t = np.arange(int(long * RATE)) / RATE
    turns = 2 * np.pi * np.cumsum(pitch * (1 + rise * t / long)) / RATE
    return np.sin(turns) * np.exp(-t * 5.5 / long) * np.minimum(t / 0.0025, 1)


def save(name, x, peak):
    x = x * (10 ** (peak / 20) / np.abs(x).max())
    raw = (np.clip(x, -1, 1) * 32767 + rng.uniform(-0.5, 0.5, x.shape)).round().astype("<i2").tobytes()
    path = ROOT / "sounds" / f"{name}.ogg"
    path.parent.mkdir(exist_ok=True)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(RATE), "-ac", str(x.shape[1]), "-i", "-", "-c:a", "libvorbis", "-q:a", "5", "-fflags", "+bitexact", path], input=raw, check=True)
    print(f"{name}: {len(x) / RATE:.1f} s, {path.stat().st_size // 1024} KB")


def sea():
    """The deep: a hum that swells, and water that moves."""
    n = 36 * RATE
    out = np.stack([noise(n, 24, 95, 0.9) * swell(n, 5, 0.35) + 0.20 * noise(n, 120, 420, 0.8) * swell(n, 9, 0.6) + 0.05 * noise(n, 500, 1400, 0.6) * swell(n, 13, 0.8) for _ in range(2)], 1)
    both = noise(n, 24, 80, 0.9) * swell(n, 4, 0.3)  # the same in both ears, so that it is not hollow
    save("sea", out + 0.9 * both[:, None], -9)


def crackle():
    """Snapping shrimps, from near and far, and now and then a fish."""
    n = 40 * RATE
    out = np.zeros((n, 2))
    for _ in range(40 * 46):
        long = int(rng.uniform(0.0008, 0.0035) * RATE)
        far = rng.random()
        t = np.arange(long * 4) / RATE
        pitch = rng.uniform(1900, 6500) * (1 - 0.45 * far)
        snap = np.sin(2 * np.pi * pitch * t + rng.uniform(0, 6)) * np.exp(-t / (long / RATE) * 2.6)
        snap *= np.minimum(np.arange(len(t)) / (4 + 22 * far), 1)
        add(out, rng.integers(n), snap, rng.uniform(-1, 1), 0.5 * rng.lognormal(-1.5, 0.75) * (1.05 - far))
    air = np.stack([noise(n, 1500, 5200, 0.4) * swell(n, 7, 0.4) for _ in range(2)], 1)
    save("crackle", out + 0.0035 * air, -10)


def fish():
    """Grunts and purrs: a few soft knocks in a row."""
    for i, (pitch, knocks, gap) in enumerate(((190, 7, 0.055), (125, 4, 0.11), (260, 12, 0.032))):
        n = int((knocks * gap + 0.5) * RATE)
        out = np.zeros((n, 1))
        for k in range(knocks):
            t = np.arange(int(0.07 * RATE)) / RATE
            p = pitch * (1 - 0.02 * k) * rng.uniform(0.97, 1.03)
            knock = (np.sin(2 * np.pi * p * t) + 0.35 * np.sin(2 * np.pi * 2.02 * p * t)) * np.exp(-t * 75) * np.minimum(t / 0.004, 1)
            at = int((0.02 + k * gap * rng.uniform(0.94, 1.06)) * RATE)
            out[at:at + len(t), 0] += knock[:n - at] * np.sin(np.pi * (k + 1) / (knocks + 1)) ** 0.6
        save(f"fish_{i + 1}", out, -10)


def breathe():
    for i in range(3):
        # In: air hisses softly through the regulator, with a faint note in it
        long = rng.uniform(2.5, 2.8)
        n = int(long * RATE)
        s = np.arange(n) / n
        shape = np.sin(np.pi * s ** 0.72) ** 1.3
        note = rng.uniform(560, 640)
        hiss = noise(n, 420, 2300, 0.55) * (0.8 + 0.2 * noise(n, 6, 22))
        chest = noise(n, 90, 300, 0.8)
        tone = np.sin(2 * np.pi * np.cumsum(note * (1 + 0.10 * np.sin(np.pi * s))) / RATE) * (1 + 0.4 * noise(n, 5, 30))
        x = np.stack([(hiss * 0.9 + 0.25 * noise(n, 420, 2300, 0.55) + 0.45 * chest + 0.10 * tone) * shape for _ in range(2)], 1)
        t = np.arange(int(0.03 * RATE)) / RATE  # the valve
        x[int(0.03 * RATE):int(0.03 * RATE) + len(t)] += (0.30 * np.sin(2 * np.pi * 950 * t) * np.exp(-t * 260) * np.minimum(t / 0.002, 1))[:, None]
        save(f"in_{i + 1}", x, -13)

        # Out: bubbles, thick at first, then fewer and smaller, that roll past both ears
        long = rng.uniform(4.4, 4.9)
        n = int(long * RATE)
        x = np.zeros((n + RATE, 2))
        s = np.arange(n) / n
        push = np.minimum(s / 0.06, 1) * (1 - s) ** 1.4
        for t in np.sort(rng.beta(1.15, 2.6, 520)) * (long - 0.4):
            fresh = 1 - t / long
            pitch = rng.lognormal(np.log(420 + 330 * (1 - fresh)), 0.42)
            add(x, int(t * RATE), bubble(pitch, rng.uniform(0.035, 0.10) * (420 / pitch) ** 0.4, rng.uniform(0.1, 0.7)), np.clip(rng.normal(0, 0.55), -1, 1), rng.lognormal(-0.7, 0.5) * (0.35 + 0.65 * fresh) * min(t / 0.15, 1))
        for ear in range(2):  # and the rumble of large ones in front of the mask
            x[:n, ear] += 0.55 * noise(n, 55, 230, 0.6) * push * (0.75 + 0.35 * noise(n, 7, 17))
        fade = np.minimum((len(x) - np.arange(len(x))) / (0.6 * RATE), 1)
        save(f"out_{i + 1}", x * fade[:, None], -9)


def picture():
    """A bubble: clear in the middle, bright on its edge, with the sun on top and its light at the bottom."""
    n = 128
    y, x = np.mgrid[0:n, 0:n] / (n - 1) * 2 - 1
    # Not quite round, as large ones are
    r = np.hypot(x * 1.10, y * 1.24 + 0.05 * np.cos(3 * x))
    inside = np.clip((0.96 - r) / 0.05, 0, 1)
    rim = np.clip(r, 0, 1) ** 7
    sun = np.exp(-((x + 0.26) ** 2 + (y + 0.42) ** 2) / 0.018)
    glow = 0.5 * np.exp(-((x - 0.18) ** 2 + (y - 0.48) ** 2) / 0.05)
    alpha = inside * np.clip(0.07 + 0.75 * rim + sun + glow, 0, 1)
    light = np.clip(0.62 + 0.5 * sun + 0.35 * glow - 0.25 * rim * (y > 0.3), 0, 1)
    rgb = np.stack([light * 0.86, light * 0.97, light], -1)
    png(ROOT / "images/bubble.png", (np.dstack([rgb, alpha]) * 255).round().astype("u1"))


if __name__ == "__main__":
    for make in (sea, crackle, fish, breathe, picture):
        make()
    sys.exit(0)
