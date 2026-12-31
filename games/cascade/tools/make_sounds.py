#!/usr/bin/env python3
"""Makes the sounds of this game: water that falls, without a seam, and blocks. Needs numpy."""
import pathlib, wave
import numpy as np

RATE = 44100
OUT = pathlib.Path(__file__).resolve().parent.parent / "sounds"
random = np.random.default_rng(7)


def save(name, sound):
    data = (np.clip(sound / np.abs(sound).max() * 0.8, -1, 1) * 32767).astype("<i2")
    with wave.open(str(OUT / name), "wb") as file:
        file.setparams((1, 2, RATE, 0, "NONE", ""))
        file.writeframes(data.tobytes())


def shaped_noise(seconds, loudness):
    """Noise that repeats without a seam, because its spectrum is made for exactly this length."""
    n = int(seconds * RATE)
    f = np.fft.rfftfreq(n, 1 / RATE)
    phases = np.exp(2j * np.pi * random.random(len(f)))
    return np.fft.irfft(loudness(np.maximum(f, 1)) * phases, n)


def water():
    seconds = 8
    n = seconds * RATE
    rush = shaped_noise(seconds, lambda f: f**-0.45 * np.exp(-((60 / f) ** 2)) * np.exp(-f / 9000))
    swell = shaped_noise(seconds, lambda f: np.exp(-((f / 3) ** 2)))
    sound = rush / rush.std() * (1 + 0.15 * swell / swell.std())
    # Bubbles ring, each a bit higher until it is gone.
    for _ in range(900):
        pitch = random.uniform(350, 2200)
        t = np.arange(int(RATE * 30 / pitch)) / RATE
        ring = np.sin(2 * np.pi * pitch * t * (1 + 2 * t)) * np.exp(-t * pitch / 6)
        at = random.integers(n)
        sound[(at + np.arange(len(t))) % n] += ring * random.uniform(0.2, 1.6)
    return sound


def knock(pitch, seconds=0.16):
    t = np.arange(int(seconds * RATE)) / RATE
    sound = sum(np.sin(2 * np.pi * pitch * k * t) * np.exp(-t * d) / k for k, d in ((1, 40), (2.3, 70), (4.1, 120)))
    return sound + 0.4 * random.normal(size=len(t)) * np.exp(-t * 220)


OUT.mkdir(exist_ok=True)
save("water.wav", water())
save("place.wav", knock(190))
save("remove.wav", knock(310))
