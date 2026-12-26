"""Makes the landscape around the road, and places everything that grows on it. usage: make_terrain.py <project>

Writes terrain/ and scripts/stage.lua.
"""
import json
import math
import pathlib
import struct
import subprocess
import sys
import zlib

import numpy as np

import stage

SIZE, POINTS = 1840.0, 2049
TOP = 150.0
project = pathlib.Path(sys.argv[1])
rng = np.random.default_rng(12)
axis = np.linspace(-SIZE / 2, SIZE / 2, POINTS)
CELL = axis[1] - axis[0]


def noise(points, wave, seed):
    """Smooth random hills with a typical distance between tops, from -1 to 1."""
    own = np.random.default_rng(seed)
    f = np.hypot(*np.meshgrid(np.fft.rfftfreq(points, SIZE / points), np.fft.fftfreq(points, SIZE / points)))
    spectrum = np.fft.rfft2(own.standard_normal((points, points))) * np.exp(-((f * wave) ** 2) * 2)
    field = np.fft.irfft2(spectrum, (points, points))
    return field / np.abs(field).max()


def enlarge(field):
    """To the full number of points, without steps."""
    at = np.linspace(0, field.shape[0] - 1, POINTS)
    i = np.minimum(at.astype(int), field.shape[0] - 2)
    t = at - i
    rows = field[i] * (1 - t[:, None]) + field[i + 1] * t[:, None]
    return rows[:, i] * (1 - t) + rows[:, i + 1] * t


def smoothstep(value, low, high):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def blur(values, sigma):
    reach = int(sigma * 3)
    weights = np.exp(-0.5 * (np.arange(-reach, reach + 1) / sigma) ** 2)
    return np.convolve(np.pad(values, reach, mode="edge"), weights / weights.sum(), "valid")


# --- The land without a road ---------------------------------------------------------------------
x, z = np.meshgrid(axis, axis)
land = 60 + 46 * enlarge(noise(513, 260, 1)) + 15 * enlarge(noise(513, 90, 2)) + 3.0 * enlarge(noise(1025, 24, 3))
edge = np.maximum(np.abs(x), np.abs(z))
land += 45 * smoothstep(edge, 730, 915)
clearing = enlarge(noise(513, 170, 7))

# --- The height of the road ------------------------------------------------------------------------
road, corners = stage.plan()
road = np.array(road)
length = len(road)


def sample(field, px, pz):
    column, row = (px + SIZE / 2) / CELL, (pz + SIZE / 2) / CELL
    i, j = np.clip(row.astype(int), 0, POINTS - 2), np.clip(column.astype(int), 0, POINTS - 2)
    v, u = row - i, column - j
    return (field[i, j] * (1 - u) + field[i, j + 1] * u) * (1 - v) + (field[i + 1, j] * (1 - u) + field[i + 1, j + 1] * u) * v


ground = sample(land, road[:, 0], road[:, 1])
for smooth in range(18, 200, 4):  # never steeper than 13 %
    level = blur(ground, smooth)
    if np.abs(np.diff(level)).max() < 0.13:
        break

# Crests on long straights, where cars take off.
busy = np.zeros(length)
for corner in corners:
    if stage.grade(corner["radius"]) < 6:
        busy[max(0, corner["at"] - 55):corner["at"] + int(corner["arc"]) + 25] = 1
crests, at = [], 160
while at < length - 160:
    if busy[at - 20:at + 45].max() == 0:
        height = float(rng.uniform(0.75, 1.35))
        s = np.arange(length) - at
        # It climbs over 18 m and drops within 9.
        level += height * np.where(s < 0, np.exp(-0.5 * (s / 9) ** 2), np.exp(-0.5 * (s / 5.5) ** 2))
        crests.append((at, height))
        at += 230
    at += 6
bumps = blur(rng.standard_normal(length), 2.2)
level += 0.030 * bumps / bumps.std()

# --- Carve it --------------------------------------------------------------------------------------
REACH = 34.0
distance = np.full((POINTS, POINTS), 1e3, np.float32)
side = np.zeros((POINTS, POINTS), np.float32)
height = np.zeros((POINTS, POINTS), np.float32)
along = np.zeros((POINTS, POINTS), np.float32)
for i in range(0, length - 2, 2):
    a, b = road[i], road[min(i + 2, length - 1)]
    row0, row1 = (int((min(a[1], b[1]) - REACH + SIZE / 2) / CELL), int((max(a[1], b[1]) + REACH + SIZE / 2) / CELL) + 2)
    col0, col1 = (int((min(a[0], b[0]) - REACH + SIZE / 2) / CELL), int((max(a[0], b[0]) + REACH + SIZE / 2) / CELL) + 2)
    window = np.s_[max(0, row0):row1, max(0, col0):col1]
    d = b - a
    wx, wz = x[window] - a[0], z[window] - a[1]
    t = np.clip((wx * d[0] + wz * d[1]) / (d @ d), 0, 1)
    off_x, off_z = wx - t * d[0], wz - t * d[1]
    far = np.hypot(off_x, off_z)
    near = far < distance[window]
    distance[window] = np.where(near, far, distance[window])
    side[window] = np.where(near, np.sign(d[0] * off_z - d[1] * off_x), side[window])  # 1 is right
    height[window] = np.where(near, level[i] * (1 - t) + level[min(i + 2, length - 1)] * t, height[window])
    along[window] = np.where(near, i + 2 * t, along[window])

half = stage.WIDTH / 2
wander = 0.35 * np.sin(along * 0.05) + 0.2 * np.sin(along * 0.13 + 1)
ruts = np.exp(-0.5 * ((np.abs(distance * side - wander) - 0.85) / 0.4) ** 2) * (distance < half)
profile = 0.03 * smoothstep(distance, 0, half)
profile += 0.16 * np.exp(-0.5 * ((distance - half - 0.7) / 0.45) ** 2)       # loose stones at the edge
profile -= 0.45 * np.exp(-0.5 * ((distance - half - 2.6) / 0.75) ** 2)       # ditch
blend = smoothstep(distance, half + 2.6, half + 23)
heights = (height + profile) * (1 - blend) + land * blend
heights += 0.10 * enlarge(noise(2049, 5, 9)) * smoothstep(distance, half + 1, half + 6)

# --- Places for houses -----------------------------------------------------------------------------
occupied = np.zeros((POINTS, POINTS), bool)
copies = {name: [] for name in ("cottage", "barn", "fence", "tape", "sign", "sign_left", "logs", "bale", "fan_a", "fan_b", "fan_c")}


def beside(at, off, turn=0.0):
    """A place next to the road: how far along, how far to the right, and turned from its direction."""
    at = int(np.clip(at, 1, length - 2))
    d = road[at + 1] - road[at - 1]
    d = d / np.hypot(*d)
    yaw = math.degrees(math.atan2(-d[0], -d[1]))
    return road[at][0] - d[1] * off, road[at][1] + d[0] * off, yaw + turn


def cells_around(px, pz, radius):
    row, column = int((pz + SIZE / 2) / CELL), int((px + SIZE / 2) / CELL)
    reach = int(radius / CELL) + 1
    window = np.s_[max(0, row - reach):row + reach, max(0, column - reach):column + reach]
    return window, np.hypot(x[window] - px, z[window] - pz)


def occupy(px, pz, radius):
    window, far = cells_around(px, pz, radius)
    occupied[window] |= far < radius


def put(name, at, off, turn=0.0, sink=0.0, size=1.0, clear=0.0):
    px, pz, yaw = beside(at, off, turn)
    ground = float(sample(heights, np.array([px]), np.array([pz]))[0])
    copies[name].append([round(px, 2), round(ground - sink, 2), round(pz, 2), round(yaw % 360), size])
    if clear:
        occupy(px, pz, clear)


crowds = []
tight = [c for c in corners if stage.grade(c["radius"]) <= 2]
farms = []
for at in range(260, length - 200, 37):
    if any(abs(at - other) < 420 for other in farms):
        continue
    away = 1 if rng.random() < 0.5 else -1
    px, pz, _ = beside(at, 25 * away)
    if any(abs(at - c["at"] - c["arc"] / 2) < 60 for c in tight):
        continue
    window, far = cells_around(px, pz, 24)
    if distance[window][far < 11].min() < 12 or np.ptp(heights[window][far < 16]) > 7:
        continue
    farms.append(at)
    house = "barn" if len(farms) % 3 == 0 else "cottage"
    blend = 1 - smoothstep(far, 11, 23)
    blend *= smoothstep(distance[window], half + 3, half + 9)
    heights[window] = heights[window] * (1 - blend) + (level[at] + 0.3) * blend
    clearing[window] = np.maximum(clearing[window], 0.5 * (1 - smoothstep(far, 18, 30)))
    put(house, at, 25 * away, -90 * away, 0.0, 1.0, 15)
    for step in range(-26, 27, 4):
        if abs(step) > 3:
            put("fence", at + step, 8.6 * away, 90, 0.1, 1.0, 1.6)
    if house == "barn":
        for step in range(5):
            put("bale", at + 16 + step * 2, (19 + (step % 2) * 2.2) * away, rng.uniform(0, 180), 0.03, 1.0, 2)

# --- Around tight corners --------------------------------------------------------------------------
for number, corner in enumerate(corners):
    out = -1 if corner["turn"] > 0 else 1
    middle = corner["at"] + corner["arc"] / 2
    if stage.grade(corner["radius"]) <= 3:
        px, pz, yaw = beside(middle, (half + 2.0) * out)
        before = beside(corner["at"], 0)[2]
        ground = float(sample(heights, np.array([px]), np.array([pz]))[0])
        copies["sign" if corner["turn"] > 0 else "sign_left"].append([round(px, 2), round(ground, 2), round(pz, 2), round(before % 360), 1.0])
        occupy(px, pz, 2.5)
    if stage.grade(corner["radius"]) <= 2 or number % 6 == 0:
        # People stand inside of the corner, where no car flies to.
        base = corner["at"] - 24
        px, pz, _ = beside(base, -out * 11)
        crowds.append([round(px, 1), round(float(sample(heights, np.array([px]), np.array([pz]))[0]) + 1.5, 1), round(pz, 1)])
        for step in range(-12, 13, 4):
            put("tape", base + step, -out * 9.4, 90, 0.0, 1.0, 2.5)
        for person in range(int(rng.integers(9, 17))):
            put(("fan_a", "fan_b", "fan_c")[int(rng.integers(3))], base + rng.uniform(-13, 13), -out * rng.uniform(10.2, 13.5),
                (-90 if -out > 0 else 90) + rng.uniform(-25, 25), 0.03, round(float(rng.uniform(0.92, 1.06)), 2), 1.0)
for at in range(150, length - 100, 390):
    if min(abs(at - farm) for farm in farms) > 60 and min(abs(at - c["at"]) for c in tight) > 60:
        put("logs", at, (half + 4.4) * (1 if rng.random() < 0.5 else -1), 90, 0.05, 1.0, 4)


def save_heights(path, values):
    rows = np.clip(values / TOP * 65535, 0, 65535).round().astype(">u2")
    # Each row as the difference to the one above, which makes the file much smaller.
    pixels = np.frombuffer(rows.tobytes(), np.uint8).reshape(POINTS, -1)
    pixels = np.vstack([pixels[:1], np.diff(pixels, axis=0)])
    raw = b"".join(b"\2" + row.tobytes() for row in pixels)

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", POINTS, POINTS, 16, 0, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def save_image(path, pixels, kind, *options):
    rows, columns = pixels.shape[:2]
    subprocess.run(["magick", "-size", f"{columns}x{rows}", "-depth", "8", f"{kind}:-", *options, str(path)],
                   input=np.clip(pixels, 0, 255).astype(np.uint8).tobytes(), check=True)


save_heights(project / "terrain/heights.png", heights)

# --- What covers the ground ------------------------------------------------------------------------
slope_x, slope_z = np.gradient(heights, CELL)
steep = np.hypot(slope_x, slope_z)
detail = enlarge(noise(2049, 7, 21))
gravel = 1 - smoothstep(distance + detail * 1.1, half - 0.3, half + 0.9)
rock = smoothstep(steep + detail * 0.35, 0.75, 1.0) * (1 - gravel)
meadow = np.maximum(smoothstep(clearing + detail * 0.12, 0.30, 0.40), 1 - smoothstep(distance + detail * 2.5, half + 4, half + 8))
meadow *= (1 - gravel) * (1 - rock)
forest = np.clip(1 - gravel - rock - meadow, 0, 1)
small = np.s_[:-1, :-1]
# The alpha channel holds the fourth layer, so do not let the program throw away "invisible" colors.
save_image(project / "terrain/weights.png", np.dstack([forest, gravel, meadow, rock])[small] * 255, "rgba")

patches = enlarge(noise(1025, 26, 31))
bright = 0.80 + 0.13 * patches + 0.05 * detail
bright = bright * (1 - gravel) + (0.86 + 0.06 * detail - 0.20 * ruts + 0.10 * np.exp(-0.5 * (distance / 0.4) ** 2)) * gravel
tint = np.dstack([bright * (1 + 0.05 * patches), bright, bright * (1 - 0.05 * patches)])
save_image(project / "terrain/tint.jpg", tint[small] * 255, "rgb", "-quality", "90")

# --- Plants and stones -----------------------------------------------------------------------------


def scatter(name, count, spacing, chance, sizes, sink=0.0, tries=30):
    """Places things apart from each other where chance(px, pz, rows, columns) allows it."""
    cells = int(SIZE / spacing)
    taken = np.zeros((cells + 1, cells + 1), bool)
    px, pz = rng.uniform(-SIZE / 2 + 5, SIZE / 2 - 5, (2, count * tries))
    rows, columns = ((pz + SIZE / 2) / CELL).astype(int), ((px + SIZE / 2) / CELL).astype(int)
    allowed = (rng.random(len(px)) < chance(px, pz, rows, columns)) & ~occupied[rows, columns]
    ground = sample(heights, px, pz)
    places = []
    for i in np.flatnonzero(allowed):
        cell = int((px[i] + SIZE / 2) / spacing), int((pz[i] + SIZE / 2) / spacing)
        if taken[cell]:
            continue
        taken[cell] = True
        places.append([round(float(px[i]), 2), round(float(ground[i]) - sink, 2), round(float(pz[i]), 2),
                       int(rng.integers(360)), round(float(rng.uniform(*sizes)), 2)])
        if len(places) == count:
            break
    (project / f"terrain/{name}.copies.json").write_text(json.dumps({"copies": places}) + "\n")
    print(name, len(places))
    return places


def woods(limit, thick, thin):
    def chance(px, pz, rows, columns):
        d, open_ = distance[rows, columns], clearing[rows, columns]
        return np.where((d > limit) & (steep[rows, columns] < 0.9), np.where(open_ > 0.33, thin, thick), 0) * \
            np.where(d < 60, 1.0, 0.16)
    return chance


def verge(near, far, strength):
    def chance(px, pz, rows, columns):
        d = distance[rows, columns]
        return ((d > near) & (d < far)) * strength * np.where(d < near + 4, 1, 0.35)
    return chance


scatter("spruce", 11000, 3.2, woods(half + 4.2, 0.8, 0.012), (0.85, 1.6), 0.15)
scatter("pine", 5500, 3.6, woods(half + 4.6, 0.5, 0.02), (0.85, 1.35), 0.15)
scatter("birch", 2200, 3.6, lambda px, pz, r, c: woods(half + 4.0, 0.10, 0.05)(px, pz, r, c) * np.where(distance[r, c] < 22, 5, 1), (0.8, 1.3), 0.1)
scatter("grass", 60000, 0.55, verge(half + 0.7, half + 13, 0.9), (0.7, 1.5), 0.03, 60)
scatter("bush", 6000, 1.6, verge(half + 3.8, half + 26, 0.5), (0.6, 1.5), 0.08, 60)
scatter("rock", 1500, 3.0, verge(half + 3.4, half + 30, 0.35), (0.4, 1.6), 0.12, 60)

for name, places in copies.items():
    (project / f"terrain/{name}.copies.json").write_text(json.dumps({"copies": places}) + "\n")
(project / "terrain/crowds.json").write_text(json.dumps(crowds) + "\n")
print({name: len(places) for name, places in copies.items()})

# --- The road for the scripts ----------------------------------------------------------------------
notes = stage.notes(corners, crests, length)
lines = ["-- Made by tools/make_terrain.py: the middle of the road, one point every 4 meters.", "shared.stage = {", "    points = {"]
row = []
for i in range(0, length, 4):
    row.append(f"vec3({road[i][0]:.2f}, {level[i]:.2f}, {road[i][1]:.2f})")
    if len(row) == 4:
        lines.append("        " + ", ".join(row) + ",")
        row = []
if row:
    lines.append("        " + ", ".join(row) + ",")
lines += ["    },", "    -- Distance, kind, direction, extra words, and meters to the next one.", "    notes = {"]
lines += [f'        {{{n[0]}, "{n[1]}", "{n[2]}", "{n[3]}", {n[4]}}},' for n in notes] + ["    },", "}"]
(project / "scripts/stage.lua").write_text("\n".join(lines) + "\n")
print("road smoothed over", smooth, "m, land from", round(float(land.min())), "to", round(float(land.max())))
print(length, "m of road,", len(notes), "notes,", len(crests), "crests, climbs", round(float(np.abs(np.diff(level)).sum())), "m")
if len(sys.argv) > 2:  # a map to look at
    shade = np.clip(0.62 + slope_x * 0.5 - slope_z * 0.5, 0, 1)
    view = np.dstack([shade * 105, shade * 125, shade * 85])
    view[distance < 5] = (235, 200, 150)
    save_image(sys.argv[2], view[::2, ::2], "rgb")
