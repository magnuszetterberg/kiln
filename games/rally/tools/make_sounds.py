"""Makes every sound of the game. usage: make_sounds.py <project> <folder from make_voice.py>"""
import pathlib
import sys
import wave

import numpy as np

RATE = 44100
out = pathlib.Path(sys.argv[1]) / "sounds"
rng = np.random.default_rng(3)


def seconds(length):
    return np.arange(int(length * RATE)) / RATE


def band(samples, low, high, rate=RATE):
    """Keeps what is between two frequencies. The result still loops."""
    f = np.fft.rfftfreq(len(samples), 1 / rate)
    keep = 1 / np.sqrt(1 + (f / high) ** 6) * (f / low) ** 3 / np.sqrt(1 + (f / low) ** 6)
    return np.fft.irfft(np.fft.rfft(samples) * keep, len(samples))


def noise(length, low, high):
    samples = band(rng.standard_normal(int(length * RATE)), low, high)
    return samples / np.abs(samples).max()


def save(name, samples, peak=0.5, rate=RATE):
    samples = samples / np.abs(samples).max() * peak
    with wave.open(str(out / name), "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(rate)
        file.writeframes((samples * 32767).astype("<i2").tobytes())


def fade(samples, start=0.003, end=0.05):
    a, b = int(start * RATE), int(end * RATE)
    samples = samples.copy()
    samples[:a] *= np.linspace(0, 1, a)
    samples[-b:] *= np.linspace(1, 0, b)
    return samples


# --- The engine at 4500 turns per minute: 4 cylinders fire 150 times per second ---------------------
t = seconds(2)
fire = 150.0
pulse = np.zeros_like(t)
uneven = 1 + 0.10 * np.sin(2 * np.pi * fire / 4 * t) + 0.07 * np.sin(2 * np.pi * fire / 2 * t + 1)
for shift, strength in ((0, 1.0), (0.25, 0.86), (0.5, 1.06), (0.75, 0.9)):
    phase = (t * fire / 4 + shift) % 1  # one turn of all four cylinders
    pulse += strength * np.exp(-phase * 26) * np.sin(2 * np.pi * phase * 9.0)
rumble = sum(np.sin(2 * np.pi * fire / 2 * k * t + k * k) / k ** a for k, a in ((1, 0.6), (2, 0.2), (3, 0.9), (4, 0.5), (6, 0.7), (8, 0.8)))
rasp = noise(2, 900, 6500) * np.exp(-((t * fire) % 1) * 4)
load = np.tanh((pulse * 2.2 + rumble * 0.45) * uneven * 1.5) + rasp * 0.42
save("engine_load.wav", band(load, 60, 7500))
coast = np.tanh((pulse * 1.0 + rumble * 0.55) * uneven) + rasp * 0.10
save("engine_coast.wav", band(coast, 50, 1700))
save("turbo.wav", (np.sin(2 * np.pi * 3150 * t + 1.5 * np.sin(2 * np.pi * 7 * t)) + 0.4 * noise(2, 2500, 5000)) * 1.0, 0.3)
t = seconds(0.5)
save("blowoff.wav", fade(noise(0.5, 1200, 7000) * np.exp(-t * 9) * (1 + 0.6 * np.sin(2 * np.pi * (26 - 12 * t) * t))), 0.4)
t = seconds(0.28)
for i in range(3):
    save(f"pop_{i + 1}.wav", fade(np.tanh(3 * (noise(0.28, 90, 2600 - i * 500) * np.exp(-t * (34 + i * 8)) + np.sin(2 * np.pi * (82 + 14 * i) * t) * np.exp(-t * 30)))), 0.6)
t = seconds(0.09)
save("shift.wav", fade(noise(0.09, 300, 3000) * np.exp(-t * 60) + 0.7 * np.sin(2 * np.pi * 190 * t) * np.exp(-t * 55), end=0.02), 0.5)

# --- The road -----------------------------------------------------------------------------------------


def stones(length, rate_per_second, low, high):
    """Many small hits, which loop."""
    n = int(length * RATE)
    samples = np.zeros(n)
    for _ in range(int(length * rate_per_second)):
        size = int(RATE * rng.uniform(0.002, 0.012))
        hit = rng.standard_normal(size) * np.exp(-np.arange(size) / size * 5) * rng.uniform(0.2, 1) ** 2
        at = rng.integers(n)
        index = (at + np.arange(size)) % n
        samples[index] += hit
    samples = band(samples, low, high)
    return samples / np.abs(samples).max()


save("gravel.wav", stones(3, 900, 250, 5000) + 0.35 * noise(3, 90, 700), 0.5)
save("slide.wav", stones(3, 2600, 500, 6500) + 0.8 * noise(3, 500, 3500), 0.5)
save("wind.wav", noise(4, 150, 800))
t = seconds(0.8)
save("hit.wav", fade(np.tanh(2.5 * (noise(0.8, 60, 1800) * np.exp(-t * 14) + np.sin(2 * np.pi * 62 * t) * np.exp(-t * 13))) + 0.25 * noise(0.8, 1800, 6000) * np.exp(-t * 7)), 0.7)
t = seconds(0.45)
save("thud.wav", fade(np.sin(2 * np.pi * (75 - 40 * t) * t) * np.exp(-t * 13) + 0.4 * noise(0.45, 80, 900) * np.exp(-t * 22)), 0.6)

# --- People and signals -------------------------------------------------------------------------------
t = seconds(6)
crowd = np.zeros_like(t)
for _ in range(70):  # voices that call at different times
    base = rng.uniform(170, 520)
    start, long_ = rng.uniform(0, 6), rng.uniform(0.35, 1.3)
    own = (t - start) % 6
    shape = np.where(own < long_, np.sin(np.pi * np.clip(own / long_, 0, 1)) ** 0.7, 0)
    glide = base * (1 + 0.18 * np.sin(np.pi * np.clip(own / long_, 0, 1)))
    turns = 2 * np.pi * np.cumsum(glide) / RATE
    vowel = rng.uniform(0.5, 1.2)
    crowd += shape * sum(np.sin(k * turns + k) * np.exp(-((k * base - 900 * vowel) / 700) ** 2) for k in range(1, 9)) * rng.uniform(0.3, 1)
save("crowd.wav", crowd / np.abs(crowd).max() + 0.12 * noise(6, 600, 3000), 0.45)
tone = lambda f, length: np.sin(2 * np.pi * f * seconds(length)) + 0.3 * np.sin(2 * np.pi * 3 * f * seconds(length))
save("beep.wav", fade(tone(700, 0.16)))
save("go.wav", fade(tone(1400, 0.5), end=0.2))
save("click.wav", fade(tone(980, 0.05), end=0.03), 0.3)
t = seconds(0.7)
save("split.wav", fade(tone(880, 0.7) * np.exp(-t * 7) + np.where(t > 0.12, tone(1318, 0.7) * np.exp(-(t - 0.12) * 7), 0)), 0.45)

# --- Music for the menu: 16 bars at 132 beats per minute ----------------------------------------------
beat = 60 / 132
total = int(round(64 * beat * RATE))
t = np.arange(total) / RATE
music = np.zeros(total)


def add(samples, at, volume=1.0):
    index = (int(at * RATE) + np.arange(len(samples))) % total
    music[index] += samples * volume


own = seconds(0.4)
kick = np.sin(2 * np.pi * (48 * own + 9 * (1 - np.exp(-own * 28)))) * np.exp(-own * 9)
own = seconds(0.08)
hat = band(rng.standard_normal(len(own)), 6000, 12000) * np.exp(-own * 60)
own = seconds(0.25)
clap = band(rng.standard_normal(len(own)), 900, 5000) * np.exp(-own * 18)
own = seconds(beat / 2)
roots = [41.2, 41.2, 49.0, 36.7]
scale = [1, 1.5, 2, 2.378, 3, 2, 2.378, 1.5]
for bar in range(16):
    root = roots[bar // 2 % 4]
    for step in range(4):
        at = (bar * 4 + step) * beat
        if bar % 8 != 7 or step < 2:
            add(kick, at, 1.0)
        add(hat, at + beat / 2, 0.30)
        if bar >= 4:
            add(hat, at + beat / 4, 0.12)
            add(hat, at + 3 * beat / 4, 0.12)
        if step % 2 and bar >= 2:
            add(clap, at, 0.45)
    for step in range(8):
        note = root * (2 if step % 8 == 6 else 1)
        saw = sum(np.sin(2 * np.pi * note * k * own) / k for k in range(1, 14))
        add(np.tanh(saw * 1.2) * np.exp(-own * 7) * np.minimum(own * 400, 1), (bar * 4 + step * 0.5) * beat, 0.42)
    if bar >= 4:
        for step in range(16):
            note = root * 8 * scale[(step * 3 + bar) % 8]
            tone_ = (np.sin(2 * np.pi * note * own) + 0.4 * np.sin(4 * np.pi * note * own)) * np.exp(-own * 14) * np.minimum(own * 300, 1)
            add(tone_, (bar * 4 + step * 0.25) * beat, 0.13)
            add(tone_, (bar * 4 + step * 0.25 + 0.75) * beat, 0.06)
save("music.wav", np.tanh(music * 0.8), 0.45)

# --- The co-driver, as heard over an intercom ----------------------------------------------------------
for path in sorted(pathlib.Path(sys.argv[2]).glob("*.wav")):
    with wave.open(str(path)) as file:
        rate = file.getframerate()
        voice = np.frombuffer(file.readframes(file.getnframes()), "<i2").astype(float) / 32768
    loud = np.flatnonzero(np.abs(voice) > 0.02)
    voice = voice[max(0, loud[0] - 200):loud[-1] + 900]
    voice = band(voice, 280, 3600, rate)
    voice = np.tanh(voice / np.abs(voice).max() * 2.6)
    save(f"notes/{path.name}", voice, 0.62, rate)
