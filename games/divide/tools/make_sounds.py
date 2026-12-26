"""Makes the music and every sound effect from nothing but oscillators and noise.
usage: make_sounds.py [music|effects]  (needs numpy, and ffmpeg for the .ogg)

The music has 120 beats per minute. One beat is 30 ticks of the game, so the director can cut on every beat exactly.
The oscillators, drums, and reverb are those of games/momentum."""
import pathlib
import subprocess
import sys
import wave

import numpy as np

RATE = 48000
BEAT = 0.5
LENGTH = 139 * BEAT
# Decibels by beat: the quiet parts are quiet, so that the loud ones hit
VOLUME = ((0, -6), (7.9, -4), (8, -1.5), (31.9, -1), (32, -2), (39.9, -1), (40, 0), (55.9, 0), (56, -3), (71.9, -1.5), (72, 0),
          (95.5, 0), (96, 0), (103.9, -2), (104, 0.5), (119.9, 0.5), (120, 0), (139, -1))
out = pathlib.Path(__file__).parent.parent / "sounds"
rng = np.random.default_rng(13)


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
    return np.tanh(sound * 1.1) * np.minimum(1, t / 0.012) * np.minimum(1, (length - t) / 0.25)


def riser(beats, start=300, end=9000):
    length = beats * BEAT
    t = time(length) / length
    hiss = rng.standard_normal(len(t))
    stages = [low(high(hiss, c * 0.6), c * 1.5) for c in np.geomspace(start, end, 7)]
    where = t * 6
    sound = sum(s / np.abs(s).max() * np.clip(1 - np.abs(where - i), 0, 1) for i, s in enumerate(stages))
    tone = np.sin(2 * np.pi * np.cumsum(110 * 2 ** (t * 3)) / RATE) + 0.6 * np.sin(2 * np.pi * np.cumsum(165 * 2 ** (t * 3)) / RATE)
    beat = 0.72 + 0.28 * np.sin(2 * np.pi * t * beats * (1 + t * 3))
    return (sound + tone * 0.22) * t ** 1.8 * beat


def bell(f, length=2.4):
    t = time(length)
    return sum(np.sin(2 * np.pi * f * m * t) * np.exp(-t * d) * g for m, d, g in ((1, 1.7, 1), (2.003, 2.6, 0.45), (3.01, 4.2, 0.24), (5.43, 9, 0.12))) * np.minimum(1, t / 0.003)


def reversed_swell(beats):
    length = beats * BEAT
    return (noise(length, 900, 11000) * decay(length, 4.5 / length * 1.4))[::-1]


CHORDS = {"Em": ("E3", "G3", "B3", "E4"), "C": ("C3", "G3", "C4", "E4"), "G": ("D3", "G3", "B3", "D4"), "D": ("D3", "F#3", "A3", "D4"),
          "Am": ("A2", "E3", "A3", "C4"), "B": ("B2", "F#3", "B3", "D#4"), "E": ("E3", "G#3", "B3", "E4")}
ROOTS = {"Em": "E1", "C": "C1", "G": "G1", "D": "D1", "Am": "A1", "B": "B1", "E": "E1"}


def shift(note, half_steps):
    index = NAMES[note[:-1]] + 12 * int(note[-1]) + half_steps
    return list(NAMES)[index % 12] + str(index // 12)


def make_music():
    # --- The arrangement --------------------------------------------------------------------------------------------
    drums, music, bass, air, hits = Track(), Track(), Track(), Track(), Track()
    kicks = []

    def kick(beat, gain=1.0):
        drums.add(beat, KICK, gain)
        kicks.append((beat, gain))

    def pad(beat, beats, chord, cut_start, cut_end, gain):
        length = beats * BEAT + 0.4
        t = time(length)
        cut = cut_start * (cut_end / cut_start) ** np.minimum(1, t / (beats * BEAT))
        edge = np.minimum(1, t / 0.12) * np.minimum(1, (length - t) / 0.4)
        for i, note in enumerate(CHORDS[chord]):
            music.add(beat, saw(pitch(note), length, cut, 0.006, 4) * edge, gain * 0.5, (-0.6, 0.35, -0.25, 0.6)[i])

    def pluck(beat, note, bright, gain, pan):
        length = 0.32
        air.add(beat, saw(pitch(note), length, bright * np.exp(-time(length) * 9) + 250, 0.004, 2) * decay(length, 10), gain, pan)

    def deep(beat, beats, note, bright, gain):
        length = beats * BEAT * 0.96
        t = time(length)
        f = pitch(note)
        rough = np.tanh(saw(f * 2, length, 180 + bright * np.exp(-t * 7), 0.007, 3, 1.0) * 2.2)
        clean = np.sin(2 * np.pi * f * t) + 0.4 * np.sin(4 * np.pi * f * t)
        edge = np.minimum(1, t / 0.004) * np.minimum(1, (length - t) / 0.02)
        bass.add(beat, (high(rough, 90) * 0.38 + np.tanh(clean * 1.3) * 0.75) * edge, gain)

    def sing(beat, notes, gain, bright=2600):
        for (at, note), (after, _) in zip(notes, notes[1:] + ((8, ""),)):
            length = min(after - at, 2.5) * BEAT
            t = time(length)
            wave_in_pitch = 1 + 0.003 * np.sin(2 * np.pi * 5.4 * t) * np.minimum(1, t / 0.4)
            f = pitch(note) * wave_in_pitch.mean()
            sound = saw(f, length, bright * (0.6 + 0.6 * np.exp(-t * 5)), 0.007, 5, 0.3)
            music.add(beat + at, sound * np.minimum(1, t / 0.015) * np.minimum(1, (length - t) / 0.05), gain)

    # 0-8: a line of light. It hums, and opens
    t = time(8 * BEAT)
    hum = np.sin(2 * np.pi * pitch("E1") * t) + 0.4 * saw(pitch("E2"), 8 * BEAT, 130 + 900 * (t / t[-1]) ** 3, 0.004, 3)
    bass.add(0, hum * np.minimum(1, t / 1.2) * np.minimum(1, (8 * BEAT - t) / 0.05), 0.34)
    hits.add(0.5, boom(3.0, 70, 26), 0.5)
    for beat in range(1, 8):
        drums.add(beat, TICK, 0.14 + 0.02 * beat, -0.3 if beat % 2 else 0.3)
    for beat, note in ((1.5, "B4"), (3, "E5"), (4.5, "G5"), (5.5, "F#5")):
        air.add(beat, bell(pitch(note)), 0.16, 0.4 * np.sin(beat * 3))
    hits.add(3.5, riser(4.5), 0.42)

    # What plays in each group of 8 beats: chords, how much of the drums, brightness, and the song
    THEME = ((0, "B4"), (1.5, "E5"), (3, "D5"), (4, "G5"), (5.5, "F#5"), (6.5, "D5"))
    ANSWER = ((0, "E5"), (1.5, "G5"), (3, "F#5"), (4, "D5"), (5.5, "E5"), (7, "B4"))
    HIGH = ((0, "B5"), (1.5, "A5"), (2, "G5"), (3, "F#5"), (4, "A5"), (5.5, "G5"), (6, "F#5"), (7, "D5"))
    PARTS = ((8, "Em", "C", 1, 1100, THEME), (16, "G", "D", 2, 1500, ANSWER), (24, "Am", "C", 0, 700, None), (32, "Em", "D", 1, 1300, None),
             (40, "Em", "C", 3, 2200, THEME), (48, "G", "D", 3, 2600, ANSWER), (56, "Am", "Em", 0, 900, THEME), (64, "C", "D", 1, 1500, ANSWER),
             (72, "Em", "G", 3, 2600, THEME), (80, "C", "D", 3, 3000, HIGH), (88, "Am", "B", 0, 1200, None), (96, "Em", "C", 3, 3400, HIGH),
             (104, "Em", "C", 4, 3600, HIGH), (112, "G", "D", 4, 4200, HIGH))
    for start, first, second, power, bright, song in PARTS:
        for at, chord in ((start, first), (start + 4, second)):
            pad(at, 4, chord, bright * 0.6, bright, 0.13 if power else 0.17)
            root = shift(ROOTS[chord], 12 if pitch(ROOTS[chord]) < 36 else 0)
            for step in range(16):
                beat = at + step / 4
                note = CHORDS[chord][(step * 3 + step // 4) % 4]
                pluck(beat, shift(note, 12), bright * 1.5, 0.085 if step % 4 else 0.11, 0.7 * np.sin(step * 1.7))
                if power >= 2:
                    drums.add(beat, HAT, 0.15 if step % 2 else 0.24, 0.4 * np.sin(step))
                if power >= 3 and step % 4:
                    deep(beat, 0.24, root if step % 8 != 7 else shift(root, 12), bright, 0.46)
                elif power < 3 and step % 2 == 0 and power:
                    deep(beat, 0.48, root, bright * 0.7, 0.36)
            if power == 0:
                deep(at, 4, root, 300, 0.36)
            for beat in range(4):
                if power:
                    kick(at + beat, 0.75 + 0.08 * power)
                if power >= 3:
                    drums.add(at + beat + 0.5, OPEN, 0.20, 0.25)
                if beat % 2 and power >= 2:
                    drums.add(at + beat, SNARE, 0.45 + 0.12 * power)
                    drums.add(at + beat, CLAP, 0.3)
            if power == 4:
                for beat in (0.75, 1.75, 2.5, 3.25, 3.75):
                    drums.add(at + beat, taiko(82), 0.35, 0.4 * np.sin(beat * 7))
        if song:
            sing(start, song, 0.15 if power < 3 else 0.19, bright + 600)
        hits.add(start, boom(2.4), 0.35 + 0.12 * power)
        drums.add(start, CRASH, 0.12 + 0.05 * power, 0.2)
        hits.add(start + 6.5, reversed_swell(1.5), 0.20)
        # A fill at the end of every group
        if power >= 2:
            for beat in (7.25, 7.5, 7.75):
                drums.add(start + beat, SNARE, 0.38)

    # 24-32: a dark tunnel, and out into the light
    hits.add(24.2, riser(7.6), 0.40)
    for beat in np.arange(24, 30, 1):
        drums.add(beat, taiko(58), 0.30, 0.3 * np.sin(beat))
    # 40-48: everything that lands on a wall
    for beat in (0, 0.5, 0.75, 1, 1.5, 2, 2.5, 2.75, 3, 3.5):
        drums.add(40 + beat, taiko(96), 0.42, 0.5 * np.sin(beat * 5))
    for i in range(9):
        drums.add(44 + i * 0.25, SNARE, 0.40, 0.1 + 0.06 * i)
    # 48-56: four finishes
    for beat in (48, 50, 52, 54):
        hits.add(beat, braam(pitch("E2"), 0.8, 2200), 0.30)
    # 56-64: glass
    for i, note in enumerate(("E6", "B5", "G6", "D6", "F#6", "B6", "A6", "E6", "G6", "B5", "D6", "F#6", "E6", "B6", "G6", "A6")):
        air.add(56 + i / 2, bell(pitch(note), 1.8), 0.13, 0.7 * np.sin(i * 1.3))
    hits.add(68, riser(4), 0.32)
    # 88-96: the swarm, before it bursts
    hits.add(88.2, riser(7.7), 0.55)
    for beat in np.concatenate([np.arange(92, 94, 0.5), np.arange(94, 95, 0.25), np.arange(95, 95.75, 0.125)]):
        drums.add(beat, SNARE, 0.14 + 0.09 * (beat - 92))
    hits.add(96, boom(4.0, 110, 26), 1.0)
    hits.add(96, braam(pitch("E2"), 3.0, 2000), 0.46)
    # 104-120: a cut on every beat
    for beat in (104, 108, 112, 116):
        hits.add(beat, braam(pitch("E2") * 2 ** ((0, 8, 3, 10)[int(beat - 104) // 4 % 4] / 12) / (1 if beat % 8 == 0 else 2), 1.6, 2400), 0.40)
    for beat in np.arange(116, 120, 0.25 / 2):
        drums.add(beat, SNARE, 0.12 + 0.07 * (beat - 116))
    hits.add(112, riser(8), 0.45)
    # 120: the line is gone
    hits.add(120, boom(6.0, 110, 24), 1.1)
    hits.add(120, braam(pitch("E2"), 5.0, 1300), 0.50)
    drums.add(120, CRASH, 0.40)
    kick(120, 1.0)
    for beat, beats, chord, a, b in ((120, 6, "E", 1700, 900), (126, 13, "E", 900, 180)):
        pad(beat, beats, chord, a, b, 0.17)
    for beat, note in ((121, "B4"), (122, "E5"), (123, "G#5"), (125, "F#5"), (126, "E5"), (128, "B5"), (131, "G#5"), (133, "E6")):
        air.add(beat, bell(pitch(note), 3.4), 0.20, 0.5 * np.sin(beat * 1.3))
    t = time(18 * BEAT)
    bass.add(120, np.sin(2 * np.pi * pitch("E1") * t) * np.exp(-t * 0.35) * np.minimum(1, (18 * BEAT - t) / 0.5), 0.34)

    # --- The mix ----------------------------------------------------------------------------------------------------
    duck = np.ones(int(LENGTH * RATE))
    for beat, gain in kicks:
        at = int(round(beat * BEAT * RATE))
        t = time(0.30)[:len(duck) - at]
        duck[at:at + len(t)] = np.minimum(duck[at:at + len(t)], 1 - 0.72 * gain * np.exp(-(t / 0.13) ** 2))
    mix = ((drums.sound + room(high(drums.sound.mean(0), 260), 0.9, 6500, 0.22)) * 0.52
           + (music.sound + room(music.sound.mean(0), 2.2, 5000, 0.35)) * 0.70 * duck
           + bass.sound * 0.66 * duck
           + (air.sound + room(air.sound.mean(0), 3.2, 7000, 0.75)) * 0.95 * (0.4 + 0.6 * duck)
           + (hits.sound + room(high(hits.sound.mean(0), 90), 2.8, 4500, 0.45)) * 0.38 * (0.35 + 0.65 * duck))
    where, volume = zip(*VOLUME)
    mix *= 10 ** (np.interp(time(LENGTH) / BEAT, where, volume) / 20)
    mix = np.stack([high(side, 24) for side in mix])
    fade = np.minimum(1, (LENGTH - time(LENGTH)) / 3.5)
    mix *= fade
    # A limiter that looks ahead, so that loud moments do not crackle
    level = np.abs(mix).max(0)
    block = RATE // 200
    peaks = np.array([level[i:i + block].max() for i in range(0, len(level), block)])
    peaks = np.array([peaks[max(0, i - 3):i + 4].max() for i in range(len(peaks))])
    gain = np.minimum(1, 0.80 / np.maximum(peaks * 0.95, 1e-6))
    gain = np.convolve(np.pad(gain, 4, mode="edge"), np.ones(9) / 9, mode="valid")
    mix *= 0.95 * np.interp(np.arange(len(level)), np.arange(len(gain)) * block + block / 2, gain)
    mix = np.tanh(mix * 1.12) / np.tanh(1.12)
    save("divide.wav", mix, 0.93)
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", out / "divide.wav", "-c:a", "libvorbis", "-q:a", "8", out / "divide.ogg"], check=True)
    (out / "divide.wav").unlink()


def make_effects():
    # The line opens the picture
    hits = boom(1.6, 120, 34)
    shine = noise(1.6, 1500, 12000) * decay(1.6, 5)
    save("open.wav", hits + 0.5 * shine, 0.55)
    # The next place comes in: half a beat before a cut
    t = time(0.55)
    air = sum(low(high(rng.standard_normal(len(t)), c * 0.6), c * 1.6) * np.exp(-((t - at) / 0.13) ** 2)
              for c, at in ((700, 0.12), (1700, 0.25), (4200, 0.38)))
    save("sweep.wav", np.stack([air * (1 - t), air * (0.45 + t)]) * np.minimum(1, (0.55 - t) / 0.08), 0.4)
    # A million sparks at once
    crackle = high(rng.standard_normal(int(2.4 * RATE)) * (rng.random(int(2.4 * RATE)) < 0.02), 1800) * decay(2.4, 1.6)
    save("burst.wav", boom(2.4, 140, 30) + 0.9 * crackle / np.abs(crackle).max() + 0.4 * noise(2.4, 300, 9000) * decay(2.4, 4), 0.7)


if __name__ == "__main__":
    out.mkdir(exist_ok=True)
    what = [argument for argument in sys.argv[1:] if not argument.startswith("-")]
    if "effects" not in what:
        make_music()
    if "music" not in what:
        make_effects()
