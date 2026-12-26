"""Draws the coast, and the images of decals: posters, writing, cracks, dirt, and road markings. usage: make_images.py (needs numpy, scipy, Pillow)"""
import math
import pathlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy import ndimage

root = pathlib.Path(__file__).parent.parent
rng = np.random.default_rng(5)
ANTON = str(root / "fonts/Anton-Regular.ttf")


def rough(size, slope, seed):
    """Noise with less and less of the small, as in mountains."""
    r = np.random.default_rng(seed)
    f = np.fft.fftfreq(size)
    d = np.hypot(*np.meshgrid(f, f))
    d[0, 0] = 1
    n = np.fft.ifft2(np.fft.fft2(r.standard_normal((size, size))) / d ** slope).real
    return (n - n.mean()) / n.std()


# --- The coast: 1400 m wide, and 150 m from the bottom of the sea to the highest hill -----------------------------
SIZE, WIDE, TALL, SEA = 1025, 1400, 150, 40
x, z = np.meshgrid(np.linspace(-WIDE / 2, WIDE / 2, SIZE), np.linspace(-WIDE / 2, WIDE / 2, SIZE))
wobble = 26 * rough(SIZE, 2.0, 1)
# Land is where this is above 0: a coast on the left that bends, and a headland that reaches out from it
coast = -(x + 150 + wobble + 0.16 * z)
headland = 62 - np.hypot((x + 40) * 0.55, z + 40 + 0.2 * x) + 0.55 * wobble
land = np.maximum(coast, headland)
cliff = 21 * (1 / (1 + np.exp(-land / 3.2)))
hills = np.clip(coast - 60, 0, 400) * 0.16
height = cliff + hills + np.clip(land, 0, 60) * 0.05 + (2.2 * rough(SIZE, 1.6, 2) + 0.7 * rough(SIZE, 1.1, 3)) * np.clip(0.35 + land / 60, 0.35, 1.3)
height -= np.clip(-land, 0, 200) * 0.17 + 3.0
# The lighthouse needs even ground
spot = np.exp(-(np.hypot(x - 22, z + 44) / 13) ** 4)
level = float(height[np.hypot(x - 22, z + 44) < 5].mean())
height = height * (1 - spot) + level * spot
print("the lighthouse stands at", round(level, 2))
gray = np.clip((height + SEA) / TALL, 0, 1)
Image.fromarray((gray * 65535).astype(np.uint16)).save(root / "terrain/coast.png")
gx, gz = np.gradient(height, WIDE / (SIZE - 1))
steep = np.hypot(gx, gz) + 0.08 * rough(SIZE, 1.0, 4)
grass = np.clip((0.62 - steep) / 0.22, 0, 1) * np.clip((height - 3.5) / 3, 0, 1)
Image.fromarray(np.stack([grass * 255, (1 - grass) * 255, grass * 0], -1).astype(np.uint8)).save(root / "terrain/coast_layers.png")


# --- Decals ----------------------------------------------------------------------------------------------------------
def save(name, image, size=None):
    if size:
        image = image.resize(size, Image.LANCZOS)
    image.save(root / f"textures/{name}.png")


def worn(alpha, amount, seed, slope=1.1):
    n = rough(max(alpha.size), slope, seed)[:alpha.size[1], :alpha.size[0]]
    keep = np.clip((n + amount) * 3, 0, 1)
    return Image.fromarray((np.asarray(alpha) * keep).astype(np.uint8))


def text(size, words, font_size, spacing=0):
    mask = Image.new("L", size)
    draw = ImageDraw.Draw(mask)
    font = ImageFont.truetype(ANTON, font_size)
    box = draw.multiline_textbbox((0, 0), words, font=font, align="center", spacing=spacing)
    draw.multiline_text(((size[0] - box[0] - box[2]) / 2, (size[1] - box[1] - box[3]) / 2), words, 255, font=font, align="center", spacing=spacing)
    return mask


def poster(name, back, front, words, seed, circle):
    w, h = 768, 1088
    image = Image.new("RGB", (w, h), back)
    draw = ImageDraw.Draw(image)
    cx, cy, r = circle
    for i in range(9):
        k = r * (1 - i / 9)
        draw.ellipse((cx - k, cy - k, cx + k, cy + k), fill=front if i % 2 == 0 else back)
    image.paste(front, (0, h - 390), text((w, 390), words, 300))
    shade = 1 - 0.10 * np.clip(rough(1088, 1.3, seed)[:, :w], -1, 2)[..., None]
    pixels = np.clip(np.asarray(image) * shade, 0, 255).astype(np.uint8)
    alpha = Image.new("L", (w, h), 0)
    ImageDraw.Draw(alpha).rectangle((10, 10, w - 10, h - 10), fill=255)
    edge = np.asarray(alpha) * (np.minimum.reduce([*np.meshgrid(np.arange(w), np.arange(h)), *np.meshgrid(np.arange(w)[::-1], np.arange(h)[::-1])]) > 14 + 9 * rough(1088, 1.2, seed + 1)[:, :w])
    save(name, Image.fromarray(np.dstack([pixels, edge.astype(np.uint8)])))


poster("poster_1", (214, 190, 150), (170, 32, 22), "KILN", 11, (384, 370, 300))
poster("poster_2", (18, 34, 62), (240, 170, 40), "LIVE", 12, (384, 370, 300))
poster("poster_3", (225, 222, 212), (18, 20, 24), "NOW", 13, (384, 370, 300))

# Writing from a spray can, that runs down
mask = text((2048, 768), "CLOSE THE GAP", 345).transform((2048, 768), Image.AFFINE, (1, 0.16, -70, 0.04, 1, -40), Image.BICUBIC)
thick = mask.filter(ImageFilter.MaxFilter(25)).filter(ImageFilter.GaussianBlur(4))
runs = np.asarray(thick).astype(float)
for _ in range(26):
    cx = rng.integers(140, 1900)
    rows = np.nonzero(runs[:, cx] > 200)[0]
    if len(rows):
        wide = rng.integers(3, 7)
        runs[rows[-1]:min(rows[-1] + rng.integers(40, 190), 767), cx - wide:cx + wide] = 255
outline = Image.fromarray(runs.astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.6))
inside = np.asarray(mask.filter(ImageFilter.GaussianBlur(2))).astype(float)[..., None] / 255
rows = np.linspace(0, 1, 768)[:, None, None]
fill = np.array([20, 220, 235]) * (1 - rows) + np.array([245, 40, 150]) * rows
save("writing", Image.fromarray(np.dstack([(fill * inside + np.array([250, 248, 240]) * (1 - inside)).astype(np.uint8), np.asarray(outline)])))


def cracks(size, seed):
    r = np.random.default_rng(seed)
    big = Image.new("L", (size * 2, size * 2))
    draw = ImageDraw.Draw(big)

    def run(px, py, angle, width, length):
        while width > 0.8 and length > 0:
            step = r.uniform(12, 34)
            angle += r.normal(0, 0.45)
            nx, ny = px + math.cos(angle) * step, py + math.sin(angle) * step
            draw.line((px, py, nx, ny), fill=255, width=int(width))
            if r.random() < 0.16:
                run(nx, ny, angle + r.choice((-1, 1)) * r.uniform(0.5, 1.2), width * 0.65, length * 0.6)
            px, py, width, length = nx, ny, width * 0.965, length - step
    for i in range(6):
        run(size, size, i * math.pi / 3 + r.uniform(-0.3, 0.3), 13, size * 0.95)
    return big.resize((size, size), Image.LANCZOS)


crack = cracks(1024, 3)
save("crack", Image.merge("RGBA", [Image.new("L", crack.size, 8)] * 3 + [crack]))


def bumps(name, high, strength):
    gy, gx = np.gradient(ndimage.gaussian_filter(high, 1.0))
    n = np.dstack([-gx * strength, gy * strength, np.ones_like(high)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    Image.fromarray(((n * 0.5 + 0.5) * 255).astype(np.uint8)).save(root / f"textures/{name}.png")


bumps("crack_normal", -np.asarray(crack.filter(ImageFilter.GaussianBlur(2))).astype(float) / 255, 9)

# A bullet hole: a dark middle, and a bright broken edge around it
s = 512
yy, xx = np.mgrid[-1:1:s * 1j, -1:1:s * 1j]
d, a = np.hypot(xx, yy), np.arctan2(yy, xx)
chip = 0.60 + 0.07 * np.sin(a * 5 + 1) + 0.06 * np.sin(a * 11 + 2) + 0.04 * np.sin(a * 23)
broken = np.clip((chip - d) * 18, 0, 1)
hole = np.clip((0.17 + 0.02 * np.sin(a * 7) - d) * 30, 0, 1)
tone = (165 + 26 * rough(s, 1.0, 8)) * (1 - hole) + 6 * hole
save("hole", Image.fromarray(np.dstack([np.clip(tone, 0, 255)] * 3 + [broken * 255]).astype(np.uint8)))
bumps("hole_normal", -1.6 * np.clip(1 - d / np.maximum(chip, 0.1), 0, 1) - hole + 0.05 * rough(s, 1.0, 9), 24)

# Puddles only change how rough the road is, and dirt runs down walls
wet = np.clip((ndimage.gaussian_filter(rough(1024, 1.9, 21), 3) - 0.1) * 5, 0, 1) * np.clip((1 - np.hypot(*np.mgrid[-1:1:1024j, -1:1:1024j])) * 4, 0, 1)
save("puddle", Image.fromarray(np.dstack([np.full((1024, 1024), 255)] * 3 + [wet * 255]).astype(np.uint8)))
streaks = np.clip(ndimage.gaussian_filter1d(np.random.default_rng(4).standard_normal((1, 1024)), 5, axis=1) * 3.0, 0, 1) * np.exp(-np.linspace(0, 3.4, 1024))[:, None]
streaks = np.clip(streaks * (1 + 0.5 * rough(1024, 1.1, 6)) * np.clip(np.linspace(0, 30, 1024), 0, 1)[:, None], 0, 1)
streaks *= np.clip(np.minimum(np.arange(1024), np.arange(1024)[::-1]) / 60, 0, 1)[None]
save("dirt", Image.fromarray(np.dstack([np.full((1024, 1024), v) for v in (34, 27, 20)] + [streaks * 235]).astype(np.uint8)))

# Paint on the road: a crossing, and an arrow
crossing = Image.new("L", (1024, 512))
draw = ImageDraw.Draw(crossing)
for i in range(7):
    draw.rectangle((30 + i * 142, 20, 30 + i * 142 + 82, 492), fill=235)
crossing = worn(crossing, 1.15, 31)
save("crossing", Image.merge("RGBA", [Image.new("L", crossing.size, 225)] * 3 + [crossing]))
arrow = Image.new("L", (512, 1024))
draw = ImageDraw.Draw(arrow)
draw.polygon(((256, 20), (480, 400), (330, 400), (330, 1000), (182, 1000), (182, 400), (32, 400)), fill=235)
arrow = worn(arrow, 1.1, 32)
save("arrow", Image.merge("RGBA", [Image.new("L", arrow.size, 225)] * 3 + [arrow]))

# What stands behind the glass
w, h = 2048, 1024
panel = np.zeros((h, w, 3))
yy, xx = np.mgrid[0:h, 0:w]
panel[((xx + yy) // 64) % 2 == 0] = (1.0, 0.36, 0.06)
panel[((xx + yy) // 64) % 2 == 1] = (0.03, 0.05, 0.10)
band = np.asarray(text((w, h), "REFRACTION", 480)).astype(float)[..., None] / 255
panel = panel * (1 - band) + np.array([0.96, 0.95, 0.9]) * band
Image.fromarray((panel * 255).astype(np.uint8)).save(root / "textures/panel.png")
