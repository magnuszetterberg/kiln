"""Makes every sound of the game, except the voice. usage: make_sounds.py <project>  (needs ffmpeg for the music)"""
import pathlib
import subprocess
import sys
import wave

import numpy as np

RATE = 44100
out = pathlib.Path(sys.argv[1]) / "sounds"
rng = np.random.default_rng(5)


def seconds(length):
    return np.arange(int(length * RATE)) / RATE


def band(samples, low, high):
    f = np.fft.rfftfreq(len(samples), 1 / RATE)
    keep = 1 / np.sqrt(1 + (f / high) ** 6) * (f / low) ** 3 / np.sqrt(1 + (f / low) ** 6)
    return np.fft.irfft(np.fft.rfft(samples) * keep, len(samples))


def noise(length, low, high):
    samples = band(rng.standard_normal(int(length * RATE)), low, high)
    return samples / np.abs(samples).max()


def save(name, samples, peak=0.5):
    """Samples are one row for mono, or two for stereo."""
    samples = np.atleast_2d(samples)
    samples = samples / np.abs(samples).max() * peak
    with wave.open(str(out / name), "wb") as file:
        file.setnchannels(len(samples))
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes((samples.T * 32767).astype("<i2").tobytes())


def decay(length, speed, attack=0.002):
    t = seconds(length)
    return np.exp(-t * speed) * np.minimum(1, t / attack) * np.minimum(1, (length - t) / 0.01)


def tone(length, start, end, speed=20.0):
    """A sine that slides from one pitch to another."""
    t = seconds(length)
    pitch = end + (start - end) * np.exp(-t * speed)
    return np.sin(2 * np.pi * np.cumsum(pitch) / RATE)


# --- Hits: a click, a slap of noise, and a thump ---------------------------------------------------------
def hit(length, thump, slap, tail, crunch=0.0):
    sound = tone(length, thump[0], thump[1], 28) * decay(length, tail) * 1.0
    sound += noise(length, *slap) * decay(length, tail * 2.2) * 0.9
    sound += noise(length, 2500, 9000) * decay(length, 160) * 0.5
    if crunch:
        t = seconds(length)
        for at in (0.012, 0.026, 0.047):
            sound += noise(length, 900, 5000) * np.exp(-np.maximum(t - at, 0) * 120) * (t > at) * crunch
    return np.tanh(sound * 1.8)


save("punch.wav", hit(0.22, (190, 75), (500, 3200), 22))
save("kick.wav", hit(0.28, (150, 55), (300, 2000), 17))
save("heavy.wav", hit(0.5, (170, 38), (250, 3500), 9, 0.7), 0.6)
save("slam.wav", hit(1.1, (110, 28), (60, 900), 4.5, 0.5), 0.7)
save("fall.wav", hit(0.35, (95, 45), (120, 1200), 14))
save("step.wav", noise(0.09, 300, 3000) * decay(0.09, 50), 0.3)
save("whoosh.wav", noise(0.22, 700, 3500) * np.sin(np.pi * seconds(0.22) / 0.22) ** 2, 0.35)
t = seconds(0.6)
save("spin.wav", noise(0.6, 500, 3000) * (0.5 + 0.5 * np.sin(2 * np.pi * 6 * t - 1.5)) * np.sin(np.pi * t / 0.6), 0.45)
save("throw.wav", noise(0.4, 300, 2200) * np.sin(np.pi * np.minimum(1, seconds(0.4) / 0.4)) ** 2, 0.45)
save("jump.wav", noise(0.16, 500, 2600) * decay(0.16, 18, 0.03), 0.3)
save("grab.wav", hit(0.13, (240, 150), (800, 4000), 40), 0.35)
ring = sum(np.sin(2 * np.pi * f * seconds(0.7)) * np.exp(-seconds(0.7) * d) for f, d in ((820, 9), (1370, 11), (2210, 14), (3340, 20), (4720, 26)))
save("clang.wav", ring * 0.4 + np.pad(hit(0.3, (160, 60), (400, 3000), 16), (0, len(ring) - int(0.3 * RATE))), 0.5)
save("knife.wav", noise(0.25, 3000, 11000) * decay(0.25, 25) + np.pad(hit(0.2, (170, 80), (500, 2500), 25), (0, int(0.25 * RATE) - int(0.2 * RATE))) * 0.6, 0.45)
wood = np.zeros(int(0.7 * RATE))
for i in range(16):
    at = int(rng.uniform(0, 0.28) ** 1.4 * RATE)
    piece = noise(0.12, rng.uniform(300, 900), rng.uniform(1800, 5000)) * decay(0.12, 45)
    wood[at:at + len(piece)] += piece * rng.uniform(0.3, 1)
wood[:int(0.35 * RATE)] += hit(0.35, (140, 50), (200, 2500), 12) * 1.2
save("break.wav", np.tanh(wood), 0.55)


def notes(pitches, step, length, shape):
    sound = np.zeros(int((step * len(pitches) + length) * RATE))
    for i, pitch in enumerate(pitches):
        at = int(i * step * RATE)
        note = shape(pitch, length)
        sound[at:at + len(note)] += note
    return sound


bell = lambda pitch, length: (np.sin(2 * np.pi * pitch * seconds(length)) + 0.4 * np.sin(2 * np.pi * pitch * 2.01 * seconds(length))) * decay(length, 9)
save("cash.wav", notes([988, 1319, 1976], 0.06, 0.4, bell), 0.35)
save("eat.wav", notes([523, 659, 784, 1047], 0.055, 0.3, bell), 0.35)
save("click.wav", notes([700, 1050], 0.03, 0.1, bell), 0.25)
rain = noise(6, 700, 9000) * 0.6
for _ in range(500):
    at = rng.integers(0, len(rain) - 900)
    rain[at:at + 882] += noise(0.02, 1500, 7000) * decay(0.02, 260, 0.0005) * rng.uniform(0.1, 0.7)
save("rain.wav", rain, 0.3)

# --- Music: synthwave from oscillators -------------------------------------------------------------------
NAMES = {name: i for i, name in enumerate(("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"))}


def pitch(note):
    return 440 * 2 ** ((NAMES[note[:-1]] + 12 * (int(note[-1]) + 1) - 69) / 12)


def saw(f, length, detune=0.0):
    """A sawtooth without the harsh highest part."""
    t = seconds(length)
    result = np.zeros_like(t)
    for shift in ((-detune, 0, detune) if detune else (0,)):
        for k in range(1, max(2, int(min(24, 9000 / f)))):
            result += np.sin(2 * np.pi * f * (1 + shift) * k * t + shift * 900) / k
    return result


def filtered(samples, start, end, speed):
    """A lowpass that closes, as in every synthesizer: a mix of three fixed ones."""
    t = np.arange(len(samples)) / RATE
    cut = end + (start - end) * np.exp(-t * speed)
    stages = [end, (start * end) ** 0.5, start]
    lows = [np.fft.irfft(np.fft.rfft(samples) / np.sqrt(1 + (np.fft.rfftfreq(len(samples), 1 / RATE) / c) ** 4), len(samples)) for c in stages]
    where = np.log(cut / end) / np.log(start / end) * 2
    weights = [np.clip(1 - np.abs(where - i), 0, 1) for i in range(3)]
    return sum(a * b for a, b in zip(lows, weights))


KICK = np.tanh(tone(0.32, 170, 46, 32) * decay(0.32, 9) * 1.6)
SNARE = np.tanh(noise(0.3, 900, 8000) * decay(0.3, 15) + tone(0.3, 260, 175, 30) * decay(0.3, 22) * 0.8)
HAT = noise(0.06, 7000, 15000) * decay(0.06, 70)
OPEN = noise(0.24, 6000, 14000) * decay(0.24, 14)
TOM = {p: np.tanh(tone(0.35, p * 1.7, p, 18) * decay(0.35, 9) * 1.4) for p in (90, 120, 160)}


class Song:
    def __init__(self, tempo, bars):
        self.beat = 60 / tempo
        self.length = int(round(bars * 4 * self.beat * RATE))
        self.tracks = np.zeros((2, self.length))
        self.ducked = np.zeros((2, self.length))
        self.wet = np.zeros((2, self.length))
        self.kicks = []
        self.cache = {}

    def add(self, sound, beat, volume, pan=0.0, duck=False, wet=0.0):
        """Whatever is past the end comes back at the start, so that the loop has no seam."""
        at = np.arange(int(beat * self.beat * RATE), int(beat * self.beat * RATE) + len(sound)) % self.length
        for side, share in ((0, np.sqrt((1 - pan) / 2)), (1, np.sqrt((1 + pan) / 2))):
            np.add.at((self.ducked if duck else self.tracks)[side], at, sound * volume * share * 1.41)
            if wet:
                np.add.at(self.wet[side], at, sound * volume * share * wet * 1.41)

    def synth(self, kind, note, beats):
        key = (kind, note, beats)
        if key not in self.cache:
            f, length = pitch(note), beats * self.beat
            if kind == "bass":
                sound = filtered(saw(f, length) + 0.6 * np.sin(2 * np.pi * f / 2 * seconds(length)), 2600, 260, 14) * decay(length, 3.5, 0.004)
            elif kind == "pad":
                t = seconds(length + 0.6)
                sound = filtered(saw(f, length + 0.6, 0.006), 1500, 900, 1) * np.minimum(1, t / 0.25) * np.minimum(1, (length + 0.6 - t) / 0.6)
            elif kind == "lead":
                t = seconds(length + 0.1)
                bend = f * (1 + 0.006 * np.sin(2 * np.pi * 5.5 * t) * np.minimum(1, t / 0.3))
                phase = np.cumsum(bend) / RATE
                sound = sum(np.sin(2 * np.pi * phase * k) / k for k in range(1, 14, 2)) + 0.5 * sum(np.sin(2 * np.pi * phase * 1.004 * k) / k for k in range(1, 12))
                sound = filtered(sound, 4200, 1700, 5) * np.minimum(1, t / 0.008) * np.minimum(1, (length + 0.1 - t) / 0.09)
            else:  # a plucked arpeggio
                sound = filtered(saw(f, length + 0.15, 0.003), 5200, 500, 16) * decay(length + 0.15, 7)
            self.cache[key] = sound / np.abs(sound).max()
        return self.cache[key]

    def drums(self, bar, fill=False, busy=True):
        for beat in range(4):
            at = bar * 4 + beat
            self.add(KICK, at, 0.62)
            self.kicks.append(at)
            if beat % 2:
                self.add(SNARE, at, 0.42, wet=0.35)
            self.add(OPEN, at + 0.5, 0.12, 0.25)
            for k in range(4 if busy else 2):
                self.add(HAT, at + k / (4 if busy else 2), 0.10 if k % 2 else 0.16, -0.3)
        if fill:
            for k, p in enumerate((160, 160, 160, 120, 120, 90, 90, 90)):
                self.add(TOM[p], bar * 4 + 2 + k / 4, 0.42, -0.4 + k * 0.1, wet=0.3)

    def finish(self, name, peak=0.72):
        t = np.arange(self.length) / RATE
        duck = np.ones(self.length)
        for kick in self.kicks:
            gap = (t - kick * self.beat) % (self.length / RATE)
            duck = np.minimum(duck, 1 - 0.62 * np.exp(-gap * 9))
        echo = np.zeros_like(self.wet)
        for i in range(1, 6):  # echoes that jump from side to side
            shift = int(i * 0.75 * self.beat * RATE)
            echo += np.roll(self.wet[::-1] if i % 2 else self.wet, shift, axis=1) * 0.45 ** i
        mix = np.tanh((self.tracks + self.ducked * duck + echo) * 0.85)
        save(name + ".wav", mix, peak)
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(out / f"{name}.wav"), "-c:a", "libvorbis", "-q:a", "5", str(out / f"{name}.ogg")], check=True)
        (out / f"{name}.wav").unlink()


CHORDS = {"Am": ("A", ("A3", "C4", "E4")), "F": ("F", ("A3", "C4", "F4")), "G": ("G", ("B3", "D4", "G4")), "C": ("C", ("G3", "C4", "E4")),
          "Dm": ("D", ("A3", "D4", "F4")), "E": ("E", ("G#3", "B3", "E4")), "Em": ("E", ("G3", "B3", "E4")), "A#": ("A#", ("A#3", "D4", "F4")),
          "Gm": ("G", ("A#3", "D4", "G4")), "D#": ("D#", ("G3", "A#3", "D#4")), "Cm": ("C", ("G3", "C4", "D#4"))}


def chords(song, names, bar, bass=0.30, pad=0.07, arp=0.0, pattern=(0, 0, 1, 0, 0, 1, 0, 1)):
    for i, name in enumerate(names):
        root, tones = CHORDS[name]
        at = (bar + i) * 4
        if bass:
            for k in range(8):
                song.add(song.synth("bass", root + ("2" if pattern[k] else "1"), 0.5), at + k * 0.5, bass, duck=True)
        if pad:
            for k, note in enumerate(tones):
                song.add(song.synth("pad", note, 4), at, pad, -0.5 + k * 0.5, duck=True, wet=0.3)
        if arp:
            for k in range(16):
                note = tones[(0, 1, 2, 1)[k % 4]]
                song.add(song.synth("arp", note[:-1] + str(int(note[-1]) + (1 if k % 8 < 4 else 2)), 0.25), at + k * 0.25, arp, 0.5 * np.sin(k), wet=0.45)


def melody(song, text, bar, volume=0.16):
    """Notes and their beats, for example "A4:1.5 C5:.5 -:2"."""
    at = bar * 4.0
    for word in text.split():
        note, beats = word.split(":")
        if note != "-":
            song.add(song.synth("lead", note, float(beats)), at, volume, 0.1, wet=0.4)
        at += float(beats)


song = Song(122, 32)
A, B = ("Am", "F", "C", "G"), ("Dm", "F", "Am", "E")
chords(song, A, 0, arp=0.05)
for start, part in ((4, A), (8, A), (12, B), (16, A), (20, A), (24, B), (28, ("F", "G", "Am", "E"))):
    chords(song, part, start, arp=0.075 if start in (12, 16, 24, 28) else 0.05)
for bar in range(32):
    if bar >= 2:
        song.drums(bar, fill=bar % 8 == 7, busy=bar >= 8)
melody(song, "A4:1.5 C5:.5 E5:1 D5:1 C5:1.5 A4:.5 F4:2 G4:1.5 C5:.5 E5:1 G5:1 D5:3 B4:1", 8)
melody(song, "F5:1.5 E5:.5 D5:1 A4:1 C5:1.5 D5:.5 F5:2 E5:1.5 D5:.5 C5:1 A4:1 B4:2 G#4:2", 12)
melody(song, "A5:1 G5:.5 E5:1.5 D5:.5 E5:.5 C5:1.5 A4:.5 C5:1 D5:1 E5:1.5 G5:.5 E5:1 C5:1 D5:2 B4:2", 20)
melody(song, "D5:1 F5:1 A5:1.5 G5:.5 F5:1.5 E5:.5 C5:2 E5:1 A5:1 C6:1 B5:.5 A5:.5 G#5:3 E5:1", 24)
melody(song, "F5:2 A5:2 G5:2 B5:2 A5:4 -:4", 28)
song.finish("music_street")

song = Song(146, 24)
C, D = ("Gm", "Gm", "D#", "Cm"), ("Gm", "A#", "Cm", "D#")
for start, part in ((0, C), (4, C), (8, D), (12, C), (16, D), (20, ("Cm", "D#", "Gm", "Gm"))):
    chords(song, part, start, bass=0.34, pad=0.06, arp=0.07 if start >= 8 else 0, pattern=(0, 1, 0, 0, 1, 0, 0, 1))
for bar in range(24):
    song.drums(bar, fill=bar % 4 == 3)
melody(song, "G4:.5 G4:.5 A#4:.5 G4:.5 C5:.5 G4:.5 C#5:.5 C5:.5 A#4:1 G4:1 F4:1 A#4:1 G4:.5 G4:.5 A#4:.5 G4:.5 D5:1 C5:1 D#5:2 C5:2", 4)
melody(song, "D5:1.5 G5:.5 F5:1 D5:1 F5:1.5 A#5:.5 A5:1 F5:1 G5:1.5 D#5:.5 C5:2 D#5:1 G5:1 F5:1 D5:1", 8)
melody(song, "D5:1.5 G5:.5 F5:1 D5:1 F5:1.5 A#5:.5 A5:1 F5:1 G5:1.5 D#5:.5 C5:2 A#5:1 G5:1 F5:1 D#5:1", 16)
song.finish("music_boss")

song = Song(96, 16)
for start, part in ((0, A), (4, A), (8, B), (12, ("F", "G", "Am", "Am"))):
    chords(song, part, start, bass=0.22 if start >= 4 else 0, pad=0.10, arp=0.07)
for bar in range(4, 16):
    song.drums(bar, fill=bar % 8 == 7, busy=False)
melody(song, "E5:3 D5:1 C5:3 A4:1 G4:2 C5:2 B4:4", 4, 0.13)
melody(song, "F5:3 E5:1 C5:2 A4:2 E5:3 C5:1 B4:4 A4:2 C5:2 D5:2 G5:2 E5:8", 8, 0.13)
song.finish("music_menu")
