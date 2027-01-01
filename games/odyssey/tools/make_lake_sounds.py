"""Makes the sounds of the lake from numbers: steps on old boards, a dive, the quiet below the surface, and coming up again.

    python3 tools/make_lake_sounds.py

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


def steps():
    """A shoe on a board: a dull knock, the board that answers, and at times a creak."""
    for i in range(4):
        n = int(0.55 * RATE)
        x = np.zeros((n, 2))
        for at, loud in ((0.0, 1.0), (rng.uniform(0.075, 0.10), 0.5)):  # heel and toe
            for pitch, share, fall in ((rng.uniform(88, 110), 1.0, 26), (rng.uniform(190, 235), 0.55, 34), (rng.uniform(410, 520), 0.22, 48), (rng.uniform(900, 1250), 0.08, 75)):
                kit.add(x, int(at * RATE), ring(pitch, 0.3, fall), rng.uniform(-0.1, 0.1), loud * share)
            m = int(0.05 * RATE)
            kit.add(x, int(at * RATE), kit.noise(m, 500, 3800, 0.5) * np.exp(-np.arange(m) / RATE * 130), 0, 0.10 * loud)
        if i % 2:
            m = int(0.22 * RATE)
            s = np.arange(m) / m
            creak = np.sin(2 * np.pi * np.cumsum(330 + 90 * s + 25 * np.sin(2 * np.pi * 31 * s)) / RATE) * np.sin(np.pi * s) ** 2 * (0.5 + 0.5 * np.sign(np.sin(2 * np.pi * 42 * s)))
            kit.add(x, int(0.16 * RATE), creak, 0.3, 0.05)
        kit.save(f"lake_step_{i + 1}", x * np.minimum((n - np.arange(n)) / (0.1 * RATE), 1)[:, None], -8)


def dive():
    """The slap, and then only bubbles, as both ears are below the surface at once."""
    n = int(5.5 * RATE)
    x, t = np.zeros((n, 2)), np.arange(n) / RATE
    for ear in range(2):
        x[:, ear] += 1.3 * kit.noise(n, 180, 5200, 0.35) * np.exp(-t * 16) * np.minimum(t / 0.004, 1)
        x[:, ear] += 1.5 * kit.noise(n, 30, 210, 0.7) * np.exp(-t * 3.2) * np.minimum(t / 0.03, 1)
        x[:, ear] += 0.55 * kit.noise(n, 160, 950, 0.7) * np.exp(-np.maximum(t - 0.1, 0) * 2.2) * np.minimum(t / 0.12, 1)
    for at in np.sort(rng.beta(1.0, 3.4, 760)) * 4.6 + 0.06:
        pitch = rng.lognormal(np.log(330 + 190 * at), 0.5)
        kit.add(x, int(at * RATE), kit.bubble(pitch, rng.uniform(0.035, 0.11) * (400 / pitch) ** 0.4, rng.uniform(0.1, 0.8)), np.clip(rng.normal(0, 0.6), -1, 1), rng.lognormal(-1.0, 0.5) * np.exp(-at * 0.55))
    kit.save("lake_dive", x * np.minimum((n - np.arange(n)) / (1.2 * RATE), 1)[:, None], -4)


def below():
    """A small lake is far more quiet than the sea: a soft hum, a few bubbles from the mud, and the own movements."""
    n = 30 * RATE
    both = kit.noise(n, 28, 90, 0.9) * kit.swell(n, 4, 0.3)
    x = np.stack([0.7 * kit.noise(n, 28, 110, 0.9) * kit.swell(n, 5, 0.35) + 0.16 * kit.noise(n, 130, 520, 0.8) * kit.swell(n, 11, 0.9) for _ in range(2)], 1) + both[:, None]
    for _ in range(26):
        at, pan, pitch = rng.integers(n), rng.uniform(-0.9, 0.9), rng.uniform(420, 980)
        for k in range(rng.integers(2, 8)):
            kit.add(x, at + int(k * rng.uniform(0.05, 0.14) * RATE), kit.bubble(pitch * rng.uniform(0.85, 1.25), rng.uniform(0.04, 0.08), 0.5), pan, 0.30 * rng.lognormal(-0.4, 0.4))
    kit.save("lake_below", x, -12)


def up():
    """The water runs off, and drops fall back."""
    n = int(3.2 * RATE)
    x, t = np.zeros((n, 2)), np.arange(n) / RATE
    for ear in range(2):
        x[:, ear] += kit.noise(n, 350, 6500, 0.35) * np.exp(-t * 3.6) * np.minimum(t / 0.05, 1) * (0.8 + 0.3 * kit.noise(n, 6, 24))
    for at in np.sort(rng.beta(1.1, 2.4, 170)) * 2.6:
        pitch = rng.lognormal(np.log(1500), 0.4)
        kit.add(x, int(at * RATE), kit.bubble(pitch, rng.uniform(0.02, 0.05), rng.uniform(0.2, 0.9)), rng.uniform(-1, 1), 0.30 * rng.lognormal(-0.5, 0.6))
    kit.save("lake_up", x * np.minimum((n - np.arange(n)) / (0.6 * RATE), 1)[:, None], -8)


def shore():
    """Small waves at the jetty, and wind in the trees."""
    n = 28 * RATE
    x = np.stack([0.5 * kit.noise(n, 220, 2600, 0.7) * np.maximum(kit.swell(n, 9, 0.7), 0.1) for _ in range(2)], 1)
    for _ in range(70):
        at, pan, loud = rng.integers(n), rng.uniform(-1, 1), rng.lognormal(-0.6, 0.5)
        m = int(rng.uniform(0.25, 0.6) * RATE)
        s = np.arange(m) / m
        kit.add(x, at, kit.noise(m, 260, 1700, 0.5) * np.sin(np.pi * s ** 0.6) ** 2, pan, 0.55 * loud)
        for k in range(rng.integers(1, 5)):
            kit.add(x, at + int(rng.uniform(0.05, 0.4) * RATE), kit.bubble(rng.uniform(380, 900), rng.uniform(0.03, 0.07), 0.6), pan, 0.40 * loud)
    kit.save("lake_shore", x, -12)


if __name__ == "__main__":
    steps()
    dive()
    below()
    up()
    shore()
