"""Makes the sounds of the house from numbers: steps on old floors, doors, the wind in its walls, and somebody upstairs.

    python3 tools/make_house_sounds.py

Needs numpy and ffmpeg. Uses the helpers of games/reef/tools.
"""
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE.parent / "reef" / "tools"))
import make_sounds as kit  # noqa: E402

kit.ROOT = HERE
RATE, rng = kit.RATE, kit.rng


def ring(pitch, long, fall):
    t = np.arange(int(long * RATE)) / RATE
    return np.sin(2 * np.pi * pitch * t + rng.uniform(0, 6)) * np.exp(-t * fall) * np.minimum(t / 0.0015, 1)


def room(x, long, loud, high=3200):
    """The echo of bare walls: the sound again, blurred by noise that fades."""
    n = int(long * RATE)
    fade = np.exp(-np.arange(n) / n * 6.9)
    out = x.copy()
    size = len(x) + n
    for ear in range(2):
        tail = kit.noise(n, 120, high, 0.5) * fade
        wet = np.fft.irfft(np.fft.rfft(x.mean(1), size) * np.fft.rfft(tail, size), size)[:len(x)]
        out[:, ear] += wet * loud * np.sqrt(np.mean(x ** 2)) / max(np.sqrt(np.mean(wet ** 2)), 1e-9)
    return out


def groan(long, pitch, rise, grip, wobble=0.12):
    """Wood or a hinge that sticks and slips: short clicks, faster and slower, which make the wood around them ring."""
    n = int(long * RATE)
    s = np.arange(n) / n
    slow = np.interp(s, np.linspace(0, 1, 9), rng.uniform(1 - wobble * 2, 1 + wobble * 2, 9))
    speed = pitch * (1 + rise * s) * slow
    turns = np.cumsum(speed) / RATE
    clicks = np.zeros(n)
    at = np.flatnonzero(np.diff(np.floor(turns)) > 0)
    clicks[at] = rng.uniform(0.5, 1, len(at))
    out = np.zeros(n)
    m = int(0.05 * RATE)
    for tone, share, fall in ((grip, 1.0, 90), (grip * 1.73, 0.6, 120), (grip * 2.9, 0.35, 150), (grip * 4.6, 0.16, 200)):
        t = np.arange(m) / RATE
        out += share * np.fft.irfft(np.fft.rfft(clicks, n + m) * np.fft.rfft(np.sin(2 * np.pi * tone * t) * np.exp(-t * fall), n + m), n + m)[:n]
    return out / np.abs(out).max() * np.sin(np.pi * s ** 0.7) ** 0.7


def still(x, seconds):
    """A soft end."""
    n = len(x)
    return x * np.minimum((n - np.arange(n)) / (seconds * RATE), 1)[:, None]


def steps():
    for i in range(6):
        n = int(0.9 * RATE)
        x = np.zeros((n, 2))
        for at, loud in ((0.0, 1.0), (rng.uniform(0.08, 0.11), 0.45)):
            for pitch, share, fall in ((rng.uniform(70, 92), 1.0, 22), (rng.uniform(150, 185), 0.5, 30), (rng.uniform(330, 420), 0.16, 50)):
                kit.add(x, int(at * RATE), ring(pitch, 0.3, fall), rng.uniform(-0.1, 0.1), loud * share)
            m = int(0.06 * RATE)
            kit.add(x, int(at * RATE), kit.noise(m, 700, 5200, 0.4) * np.exp(-np.arange(m) / RATE * 90), 0, 0.11 * loud)  # grit below the shoe
        if i % 2 == 0:
            kit.add(x, int(0.10 * RATE), groan(rng.uniform(0.25, 0.5), rng.uniform(38, 70), rng.uniform(-0.3, 0.6), rng.uniform(300, 620)), rng.uniform(-0.4, 0.4), 0.16)
        kit.save(f"house_step_{i + 1}", still(room(x, 0.35, 0.25), 0.2), -9)


def doors():
    """The front door: it moves slowly, and then falls shut."""
    n = int(4.6 * RATE)
    x = np.zeros((n, 2))
    kit.add(x, 0, groan(1.25, 24, 2.2, 520, 0.2), 0.1, 0.34)
    hit = int(1.28 * RATE)
    for pitch, share, fall in ((46, 1.5, 9), (78, 1.2, 12), (131, 0.8, 18), (236, 0.45, 26), (420, 0.25, 40), (870, 0.1, 60)):
        kit.add(x, hit, ring(pitch * rng.uniform(0.96, 1.04), 0.8, fall), rng.uniform(-0.2, 0.2), share)
    m = int(0.25 * RATE)
    kit.add(x, hit, kit.noise(m, 200, 6000, 0.6) * np.exp(-np.arange(m) / RATE * 42), 0, 0.55)
    for _ in range(14):  # the glass and the latch rattle
        kit.add(x, hit + int(rng.beta(1, 3) * 0.5 * RATE), ring(rng.uniform(1800, 4200), 0.12, 60), rng.uniform(-0.6, 0.6), rng.uniform(0.02, 0.08))
    kit.save("house_slam", still(room(x, 1.9, 0.45, 2200), 0.8), -2)
    n = int(3.2 * RATE)
    x = np.zeros((n, 2))
    kit.add(x, 0, groan(2.4, 17, 1.3, 610, 0.25), 0, 1)
    kit.save("house_creak", still(room(x, 1.2, 0.35), 0.5), -9)


def chair():
    """Wooden legs over floorboards."""
    n = int(2.2 * RATE)
    x = np.zeros((n, 2))
    kit.add(x, 0, groan(1.05, 88, -0.35, 265, 0.16), -0.2, 1)
    m = int(1.05 * RATE)
    kit.add(x, 0, kit.noise(m, 250, 2400, 0.6) * np.sin(np.pi * np.arange(m) / m) ** 0.6, -0.1, 0.10)
    kit.add(x, int(1.05 * RATE), ring(120, 0.3, 24), 0, 0.5)
    kit.save("house_chair", still(room(x, 1.0, 0.35), 0.4), -6)


def above():
    """Somebody walks over the floor of the next storey, and stops."""
    n = int(6.0 * RATE)
    x = np.zeros((n, 2))
    at = 0.15
    for i in range(6):
        pan = -0.5 + 0.2 * i
        for pitch, share, fall in ((52, 1.0, 13), (87, 0.7, 17), (140, 0.25, 26)):
            kit.add(x, int(at * RATE), ring(pitch * rng.uniform(0.95, 1.05), 0.5, fall), pan, share * (0.8 + 0.07 * i))
        if i in (1, 3, 5):
            kit.add(x, int((at + 0.12) * RATE), groan(0.5, 30, 0.4, 260), pan, 0.10)
        at += rng.uniform(0.60, 0.72)
    kit.save("house_above", still(room(x, 1.5, 0.5, 700), 0.8), -6)


def air():
    """The house by itself: wind in the chimney, and beams that settle. Loops."""
    n = 32 * RATE
    x = np.zeros((n, 2))
    for low, high, loud, slow, deep in ((30, 75, 1.0, 4, 0.5), (150, 210, 0.16, 7, 0.95), (290, 350, 0.07, 9, 0.95)):
        both = kit.noise(n, low, high, 0.6) * np.maximum(kit.swell(n, slow, deep), 0) ** 1.5
        for ear in range(2):
            x[:, ear] += loud * (0.7 * both + 0.5 * kit.noise(n, low, high, 0.6) * np.maximum(kit.swell(n, slow, deep), 0) ** 1.5)
    for _ in range(5):
        kit.add(x, rng.integers(n), groan(rng.uniform(0.5, 1.3), rng.uniform(14, 34), rng.uniform(-0.4, 0.5), rng.uniform(200, 430), 0.3), rng.uniform(-0.9, 0.9), rng.uniform(0.25, 0.5))
    for _ in range(9):
        kit.add(x, rng.integers(n), ring(rng.uniform(160, 420), 0.2, 50), rng.uniform(-0.9, 0.9), rng.uniform(0.2, 0.5))
    kit.save("house_air", x, -11)


def music():
    """A music box that somebody wound up long ago. It is out of tune, and gets slower until it stops in the middle of the tune."""
    notes = (76, 79, 83, 81, 79, 76, 74, 71, 76, 79, 83, 86, 83, 79, 78, 0, 76, 79, 83, 81, 79, 76, 74, 71, 72, 76, 79, 78, 74, 71, 76, 0) * 2
    n = int(25 * RATE)
    x = np.zeros((n, 2))
    at, off = 0.2, {k: rng.normal(0, 0.16) for k in range(60, 100)}
    for i, note in enumerate(notes):
        gap = 0.30 * (1 + 1.9 * (i / len(notes)) ** 3.2)
        if at > 21.5:
            break
        for k, loud in ((note, 1.0), (note - 12 if i % 4 == 0 else 0, 0.55)):
            if k > 12:
                pitch = 440 * 2 ** ((k + off.get(k, 0) - 69) / 12) * (1 - 0.012 * (at / 22) ** 2)
                for part, share, fall in ((1, 1.0, 3.2), (2.01, 0.25, 5), (5.4, 0.20, 11), (8.9, 0.07, 20)):
                    kit.add(x, int(at * RATE), ring(pitch * part, 1.8, fall), rng.uniform(-0.15, 0.15), share * loud * rng.uniform(0.7, 1))
        kit.add(x, int(at * RATE), ring(2900, 0.03, 200), 0, 0.05)  # the comb clicks
        at += gap * rng.uniform(0.96, 1.05)
    kit.save("house_music", still(room(x, 1.4, 0.3), 1.0), -8)


def sting():
    """When the light comes back: a low blow, and a breath that is drawn in."""
    n = int(5.0 * RATE)
    x, t = np.zeros((n, 2)), np.arange(n) / RATE
    for pitch, loud in ((36.7, 1.0), (55.0, 0.6), (58.3, 0.5), (110.5, 0.22), (116.9, 0.2), (233.0, 0.05), (247.5, 0.05)):
        for ear in range(2):
            x[:, ear] += loud * np.sin(2 * np.pi * pitch * (1 + 0.002 * ear) * t) * np.exp(-t * 1.1) * np.minimum(t / 0.02, 1)
    s = np.clip((t - 0.02) / 0.9, 0, 1)
    breath = np.sin(np.pi * s ** 1.6) ** 1.3
    for ear in range(2):
        x[:, ear] += breath * (0.30 * kit.noise(n, 900, 1500, 0.3) + 0.22 * kit.noise(n, 2300, 3400, 0.3) + 0.12 * kit.noise(n, 400, 620, 0.3))
    kit.save("house_sting", still(room(x, 1.6, 0.3), 1.5), -3)


if __name__ == "__main__":
    steps(), doors(), chair(), above(), air(), music(), sting()
