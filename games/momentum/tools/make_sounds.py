"""Makes the music and every sound effect from nothing but oscillators and noise.
usage: make_sounds.py [music|effects] [--levels]  (needs numpy, and ffmpeg for the .ogg)

The music has 150 beats per minute. One beat is 24 ticks of the game, so the director can cut on every beat exactly."""
import pathlib
import subprocess
import sys
import wave

import numpy as np

RATE = 48000
BEAT = 0.4
LENGTH = 182 * BEAT
LEVELS = {"drums": 0.52, "music": 0.66, "bass": 0.72, "air": 0.95, "hits": 0.38}
# Decibels by beat: the quiet parts are quiet, so that the loud ones hit
VOLUME = ((0, -7), (14, -5), (16, -3), (32, -3), (56, -0.5), (61.9, 0), (62, -4), (63.9, -2), (64, 0), (95.9, 0), (96, -4),
          (108, -3), (111.9, 0), (147.9, 0), (148, -4), (151.9, 0), (182, 0))
out = pathlib.Path(__file__).parent.parent / "sounds"
rng = np.random.default_rng(8)


def time(length):
    return np.arange(int(round(length * RATE))) / RATE


def shaped(samples, response):
    """Filters by a function of frequency. The padding keeps the end from wrapping around to the start."""
    size = len(samples) + RATE // 10
    f = np.fft.rfftfreq(size, 1 / RATE)
    return np.fft.irfft(np.fft.rfft(samples, size) * response(f), size)[:len(samples)]


def low(samples, cut, order=4):
    return shaped(samples, lambda f: 1 / np.sqrt(1 + (f / cut) ** (2 * order)))


def high(samples, cut, order=3):
    return shaped(samples, lambda f: (f / cut) ** order / np.sqrt(1 + (f / cut) ** (2 * order)))


def without_third(samples, base):
    """Takes out every fifth harmonic of a distorted sound. It is a major third, and out of tune with minor chords."""
    def response(f):
        nearest = np.maximum(1, np.round(f / (5 * base))) * 5 * base
        return 1 - 0.97 * np.exp(-((f / nearest - 1) / 0.022) ** 4)
    return shaped(samples, response)


def noise(length, lowest, highest):
    samples = low(high(rng.standard_normal(len(time(length))), lowest), highest)
    return samples / np.abs(samples).max()


def decay(length, speed, attack=0.002):
    t = time(length)
    return np.exp(-t * speed) * np.minimum(1, t / attack) * np.minimum(1, (length - t) / 0.01)


def sweep(length, start, end, speed):
    pitch = end + (start - end) * np.exp(-time(length) * speed)
    return np.sin(2 * np.pi * np.cumsum(pitch) / RATE)


NAMES = {name: i for i, name in enumerate(("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"))}


def pitch(note):
    return 440 * 2 ** ((NAMES[note[:-1]] + 12 * (int(note[-1]) + 1) - 69) / 12)


def saw(f, length, cut, detune=0.0, voices=1, sharp=0.0):
    """A sawtooth from its harmonics, with a lowpass that may move: cut is a number, or an array over time."""
    t = time(length)
    cut = np.broadcast_to(np.asarray(cut, dtype=float), t.shape)
    result = np.zeros_like(t)
    shifts = np.linspace(-detune, detune, voices) if voices > 1 else [0.0]
    for shift in shifts:
        base = f * (1 + shift)
        # Each harmonic is the one before, turned by one more step. That is much faster than a sine for each
        step = np.exp(2j * np.pi * (base * t + rng.random())).astype(np.complex64)
        turned = np.ones_like(step)
        for k in range(1, int(min(60, cut.max() * 2.2 / base, 18000 / base)) + 1):
            turned *= step
            x = (k * base / cut).astype(np.float32)
            gain = 1 / np.sqrt(1 + x ** 6)
            if sharp:
                gain *= 1 + sharp * np.exp(-((x - 1) / 0.25) ** 2)
            result += turned.imag * gain / k
    return result / np.sqrt(len(shifts))


def room(samples, seconds, bright=6000, wet=1.0):
    """Reverb: the sound in a hall made of fading noise, different on each side."""
    t = time(seconds)
    sides = []
    for _ in range(2):
        hall = low(rng.standard_normal(len(t)), bright, 1) * np.exp(-t * 6.9 / seconds) * np.minimum(1, t / 0.015)
        hall /= np.sqrt((hall ** 2).sum())
        size = len(samples) + len(hall)
        sides.append(np.fft.irfft(np.fft.rfft(samples, size) * np.fft.rfft(hall, size), size)[:len(samples)] * wet)
    return np.stack(sides)


class Track:
    def __init__(self):
        self.sound = np.zeros((2, int(LENGTH * RATE)))

    def add(self, beat, samples, gain=1.0, pan=0.0):
        at = int(round(beat * BEAT * RATE))
        samples = np.atleast_2d(samples)
        if len(samples) == 1:
            samples = np.concatenate([samples * np.sqrt(0.5 - pan / 2), samples * np.sqrt(0.5 + pan / 2)]) * np.sqrt(2)
        skip = max(0, -at)
        end = min(self.sound.shape[1], at + samples.shape[1])
        if end > at + skip:
            self.sound[:, at + skip:end] += samples[:, skip:end - at] * gain


def save(name, samples, peak=0.5):
    samples = np.atleast_2d(samples)
    samples = samples / np.abs(samples).max() * peak
    with wave.open(str(out / name), "wb") as file:
        file.setnchannels(len(samples))
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes((samples.T * 32767).astype("<i2").tobytes())


# --- Drums ---------------------------------------------------------------------------------------------------
KICK = np.tanh((sweep(0.42, 210, 47, 34) * decay(0.42, 7.5) + noise(0.42, 2500, 9000) * decay(0.42, 240) * 0.35) * 2.1) * 0.95
SNARE = np.tanh((noise(0.38, 1100, 9500) * decay(0.38, 13) * 1.1 + sweep(0.38, 330, 185, 40) * decay(0.38, 20) + noise(0.38, 180, 900) * decay(0.38, 26) * 0.7) * 1.9)
CLAP = sum(np.pad(noise(0.25, 900, 6500) * decay(0.25, 26), (int(d * RATE), 0))[:int(0.25 * RATE)] for d in (0, 0.011, 0.023))
HAT = noise(0.05, 8000, 16000) * decay(0.05, 95)
OPEN = noise(0.28, 7000, 15000) * decay(0.28, 13)
TICK = (np.sin(2 * np.pi * 2350 * time(0.05)) + 0.6 * np.sin(2 * np.pi * 3710 * time(0.05))) * decay(0.05, 130, 0.0005) + noise(0.05, 3000, 9000) * decay(0.05, 300, 0.0005) * 0.7
CRASH = noise(2.6, 3500, 15000) * decay(2.6, 1.9)


def taiko(f, length=0.9):
    return np.tanh((sweep(length, f * 2.1, f, 24) * decay(length, 5.5) + noise(length, 150, 1500) * decay(length, 34) * 0.55) * 1.7)


def boom(length=3.6, start=95, end=27):
    return np.tanh((sweep(length, start, end, 5) * decay(length, 1.5) + low(noise(length, 25, 260), 200) * decay(length, 3.2) * 0.7 + noise(length, 400, 5000) * decay(length, 19) * 0.5) * 1.8)


def braam(root, length, bright=1700):
    """The brass of film trailers: many detuned saws that open, and are driven hard."""
    t = time(length)
    cut = 130 + bright * np.minimum(1, t / 0.07) * np.exp(-t * 1.15)
    sound = sum(saw(f, length, cut, 0.007, 5, 0.5) * g for f, g in ((root / 2, 0.8), (root, 1.0), (root * 1.4983, 0.5), (root * 2, 0.35)))
    return without_third(np.tanh(sound * 1.1), root) * np.minimum(1, t / 0.012) * np.minimum(1, (length - t) / 0.25)


def riser(beats, start=300, end=9000):
    """Noise only: a tone that slides up would be out of tune with every chord on its way."""
    length = beats * BEAT
    t = time(length) / length
    hiss = rng.standard_normal(len(t))
    stages = [low(high(hiss, c * 0.6), c * 1.5) for c in np.geomspace(start, end, 7)]
    where = t * 6
    sound = sum(s / np.abs(s).max() * np.clip(1 - np.abs(where - i), 0, 1) for i, s in enumerate(stages))
    beat = 0.72 + 0.28 * np.sin(2 * np.pi * t * beats * (1 + t * 3))
    return sound * 1.15 * t ** 1.8 * beat


def bell(f, length=2.4):
    t = time(length)
    return sum(np.sin(2 * np.pi * f * m * t) * np.exp(-t * d) * g for m, d, g in ((1, 1.7, 1), (2, 2.6, 0.45), (3, 4.2, 0.24), (4, 9, 0.12))) * np.minimum(1, t / 0.003)


def reversed_swell(beats):
    length = beats * BEAT
    return (noise(length, 900, 11000) * decay(length, 4.5 / length * 1.4))[::-1]


def make_music():
    # --- The arrangement --------------------------------------------------------------------------------------------
    drums, music, bass, air, hits = Track(), Track(), Track(), Track(), Track()
    kicks = []


    def kick(beat, gain=1.0):
        drums.add(beat, KICK, gain)
        kicks.append((beat, gain))


    CHORDS = {"Dm": ("D3", "F3", "A3", "D4"), "Bb": ("A#2", "F3", "A#3", "D4"), "F": ("C3", "F3", "A3", "C4"), "C": ("C3", "E3", "G3", "C4"),
              "Gm": ("G2", "D3", "G3", "A#3"), "A": ("A2", "E3", "A3", "C#4"), "D": ("D3", "F#3", "A3", "D4")}
    ROOTS = {"Dm": "D1", "Bb": "A#0", "F": "F1", "C": "C1", "Gm": "G0", "A": "A0", "D": "D1"}
    BRASS = {"Dm": "D2", "Bb": "A#1", "F": "F2", "C": "C2", "Gm": "G1", "A": "A1", "D": "D2"}
    THIRDS = {"Dm": 3, "Bb": 4, "F": 4, "C": 4, "Gm": 3, "A": 4, "D": 4}
    # Half steps down from the root to the next note of the key, which is D minor
    BELOW = {"Dm": 2, "Bb": 1, "F": 1, "C": 2, "Gm": 2, "A": 2}


    def shift(note, half_steps):
        index = NAMES[note[:-1]] + 12 * int(note[-1]) + half_steps
        return list(NAMES)[index % 12] + str(index // 12)


    def pad(beat, beats, chord, cut_start, cut_end, gain):
        length = beats * BEAT + 0.5
        t = time(length)
        cut = cut_start * (cut_end / cut_start) ** np.minimum(1, t / (beats * BEAT))
        edge = np.minimum(1, t / 0.35) * np.minimum(1, (length - t) / 0.5)
        for i, note in enumerate(CHORDS[chord]):
            music.add(beat, saw(pitch(note), length, cut, 0.006, 4) * edge, gain * 0.5, (-0.6, 0.35, -0.25, 0.6)[i])


    # 0-16: a single drone, and a clock
    drone_t = time(18 * BEAT)
    drone = (np.sin(2 * np.pi * pitch("D1") * drone_t) + 0.35 * saw(pitch("D2"), 18 * BEAT, 160 + 240 * (drone_t / drone_t[-1]) ** 2, 0.004, 3)) * np.minimum(1, drone_t / 2.5) * np.minimum(1, (18 * BEAT - drone_t) / 0.8)
    bass.add(0, drone, 0.30)
    for beat, gain in ((0, 0.55), (4, 0.5), (8, 0.7), (12, 0.6)):
        hits.add(beat, boom(), gain)
        air.add(beat - 2, reversed_swell(2), 0.10 + beat * 0.006, 0.4 if beat % 8 else -0.4)
    for beat in np.arange(4, 16, 1):
        drums.add(beat, TICK, 0.12 + 0.01 * beat, -0.3 if beat % 2 else 0.3)
    for beat, note in ((2, "A4"), (6, "D5"), (9, "F5"), (10, "E5"), (12, "D5"), (13.5, "A4")):
        air.add(beat, bell(pitch(note)), 0.13, rng.uniform(-0.5, 0.5))
    pad(8, 8, "Dm", 180, 700, 0.10)

    # 16-32: the ball rolls
    CLIMB = ("Dm", "Dm", "Bb", "Bb", "Dm", "Dm", "F", "C", "Dm", "Bb", "Gm", "A")  # one for each bar of four beats
    for step in range(32, 128):
        beat = step / 2
        if beat >= 62:
            break
        chord = CLIMB[int(beat - 16) // 4]
        third = THIRDS[chord]
        note = shift(BRASS[chord], (0, 0, 7, 0, 12, 0, 7, third)[step % 8])
        progress = (beat - 16) / 46
        cut = 240 + 2400 * progress ** 1.6
        length = 0.19
        bass.add(beat, np.tanh(saw(pitch(note), length, cut * np.exp(-time(length) * 7) + 90, 0.004, 3, 1.0) * 1.6) * decay(length, 5), 0.24 + 0.10 * progress)
    for beat in np.arange(16, 62, 0.25):
        accent = 1.0 if beat % 1 == 0 else 0.45
        drums.add(beat, TICK if beat < 32 else HAT, (0.15 if beat < 32 else 0.13) * accent * (0.8 + 0.4 * rng.random()), 0.35 * np.sin(beat * 2.2))
    for beat in range(16, 32, 4):
        kick(beat, 0.7)
        drums.add(beat + 2.5, taiko(74), 0.35, -0.2)
    for i, chord in enumerate(CLIMB):
        pad(16 + i * 4, 4 if i < 11 else 2, chord, 260 + 110 * i, 370 + 170 * i, 0.10 + 0.008 * i)

    # 32-56: dominoes, clockwork, and the cradle
    for bar in range(8, 14):
        at = bar * 4
        for beat, gain in ((0, 1.0), (1.5, 0.6), (2.75, 0.55)):
            kick(at + beat, gain * 0.85)
        for beat, f, gain, pan in ((0, 62, 0.6, 0), (0.75, 92, 0.35, -0.5), (1.5, 82, 0.42, 0.5), (2.25, 92, 0.3, -0.4), (3, 74, 0.5, 0.2), (3.5, 105, 0.35, 0.6), (3.75, 118, 0.3, -0.6)):
            drums.add(at + beat, taiko(f), gain * (0.6 + 0.06 * (bar - 8)), pan)
        drums.add(at + 2, SNARE, 0.42)
    for step in range(0, 24 * 4):
        beat = 32 + step / 4
        progress = step / 96
        length = 0.28
        air.add(beat, saw(pitch(shift(CHORDS[CLIMB[4 + step // 16]][(step * 3 + step // 8) % 4], 12)), length, 500 + 4200 * progress * np.exp(-time(length) * 9) + 200, 0.003, 2) * decay(length, 13), 0.06 + 0.05 * progress, 0.6 * np.sin(step * 1.1))

    # 56-64: the climb, and then nothing
    hits.add(46, riser(16), 0.42)
    for beat in np.concatenate([np.arange(56, 58, 0.5), np.arange(58, 60, 0.25), np.arange(60, 62, 0.125)]):
        drums.add(beat, SNARE, 0.16 + 0.06 * (beat - 56), 0.2 * np.sin(beat * 5))
    for beat in np.arange(56, 62, 1):
        kick(beat, 0.8)
    hits.add(62, boom(1.5, 70, 30), 0.35)
    air.add(62, bell(pitch("D6"), 1.2), 0.10)
    hits.add(62.2, reversed_swell(1.8), 0.34)


    # 64-96: the first drop, in half time
    def growl(note, length, wobble, gain, beat):
        t = time(length)
        cut = 170 + 1900 * (0.5 - 0.5 * np.cos(2 * np.pi * t / (BEAT / wobble))) ** 1.4 if wobble else 260 + 2600 * np.exp(-t * 9)
        f = pitch(note)
        dirty = np.tanh(saw(f * 2, length, cut, 0.009, 4, 1.4) * 2.6)
        dirty = high(np.tanh(dirty + 0.4 * saw(f * 4, length, cut * 1.4, 0.006, 2)), 110)
        dirty = without_third(dirty, f * 2)
        clean = np.sin(2 * np.pi * f * t) + 0.35 * np.sin(4 * np.pi * f * t)
        edge = np.minimum(1, t / 0.004) * np.minimum(1, (length - t) / 0.02)
        bass.add(beat, (dirty * 0.42 + np.tanh(clean * 1.4) * 0.75) * edge, gain)


    RIFF = ((0, 0.7, "root", 0), (0.75, 0.22, "root", 0), (1, 0.45, "up", 2), (1.5, 0.45, "root", 0), (2, 0.95, "root", 3), (3, 0.22, "up", 0), (3.25, 0.22, "root", 0), (3.5, 0.45, "low", 4))


    DROP = ("Dm", "Dm", "Bb", "C", "Dm", "F", "Gm", "A")
    for i, chord in enumerate(DROP):
        at = 64 + i * 4
        root = shift(ROOTS[chord], 12 if pitch(ROOTS[chord]) < 33 else 0)
        for beat, beats, which, wobble in RIFF:
            growl(shift(root, {"root": 0, "up": THIRDS[chord], "low": -BELOW[chord]}[which]), beats * BEAT, wobble, 0.56, at + beat)
        for beat, gain in ((0, 1.0), (0.75, 0.75), (1.5, 0.8), (2.5, 0.7), (3.5, 0.85)):
            kick(at + beat, gain)
        for beat in (2,):
            drums.add(at + beat, SNARE, 0.92)
            drums.add(at + beat, CLAP, 0.35)
        if i % 2:
            for beat in (3.25, 3.5, 3.75):
                drums.add(at + beat, SNARE, 0.35)
        for beat in np.arange(0, 4, 0.25):
            drums.add(at + beat, HAT, 0.20 if beat % 0.5 else 0.30, 0.4 * np.sin(beat * 3))
        drums.add(at + 1, OPEN, 0.2, 0.3)
        drums.add(at + 3, OPEN, 0.2, -0.3)
        for beat, f in ((0, 62), (1.25, 92), (1.75, 82), (3, 74)):
            drums.add(at + beat, taiko(f), 0.42, 0.3 * np.sin(beat * 7))
        pad(at, 4, chord, 900, 2600, 0.13)
        for step in range(16):
            length = 0.22
            note = CHORDS[chord][(step * 3) % 4]
            air.add(at + step / 4, saw(pitch(shift(note, 12)), length, 3800 * np.exp(-time(length) * 10) + 300, 0.004, 2) * decay(length, 14), 0.075, 0.7 * np.sin(step * 1.7))
    for beat in (64, 72, 80, 88):
        hits.add(beat, boom(), 0.85)
        drums.add(beat, CRASH, 0.30, 0.2)
        hits.add(beat, braam(pitch(BRASS[DROP[(beat - 64) // 4]]), 3.0), 0.46)
    for beat in (68, 70, 74, 76, 78, 84):
        hits.add(beat, boom(1.6, 85, 32), 0.45)
    hits.add(94, reversed_swell(2), 0.35)

    # 96-112: time stands still
    hits.add(96, boom(5.0, 80, 24), 0.9)
    for i, chord in enumerate(("Dm", "Bb", "F", "A")):
        pad(96 + i * 4, 4, chord, 500 + 100 * i, 900 + 700 * i, 0.17)
        length = 4 * BEAT + 0.2
        t = time(length)
        bass.add(96 + i * 4, np.sin(2 * np.pi * pitch(shift(ROOTS[chord], 12)) * t) * np.minimum(1, t / 0.05) * np.minimum(1, (length - t) / 0.2), 0.30)
    for beat, note in ((96, "D5"), (97, "A5"), (98, "F5"), (99.5, "E5"), (100, "D5"), (101, "A#5"), (102, "A5"), (103.5, "F5"), (104, "C6"), (105, "A5"), (106, "F5"), (107.5, "G5"), (108, "A5"), (109, "C#6"), (110, "E6"), (111, "A6")):
        air.add(beat, bell(pitch(note), 3.0), 0.22, 0.6 * np.sin(beat * 1.9))
    for beat in np.arange(100, 111, 1):
        drums.add(beat, TICK, 0.14, -0.4 if beat % 2 else 0.4)
    hits.add(102, riser(9.5), 0.50)
    for beat in np.concatenate([np.arange(108, 110, 0.5), np.arange(110, 111.5, 0.25)]):
        drums.add(beat, SNARE, 0.15 + 0.09 * (beat - 108))
        drums.add(beat, taiko(74), 0.3)

    # 112-148: the second drop, at full speed
    SECOND = ("Dm", "Bb", "F", "C", "Dm", "Bb", "Gm", "A", "Dm")
    WHEN = (0, 0.75, 1.5, 2.5, 3, 3.5, 4)
    # The same shape over every chord, from its own notes
    MELODY = {"Dm": ("A4", "A4", "D5", "F5", "E5", "D5"), "Bb": ("A#4", "A#4", "D5", "F5", "D5", "C5"), "F": ("A4", "A4", "C5", "F5", "E5", "C5"),
              "C": ("G4", "G4", "C5", "E5", "D5", "C5"), "Gm": ("G4", "G4", "A#4", "D5", "C5", "A#4"), "A": ("A4", "A4", "C#5", "E5", "D5", "C#5")}
    for i, chord in enumerate(SECOND):
        at = 112 + i * 4
        root = shift(ROOTS[chord], 12 if pitch(ROOTS[chord]) < 33 else 0)
        fast = at >= 136
        for beat in np.arange(0, 4, 0.5 if fast and at >= 144 else 1):
            kick(at + beat, 1.0)
        for beat in (1, 3):
            drums.add(at + beat, SNARE, 0.85)
            drums.add(at + beat, CLAP, 0.35)
        for step in range(16):
            beat = step / 4
            if step % 4:
                growl(root if step % 8 != 7 else shift(root, 12), 0.092, 0, 0.44, at + beat)
            drums.add(at + beat, HAT, 0.18 if step % 2 else 0.26, 0.4 * np.sin(step))
            length = 0.2
            note = CHORDS[chord][(step * 3 + step // 4) % 4]
            air.add(at + beat, saw(pitch(shift(note, 12)), length, 5200 * np.exp(-time(length) * 9) + 300, 0.004, 2) * decay(length, 13), 0.085, 0.7 * np.sin(step * 1.7))
        for beat in np.arange(0.5, 4, 1):
            drums.add(at + beat, OPEN, 0.20, 0.25)
        pad(at, 4, chord, 1200, 3400, 0.14)
        for beat, after, note in zip(WHEN, WHEN[1:], MELODY[chord]):
            length = (after - beat) * BEAT
            t = time(length)
            lead = saw(pitch(note), length, 2600 + 1500 * np.exp(-t * 6), 0.006, 5, 0.3) * np.minimum(1, t / 0.01) * np.minimum(1, (length - t) / 0.04)
            music.add(at + beat, lead, 0.17)
    for beat in (112, 116, 120, 124, 132, 136, 140, 144):
        hits.add(beat, boom(2.2), 0.7)
        drums.add(beat, CRASH, 0.24, -0.2)
    for beat in (112, 116, 120):
        hits.add(beat, braam(pitch(BRASS[SECOND[(beat - 112) // 4]]), 2.4), 0.46)
    for beat in np.arange(136, 146, 1):
        hits.add(beat, braam(pitch(shift(BRASS[SECOND[int(beat - 112) // 4]], 12 * int(beat % 2))), 0.30, 2600), 0.30)
    for beat in np.arange(144, 148, 0.125):
        drums.add(beat, SNARE, 0.14 + 0.09 * (beat - 144))
    hits.add(138, riser(10), 0.50)

    # 148-152: the ball falls. 152: it lands
    air.add(148, bell(pitch("A6"), 2.0), 0.14)
    hits.add(148, boom(1.7, 60, 30), 0.35)
    hits.add(148.5, reversed_swell(3.45), 0.46)
    hits.add(152, boom(6.0, 110, 24), 1.15)
    hits.add(152, braam(pitch("D2"), 5.0, 1300), 0.55)
    drums.add(152, CRASH, 0.40)
    kick(152, 1.0)
    for beat, beats, chord, a, b in ((152, 8, "D", 1500, 700), (160, 12, "D", 700, 180)):
        pad(beat, beats, chord, a, b, 0.17 if beat == 152 else 0.12)
    for beat, note in ((154, "A4"), (155, "D5"), (156, "F#5"), (158, "E5"), (159, "D5"), (160, "A5"), (164, "F#5"), (166, "D6")):
        air.add(beat, bell(pitch(note), 3.4), 0.20, 0.5 * np.sin(beat * 1.3))
    t = time(18 * BEAT)
    bass.add(152, np.sin(2 * np.pi * pitch("D1") * t) * np.exp(-t * 0.35) * np.minimum(1, (18 * BEAT - t) / 0.5), 0.30)

    # --- The mix ----------------------------------------------------------------------------------------------------
    duck = np.ones(int(LENGTH * RATE))
    for beat, gain in kicks:
        at = int(round(beat * BEAT * RATE))
        t = time(0.26)[:len(duck) - at]
        duck[at:at + len(t)] = np.minimum(duck[at:at + len(t)], 1 - 0.72 * gain * np.exp(-(t / 0.11) ** 2))
    music_wet = music.sound + np.concatenate([room(music.sound.mean(0), 2.2, 5000, 0.35)])
    air_wet = air.sound + room(air.sound.mean(0), 3.2, 7000, 0.75)
    hits_wet = hits.sound + room(high(hits.sound.mean(0), 90), 2.8, 4500, 0.45)
    drums_wet = drums.sound + room(high(drums.sound.mean(0), 260), 0.9, 6500, 0.22)
    stems = {"drums": drums_wet * LEVELS["drums"], "music": music_wet * LEVELS["music"] * duck, "bass": bass.sound * LEVELS["bass"] * duck,
             "air": air_wet * LEVELS["air"] * (0.4 + 0.6 * duck), "hits": hits_wet * LEVELS["hits"] * (0.35 + 0.65 * duck)}
    if "--levels" in sys.argv:
        print("beats    " + "".join(f"{name:>8}" for name in stems))
        for a, b in ((0, 16), (16, 32), (32, 56), (56, 62), (62, 64), (64, 96), (96, 112), (112, 136), (136, 148), (148, 152), (152, 168)):
            part = slice(int(a * BEAT * RATE), int(b * BEAT * RATE))
            print(f"{a:>3}-{b:<5}" + "".join(f"{20 * np.log10(np.sqrt((stem[:, part] ** 2).mean()) + 1e-9):8.1f}" for stem in stems.values()))
    where, volume = zip(*VOLUME)
    mix = sum(stems.values()) * 10 ** (np.interp(time(LENGTH) / BEAT, where, volume) / 20)
    mix = np.stack([high(side, 24) for side in mix])
    fade = np.minimum(1, (LENGTH - time(LENGTH)) / 3.5)
    mix *= fade
    # A limiter that looks ahead, so that loud moments do not crackle
    level = np.abs(mix).max(0)
    block = RATE // 200
    peaks = np.array([level[i:i + block].max() for i in range(0, len(level), block)])
    peaks = np.array([peaks[max(0, i - 3):i + 4].max() for i in range(len(peaks))])
    gain = np.minimum(1, 0.80 / np.maximum(peaks * 1.25, 1e-6))
    gain = np.convolve(np.pad(gain, 4, mode="edge"), np.ones(9) / 9, mode="valid")
    mix *= 1.25 * np.interp(np.arange(len(level)), np.arange(len(gain)) * block + block / 2, gain)
    mix = np.tanh(mix * 1.12) / np.tanh(1.12)
    save("momentum.wav", mix, 0.93)
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", out / "momentum.wav", "-c:a", "libvorbis", "-q:a", "8", out / "momentum.ogg"], check=True)
    (out / "momentum.wav").unlink()



def make_effects():
    # Metal that rings does so in D and A, which are in tune with every chord it is heard over
    # --- Sound effects ------------------------------------------------------------------------------------------------
    def ring(parts, length, attack=0.0008):
        t = time(length)
        return sum(np.sin(2 * np.pi * f * t + rng.random() * 6) * np.exp(-t * d) * g for f, d, g in parts) * np.minimum(1, t / attack) * np.minimum(1, (length - t) / 0.01)


    def glass(length, count, spread):
        """Many small rings that fall one after another, after a crack."""
        sound = np.zeros(len(time(length)))
        crack = noise(0.3, 1800, 14000) * decay(0.3, 22, 0.0005) * 1.6 + noise(0.3, 200, 1500) * decay(0.3, 30, 0.0005)
        sound[:len(crack)] += crack
        for _ in range(count):
            at = int(min(rng.exponential(spread), length - 0.4) * RATE)
            f = rng.uniform(2300, 9500)
            piece = ring([(f, 24, 1), (f * 1.53, 32, 0.6), (f * 2.17, 45, 0.3)], 0.25)
            end = min(len(sound), at + len(piece))
            sound[at:end] += piece[:end - at] * rng.uniform(0.05, 0.34) * np.exp(-at / RATE * 0.8)
        return np.stack([sound, np.roll(sound, 200)]) + room(sound, 1.8, 9000, 0.35)


    def with_room(sound, seconds, wet, bright=5000):
        return np.stack([sound, sound]) + room(sound, seconds, bright, wet)


    save("glass.wav", glass(3.2, 150, 0.45), 0.6)
    save("clang.wav", with_room(np.pad(np.tanh((sweep(0.9, 150, 42, 20) * decay(0.9, 6) + noise(0.9, 700, 7000) * decay(0.9, 26, 0.0005)) * 2), (0, int(1.6 * RATE)))
                                + ring([(pitch("A4"), 3.2, 0.5), (pitch("D5"), 3.9, 0.45), (pitch("D6"), 5, 0.4), (pitch("A6"), 7, 0.3), (pitch("D7"), 9, 0.22), (pitch("D8"), 14, 0.15)], 2.5), 2.0, 0.4), 0.65)
    rocks = np.zeros(int(3.0 * RATE))
    for _ in range(70):
        at = int(min(rng.exponential(0.42), 2.5) * RATE)
        f = rng.uniform(90, 420)
        piece = (noise(0.22, f, f * 9) * decay(0.22, rng.uniform(18, 40)) + sweep(0.22, f * 1.4, f * 0.7, 30) * decay(0.22, 24) * 0.6) * rng.uniform(0.15, 0.7)
        rocks[at:at + len(piece)] += piece
    rocks[:int(2.4 * RATE)] += boom(2.4, 120, 34) * 1.6
    save("crash.wav", with_room(np.tanh(rocks * 1.3), 1.6, 0.35), 0.7)
    save("slab.wav", with_room(np.tanh((np.pad(boom(3.0, 80, 24), (0, RATE)) + np.pad(noise(1.4, 60, 900) * decay(1.4, 4), (0, int(2.6 * RATE))) * 0.8) * 1.5), 2.6, 0.45, 2500), 0.75)
    save("clack.wav", ring([(2950, 55, 1), (4870, 70, 0.7), (7310, 95, 0.4), (1520, 80, 0.4)], 0.16) + noise(0.16, 3000, 12000) * decay(0.16, 220, 0.0004) * 0.6, 0.5)
    save("domino.wav", noise(0.09, 700, 5200) * decay(0.09, 95, 0.0006) + sweep(0.09, 900, 520, 60) * decay(0.09, 75, 0.0006) * 0.7, 0.45)
    save("land.wav", with_room(np.pad(ring([(pitch("D6"), 5, 0.6), (pitch("A6"), 6, 0.5), (pitch("D7"), 8, 0.35), (pitch("A7"), 12, 0.2)], 2.5) * 0.7 + np.pad(boom(1.8, 130, 40), (0, int(0.7 * RATE))), (0, RATE // 2)), 2.8, 0.5), 0.6)
    t = time(4.0)
    rumble = noise(4.0, 140, 1100) * 0.7 + noise(4.0, 1500, 5000) * 0.25 + ring([(870, 0, 0.05), (1310, 0, 0.04)], 4.0, 0.01)
    blend = np.minimum(1, t / 0.4)
    rumble = rumble * blend + np.roll(rumble, RATE * 2) * np.sqrt(1 - blend ** 2)
    save("roll.wav", rumble * (0.85 + 0.15 * np.sin(2 * np.pi * 7 * t)), 0.4)
    for name, length, a, b in (("whoosh.wav", 0.55, 350, 5200), ("pass.wav", 0.34, 500, 7500)):
        shape = np.sin(np.pi * np.minimum(1, time(length) / length) ** 0.7) ** 2.4
        left, right = noise(length, a, b) * shape, noise(length, a, b) * np.roll(shape, int(0.03 * RATE))
        save(name, np.stack([left, right]), 0.5)
    pour = np.zeros(int(4.5 * RATE))
    for _ in range(900):
        at = int(np.clip(rng.gamma(2.2, 0.75), 0, 4.2) * RATE)
        f = rng.uniform(1300, 5200)
        piece = ring([(f, 60, 1), (f * 1.62, 80, 0.6)], 0.1) * rng.uniform(0.05, 0.4)
        pour[at:at + len(piece)] += piece
    save("pour.wav", with_room(pour, 1.4, 0.35, 7000), 0.55)


if "music" not in sys.argv:
    make_effects()
if "effects" not in sys.argv:
    make_music()
