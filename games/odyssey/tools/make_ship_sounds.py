"""Makes the sounds from the garden of the house to the end of the film from numbers: a meadow, the ship, music for space, and
the base on the moon.

    python3 tools/make_ship_sounds.py

Needs numpy and ffmpeg. Uses the helpers of games/reef/tools, and those of the house.
"""
import numpy as np

from make_house_sounds import RATE, kit, ring, rng, room, still

TURN = 2 * np.pi


def tone(pitches, share=1.0):
    """A tone whose pitch changes all the time: one number for every sample."""
    return share * np.sin(TURN * np.cumsum(pitches) / RATE)


def loop(seconds, *layers):
    """Noise without a seam. Each layer: lowest and highest pitch, how loud, how often it swells, how much, how dark."""
    n = seconds * RATE
    x = np.zeros((n, 2))
    for low, high, loud, slow, deep, dark in layers:
        move = np.maximum(kit.swell(n, slow, deep), 0)
        both = kit.noise(n, low, high, dark)
        for ear in range(2):
            x[:, ear] += loud * move * (0.6 * both + 0.6 * kit.noise(n, low, high, dark))
    return x


def even(x, pitches):
    """Steady tones in a loop. Each goes round a whole number of times, so that its end fits to its start."""
    n = len(x)
    for pitch, loud, pan in pitches:
        whole = round(pitch * n / RATE)
        kit.add(x, 0, np.sin(TURN * whole * np.arange(n) / n + rng.uniform(0, 6)), pan, loud)
    return x


def bird(long, top, fall, notes):
    """A short song: notes that slide down, each a bit lower than the last one."""
    out = np.zeros(int(long * RATE))
    each = long / notes
    for i in range(notes):
        m = int(each * rng.uniform(0.55, 0.8) * RATE)
        s = np.arange(m) / m
        pitch = top * (1 - fall * i / notes) * (1 + 0.16 * (1 - s) ** 2 + 0.03 * np.sin(TURN * s * 2))
        at = int(i * each * RATE)
        out[at:at + m] += tone(pitch, 0.5 + 0.5 * np.sin(np.pi * (i + 0.7) / notes)) * np.sin(np.pi * s) ** 1.2
    return out


def meadow():
    x = loop(40, (250, 1500, 0.5, 6, 0.8, 0.6), (1800, 6000, 0.13, 9, 0.9, 0.3), (40, 160, 0.3, 4, 0.5, 0.5))
    songs = [(rng.uniform(1.4, 2.4), rng.uniform(3600, 5200), rng.uniform(0.2, 0.4), int(rng.integers(8, 15))) for _ in range(3)]
    for i in range(13):
        long, top, fall, notes = songs[i % 3]
        kit.add(x, int((i * 3.0 + rng.uniform(0, 1.6)) * RATE), bird(long, top, fall, notes), (-0.8, 0.5, 0.9)[i % 3], (0.34, 0.20, 0.12)[i % 3])
    kit.save("meadow", room(x, 0.9, 0.12, 6000), -12)


def steps():
    for i in range(4):
        n = int(0.5 * RATE)
        x, t = np.zeros((n, 2)), np.arange(n) / RATE
        for at, loud, slow in ((0.0, 0.7, 26), (0.09, 1.0, 17)):  # heel, and then the whole shoe in the grass
            go = np.maximum(t - at, 0)
            for ear in range(2):
                x[:, ear] += loud * (t >= at) * np.minimum(go / 0.02, 1) * np.exp(-go * slow) * kit.noise(n, 900, 6500, 0.5) * rng.uniform(0.9, 1.1)
            kit.add(x, int(at * RATE), ring(rng.uniform(62, 80), 0.3, 32), 0, 0.9 * loud)
        kit.save(f"grass_step_{i + 1}", still(x, 0.1), -12)
    # Thin metal with air below it, and then a hard floor in a large hall
    for name, pitches, echo, loud in (("ship", ((118, 1.0, 16), (207, 0.6, 20), (391, 0.35, 26), (742, 0.16, 34), (1310, 0.07, 45)), 0.25, 0.2),
                                      ("base", ((84, 1.0, 34), (171, 0.5, 40), (420, 0.16, 60)), 1.5, 0.42)):
        for i in range(4):
            x = np.zeros((int((0.5 + echo) * RATE), 2))
            for at, share in ((0.0, 1.0), (rng.uniform(0.07, 0.10), 0.5)):
                for pitch, part, fall in pitches:
                    kit.add(x, int(at * RATE), ring(pitch * rng.uniform(0.95, 1.05), 0.4, fall), rng.uniform(-0.1, 0.1), share * part)
                m = int(0.05 * RATE)
                kit.add(x, int(at * RATE), kit.noise(m, 1200, 6000, 0.4) * np.exp(-np.arange(m) / RATE * 110), 0, 0.16 * share)
            kit.save(f"{name}_step_{i + 1}", still(room(x, echo, loud), 0.2), -9)


def cabin():
    """Fans, and the current behind the panels."""
    x = loop(24, (120, 700, 0.5, 5, 0.12, 0.8), (900, 3200, 0.07, 7, 0.2, 0.3), (28, 70, 0.5, 4, 0.3, 0.3))
    kit.save("ship_cabin", even(x, ((50, 0.30, 0), (100, 0.34, -0.2), (100.25, 0.20, 0.3), (200, 0.08, 0.1), (400, 0.035, -0.5), (1210, 0.008, 0.6))), -12)


def engines():
    """What one hears of them inside: mostly what the floor shakes."""
    x = loop(24, (24, 90, 1.0, 11, 0.30, 0.5), (90, 320, 0.45, 17, 0.35, 0.6), (320, 1500, 0.10, 23, 0.4, 0.5))
    x = even(x, ((41, 0.7, 0), (61.5, 0.35, -0.2), (82.25, 0.3, 0.2), (123, 0.12, 0)))
    kit.save("ship_engine", np.tanh(x * 0.8), -8)
    # The small ones that lift it: a turbine, and a wide, hard stream of air
    x = loop(24, (200, 1100, 0.6, 13, 0.25, 0.5), (1100, 4200, 0.22, 19, 0.3, 0.3), (35, 110, 0.8, 9, 0.3, 0.4))
    x = even(x, ((410, 0.16, -0.3), (411.5, 0.13, 0.4), (820, 0.09, 0.2), (1236, 0.05, -0.4), (2470, 0.02, 0.1)))
    kit.save("ship_lift", np.tanh(x * 0.8), -9)
    kit.save("ship_air", loop(24, (180, 900, 0.8, 9, 0.45, 0.7), (900, 3800, 0.20, 14, 0.5, 0.4), (40, 120, 0.5, 7, 0.4, 0.4)), -10)


def ramp():
    """A motor turns for 2.4 seconds. Then the door meets its frame, and two bolts lock."""
    n = int(3.6 * RATE)
    x, t = np.zeros((n, 2)), np.arange(n) / RATE
    on = np.clip(t / 0.25, 0, 1) * np.clip((2.4 - t) / 0.18, 0, 1)
    speed = 1 - 0.55 * np.clip(1 - t / 0.35, 0, 1) - 0.3 * np.clip((t - 2.15) / 0.25, 0, 1) + 0.012 * np.sin(TURN * 3.1 * t)
    for part, loud in ((1, 0.35), (2, 0.28), (3, 0.16), (5, 0.09), (11, 0.05)):
        kit.add(x, 0, tone(168 * part * speed, loud) * on, 0.1, 1)
    kit.add(x, 0, kit.noise(n, 400, 2600, 0.5) * on, -0.1, 0.10)
    for at, loud in ((2.38, 1.0), (2.78, 0.35), (2.90, 0.30)):
        for pitch, share, fall in ((58, 1.3, 13), (133, 0.8, 18), (286, 0.5, 26), (611, 0.25, 36), (1480, 0.08, 55)):
            kit.add(x, int(at * RATE), ring(pitch * rng.uniform(0.96, 1.04), 0.6, fall), rng.uniform(-0.2, 0.2), share * loud)
    kit.save("ship_ramp", still(room(x, 0.5, 0.2), 0.4), -6)


def land():
    """The legs take the weight, something rattles, and the engines let off steam."""
    n = int(3.8 * RATE)
    x, t = np.zeros((n, 2)), np.arange(n) / RATE
    for pitch, share, fall in ((38, 1.6, 7), (61, 1.0, 10), (118, 0.5, 16), (254, 0.25, 24)):
        kit.add(x, 0, ring(pitch, 1.2, fall), rng.uniform(-0.2, 0.2), share)
    for _ in range(16):
        kit.add(x, int(rng.beta(1, 3) * 0.7 * RATE), ring(rng.uniform(700, 2600), 0.15, 50), rng.uniform(-0.7, 0.7), rng.uniform(0.03, 0.10))
    steam = np.clip((t - 0.45) / 0.15, 0, 1) * np.exp(-np.maximum(t - 0.6, 0) * 1.5)
    for ear in range(2):
        x[:, ear] += 0.16 * steam * kit.noise(n, 1200, 7000, 0.3)
    kit.save("ship_land", still(room(x, 0.6, 0.2), 0.6), -5)


def start():
    """Two switches, three tones of the desk, and what then begins to turn."""
    n = int(3.4 * RATE)
    x, t = np.zeros((n, 2)), np.arange(n) / RATE
    for at in (0.0, 0.32):
        kit.add(x, int(at * RATE), ring(2100, 0.08, 140) + ring(640, 0.08, 90), -0.2, 0.7)
    for i, pitch in enumerate((784, 988, 1175)):
        m = int(0.16 * RATE)
        kit.add(x, int((0.62 + 0.2 * i) * RATE), np.sin(TURN * pitch * np.arange(m) / RATE) * np.sin(np.pi * np.arange(m) / m) ** 0.5, 0.15, 0.20)
    s = np.clip((t - 0.9) / 2.5, 0, 1)
    for part, loud in ((1, 0.30), (2, 0.14), (3.01, 0.07)):
        kit.add(x, 0, tone(part * (60 + 330 * s ** 1.5), loud) * np.sin(np.pi * s ** 1.4) ** 1.2, 0, 1)
    kit.save("ship_start", still(room(x, 0.4, 0.2), 0.3), -9)


def field():
    """Through the force field: it gives way with a hum, and sparks run over the hull."""
    n = int(3.0 * RATE)
    x, t = np.zeros((n, 2)), np.arange(n) / RATE
    rise = np.minimum(t / 0.05, 1) * np.exp(-t * 1.7)
    buzz = np.tanh(3 * np.sin(TURN * 92 * t)) * 0.45 + np.tanh(2 * np.sin(TURN * 138.6 * t)) * 0.2
    for ear in range(2):
        x[:, ear] += rise * buzz + 0.35 * rise * (0.6 + 0.4 * np.sin(TURN * 23 * t + ear)) * kit.noise(n, 1400, 7500, 0.3)
    kit.add(x, 0, tone(900 * np.exp(-t * 1.6) + 110, 0.45) * rise, 0, 1)
    for _ in range(60):
        kit.add(x, int(rng.beta(1, 2.6) * 2.2 * RATE), ring(rng.uniform(2500, 8000), 0.03, 260), rng.uniform(-1, 1), rng.uniform(0.05, 0.25))
    kit.save("base_field", still(room(x, 1.2, 0.25), 0.6), -7)


def radio():
    """Somebody presses the key of a radio, and lets it go: static between the two tones that missions to the moon used."""
    n = int(2.6 * RATE)
    x, t = np.zeros((n, 2)), np.arange(n) / RATE
    talk = np.clip((t - 0.1) / 0.02, 0, 1) * np.clip((2.3 - t) / 0.03, 0, 1)
    word = np.maximum(kit.noise(n, 1, 5, 0), 0)
    crackle = kit.noise(n, 500, 2600, 0.3)
    kit.add(x, 0, talk * crackle * (0.10 + 0.05 * word), 0.3, 1)
    for at, pitch in ((0.1, 2525), (2.0, 2475)):
        m = int(0.25 * RATE)
        kit.add(x, int(at * RATE), np.sin(TURN * pitch * np.arange(m) / RATE) * np.minimum(np.minimum(np.arange(m), m - np.arange(m)) / 200, 1), 0.3, 0.35)
    kit.save("space_radio", still(x, 0.1), -14)


def music():
    """For space: four wide chords that melt into each other, and a few high notes far apart. Loops."""
    each, chords = 14, ((38, 45, 50, 57, 64, 66), (35, 42, 50, 57, 61, 66), (43, 50, 55, 62, 66, 69), (33, 45, 52, 59, 62, 69))
    n = each * len(chords) * RATE
    x = np.zeros((n, 2))
    m = int(21 * RATE)  # longer than its place, so that each chord goes over into the next one
    t = np.arange(m) / RATE
    shape = np.sin(np.pi * np.clip(t / 21, 0, 1)) ** 1.4
    for i, chord in enumerate(chords):
        for j, note in enumerate(chord):
            pitch = 440 * 2 ** ((note - 69) / 12)
            for pan, off in ((-0.8, 0.9985), (0.1, 1.0), (0.8, 1.0013)):
                wave = np.zeros(m)
                for part in range(1, 7):
                    if pitch * part < 2400:
                        # High parts come later and go sooner, as if a filter opened
                        wave += np.sin(TURN * pitch * off * part * t + rng.uniform(0, 6)) * shape ** (1 + 0.35 * part) / part ** 1.35
                wave *= 1 + 0.10 * np.sin(TURN * rng.uniform(0.08, 0.2) * t + rng.uniform(0, 6))
                kit.add(x, i * each * RATE, wave, pan, (0.26, 0.28, 0.30, 0.28, 0.22, 0.18)[j])
    for at, note in ((3, 78), (6.5, 81), (17.5, 76), (22, 73), (31, 81), (33.5, 78), (38, 74), (46, 76), (51.5, 69)):
        pitch = 440 * 2 ** ((note - 69) / 12)
        for late, loud, pan in ((0, 0.30, 0.2), (0.75, 0.13, -0.6), (1.5, 0.07, 0.7), (2.25, 0.035, -0.5)):
            kit.add(x, int((at + late) * RATE), ring(pitch, 4, 1.3) + 0.25 * ring(pitch * 2, 4, 2.4), pan, loud)
    # The echo goes around the end of the loop
    twice = room(np.concatenate([x, x]), 4.0, 0.45, 2600)
    kit.save("space_music", twice[n:], -8)


def base():
    """Pumps behind the walls, air in the pipes, and now and then metal that gets warm or cold. Loops."""
    x = loop(32, (100, 520, 0.42, 5, 0.25, 0.8), (700, 2200, 0.05, 8, 0.4, 0.4), (26, 64, 0.55, 6, 0.5, 0.3))
    x = even(x, ((60, 0.22, 0), (120, 0.16, 0.3), (181, 0.05, -0.4), (722, 0.008, 0.5)))
    far = np.zeros_like(x)
    for _ in range(7):
        at, pan, pitch = rng.integers(len(x)), rng.uniform(-0.9, 0.9), rng.uniform(150, 420)
        for part, share in ((1, 1.0), (2.76, 0.5), (5.4, 0.2)):
            kit.add(far, at, ring(pitch * part, 1.0, 9 * part ** 0.5), pan, share * rng.uniform(0.2, 0.5))
    far = room(np.concatenate([far, far]), 2.6, 1.6, 1800)[len(x):]
    kit.save("base_air", x + 0.5 * far, -12)


def lens():
    """At the telescope: brass that turns with small clicks, and a long breath of air while the eye goes to the moon or back."""
    n = int(1.7 * RATE)
    x = np.zeros((n, 2))
    for i in range(13):
        at = int((0.06 + 1.35 * (i / 13) ** 0.85 + rng.uniform(0, 0.02)) * RATE)
        kit.add(x, at, ring(rng.uniform(2300, 2700), 0.05, 130) + 0.5 * ring(5200, 0.05, 200), rng.uniform(-0.2, 0.2), 0.35 * rng.uniform(0.6, 1))
    x[:, 0] += 0.10 * kit.noise(n, 400, 1500, 0.6) * np.sin(np.pi * np.arange(n) / n)
    kit.save("lens_turn", still(room(x, 0.3, 0.15), 0.2), -15)
    n = int(9.0 * RATE)
    share = np.arange(n) / n
    loud = np.sin(np.pi * share ** 0.8) ** 2
    x = np.stack([loud * (0.7 * kit.noise(n, 220, 1400, 0.7) * (1 - 0.6 * share) + 0.5 * kit.noise(n, 1400, 5200, 0.5) * share ** 2) for _ in range(2)], 1)
    for pitch, pan in ((55, 0), (82.5, -0.4), (110.4, 0.4)):
        kit.add(x, 0, tone(pitch * (1 + 1.0 * share ** 2), 0.28) * loud, pan, 1.0)
    kit.save("lens_way", still(x, 0.5), -13)


def hello():
    """What the air would carry from the moon, if there were any: three soft notes that bend, as from a glass."""
    n = int(3.2 * RATE)
    x = np.zeros((n, 2))
    for at, pitch, bend, pan in ((0.0, 620, 0.35, -0.3), (0.55, 830, -0.25, 0.3), (1.15, 700, 0.5, 0.0)):
        m = int(0.9 * RATE)
        u = np.arange(m) / m
        way = pitch * (1 + bend * u ** 2 + 0.02 * np.sin(TURN * 7 * u))
        kit.add(x, int(at * RATE), (tone(way) + 0.3 * tone(way * 2.01) + 0.12 * tone(way * 3.03)) * np.sin(np.pi * u) ** 1.5, pan, 0.4)
    kit.save("lens_hello", still(room(x, 1.8, 0.6), 0.5), -15)


if __name__ == "__main__":
    meadow(), steps(), cabin(), engines(), ramp(), land(), start(), field(), radio(), music(), base(), lens(), hello()
