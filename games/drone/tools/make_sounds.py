"""Makes every sound of the game. usage: make_sounds.py <project>"""
import pathlib
import sys
import wave

import numpy as np

RATE = 44100
out = pathlib.Path(sys.argv[1]) / "sounds"
rng = np.random.default_rng(7)


def seconds(length):
    return np.arange(int(length * RATE)) / RATE


def noise(length, low, high):
    """Noise between two frequencies, which repeats without a seam."""
    n = int(length * RATE)
    spectrum = np.fft.rfft(rng.standard_normal(n))
    f = np.fft.rfftfreq(n, 1 / RATE)
    spectrum *= 1 / (1 + (f / high) ** 4) * (f / low) ** 2 / (1 + (f / low) ** 2)
    samples = np.fft.irfft(spectrum, n)
    return samples / np.abs(samples).max()


def fade(samples, start=0.004, end=0.05):
    a, b = int(start * RATE), int(end * RATE)
    samples = samples.copy()
    samples[:a] *= np.linspace(0, 1, a)
    samples[-b:] *= np.linspace(1, 0, b)
    return samples


def save(name, samples, peak=0.5):
    samples = samples / np.abs(samples).max() * peak
    with wave.open(str(out / name), "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes((samples * 32767).astype("<i2").tobytes())


# Four motors that are never quite in tune. Whole periods per second make it loop.
t = seconds(2)
motor = np.zeros_like(t)
for base, phase in ((210, 0.1), (212, 1.7), (215, 3.1), (217, 4.4)):
    for k in range(1, 26):
        motor += np.sin(2 * np.pi * base * k * t + phase * k * k) / k**0.75 * (1.6 if k % 3 == 0 else 1)
motor = np.tanh(motor * 0.35) + 0.25 * noise(2, 900, 7000) * (1 + 0.5 * np.sin(2 * np.pi * 212 * t))
save("motor.wav", motor)
save("wind.wav", noise(4, 200, 900) * (1 + 0.25 * np.sin(2 * np.pi * 0.5 * seconds(4))))
t = seconds(10)
swell = sum((0.5 + 0.5 * np.sin(2 * np.pi * f / 10 * t + p)) ** 3 for f, p in ((1, 0), (2, 1), (3, 4)))
save("sea.wav", noise(10, 150, 1400) * (0.35 + 0.5 * swell))


def bell(notes, length, step, decay=6):
    t = seconds(length)
    samples = np.zeros_like(t)
    for i, note in enumerate(notes):
        own = np.maximum(t - i * step, 0)
        on = t >= i * step
        for k, a in ((1, 1), (2, 0.5), (3, 0.18), (4.2, 0.1)):
            samples += on * a * np.sin(2 * np.pi * note * k * own) * np.exp(-own * decay * k**0.5)
    return fade(samples)


save("gate.wav", bell([880, 1318.5], 0.6, 0.06, 8))
save("beep.wav", fade(np.sign(np.sin(2 * np.pi * 660 * seconds(0.12))) * 0.3 + np.sin(2 * np.pi * 660 * seconds(0.12))))
save("go.wav", fade(np.sign(np.sin(2 * np.pi * 1320 * seconds(0.45))) * 0.3 + np.sin(2 * np.pi * 1320 * seconds(0.45)), end=0.2))
save("finish.wav", bell([523.3, 659.3, 784, 1046.5, 1318.5, 1568], 2.2, 0.11, 2.5))
save("miss.wav", bell([311, 233], 0.6, 0.13, 7))
t = seconds(1.1)
crash = noise(1.1, 60, 5000) * np.exp(-t * 9) + 0.6 * np.sin(2 * np.pi * 70 * t * np.exp(-t * 2)) * np.exp(-t * 12)
for _ in range(9):  # pieces that fall down
    at = rng.uniform(0.08, 0.7)
    own = np.maximum(t - at, 0)
    crash += (t >= at) * 0.25 * np.sin(2 * np.pi * rng.uniform(1500, 5200) * own) * np.exp(-own * 60)
save("crash.wav", fade(crash), 0.7)
t = seconds(1.4)
save("splash.wav", fade(noise(1.4, 250, 3500) * np.exp(-t * 4) * np.minimum(t * 40, 1)), 0.6)

# Slow chords for the menu, 32 seconds that loop.
t = seconds(32)
music = np.zeros_like(t)
chords = ((110, 164.8, 220, 277.2, 329.6), (92.5, 138.6, 220, 277.2, 370),
          (73.4, 146.8, 220, 293.7, 370), (82.4, 164.8, 207.7, 246.9, 329.6))
for i, chord in enumerate(chords):
    own = (t - i * 8) % 32
    shape = np.clip(own / 2.5, 0, 1) * np.clip((10.5 - own) / 2.5, 0, 1)
    for j, note in enumerate(chord):
        for detune in (-0.12, 0.1):
            f = round((note + detune) * 32) / 32  # whole periods
            for k in range(1, 7):
                music += shape * np.sin(2 * np.pi * f * k * t + j + k) / k**1.7 * 0.5
    for step in range(16):  # a quiet arpeggio
        note = chord[1 + step * 3 % 4] * 2
        hit = (t - i * 8 - step * 0.5) % 32
        music += 0.7 * np.sin(2 * np.pi * note * hit) * np.exp(-hit * 3.2) * np.minimum(hit * 200, 1)
save("music.wav", music, 0.45)
