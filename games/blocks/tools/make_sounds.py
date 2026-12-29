#!/usr/bin/env python3
"""Makes the sounds of the game. Needs numpy. Run it in the folder of the game."""

import wave

import numpy as np

RATE = 48000


def tone(notes, length, decay, bright=0.3):
    """Notes one after the other, each with softer overtones, like a small bell."""
    step = 0.07
    out = np.zeros(int(RATE * (length + step * (len(notes) - 1))))
    t = np.arange(int(RATE * length)) / RATE
    for i, note in enumerate(notes):
        pitch = 440.0 * 2 ** ((note - 69) / 12)
        sound = sum(bright**k * np.sin(2 * np.pi * pitch * (k + 1) * t) * np.exp(-t * decay * (k + 1))
                    for k in range(4))
        start = int(RATE * step * i)
        out[start:start + len(t)] += sound
    return out


def thud(length, pitch, noise):
    t = np.arange(int(RATE * length)) / RATE
    body = np.sin(2 * np.pi * pitch * (t - 0.6 * t**2 / length)) * np.exp(-t * 28)
    grit = np.convolve(np.random.default_rng(1).normal(size=len(t)), np.ones(12) / 12, "same")
    return body + noise * grit * np.exp(-t * 70)


def save(name, sound, peak):
    fade = np.minimum(1, np.arange(len(sound)) / (0.002 * RATE)) * np.minimum(
        1, np.arange(len(sound))[::-1] / (0.01 * RATE))
    sound = sound * fade
    sound = sound / np.abs(sound).max() * peak
    with wave.open(f"sounds/{name}.wav", "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes((sound * 32767).astype("<i2").tobytes())


save("move", tone([76], 0.05, 90), 0.16)
save("turn", tone([81, 88], 0.08, 50), 0.2)
save("lock", thud(0.14, 130, 0.8), 0.45)
save("drop", thud(0.24, 85, 1.6), 0.7)
save("lines", tone([72, 76, 79, 84], 0.5, 9), 0.5)
save("three_lines", tone([72, 76, 79, 84, 88, 91, 96], 0.9, 6), 0.6)
save("level", tone([79, 84, 91], 0.6, 7, 0.45), 0.5)
save("over", tone([67, 63, 60, 55, 48], 0.9, 5, 0.4), 0.5)
