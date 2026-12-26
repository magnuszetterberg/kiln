"""Makes the wet street, the skyline, and the pictures of the display.

usage: make_images.py <project> <asphalt_02_diff.jpg> <asphalt_02_nor_gl.jpg>, both 1024 x 1024
"""
import pathlib
import subprocess
import sys

import numpy as np

project = pathlib.Path(sys.argv[1])


def load(path):
    raw = subprocess.run(["magick", str(path), "-depth", "8", "rgb:-"], capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(1024, 1024, 3).astype(float)


def save(path, pixels, *options):
    pixels = np.clip(pixels, 0, 255).astype(np.uint8)
    kind = {3: "rgb", 4: "rgba"}[pixels.shape[2]]
    subprocess.run(["magick", "-size", f"{pixels.shape[1]}x{pixels.shape[0]}", "-depth", "8", f"{kind}:-", *options,
                    str(project / path)], input=pixels.tobytes(), check=True)


def noise(size, wave, seed):
    """Random hills that repeat at the edges."""
    f = np.hypot(*np.meshgrid(np.fft.rfftfreq(size), np.fft.fftfreq(size)))
    field = np.fft.irfft2(np.fft.rfft2(np.random.default_rng(seed).standard_normal((size, size))) * np.exp(-((f * wave) ** 2) * 2), (size, size))
    return field / field.std()


def smoothstep(value, low, high):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


# --- Asphalt after rain: puddles are dark, flat, and smooth --------------------------------------------
asphalt, bumps = np.tile(load(sys.argv[2]), (2, 2, 1)), np.tile(load(sys.argv[3]), (2, 2, 1))
wet = smoothstep(noise(2048, 330, 3) + 0.35 * noise(2048, 90, 4) + 0.10 * noise(2048, 14, 5), 0.35, 0.85)[..., None]
save("textures/street.jpg", asphalt * (0.62 - 0.34 * wet), "-quality", "88")
flat = np.array([128.0, 128.0, 255.0])
save("textures/street_normal.jpg", bumps * (1 - wet) + flat * wet, "-quality", "92")
rough = 105 - 92 * wet[..., 0] + 8 * noise(2048, 40, 6) * (1 - wet[..., 0])
save("textures/street_rough.jpg", np.dstack([np.full_like(rough, 255), rough, np.zeros_like(rough)]), "-quality", "92")

# --- Lit windows of houses far away ----------------------------------------------------------------------
rng = np.random.default_rng(9)
city = np.zeros((512, 512, 3))
for row in range(0, 512, 16):
    for column in range(0, 512, 12):
        if rng.random() < 0.34:
            tint = np.array([[255, 190, 105], [255, 215, 150], [150, 190, 255], [255, 120, 190]][int(rng.choice(4, p=[0.5, 0.3, 0.15, 0.05]))])
            city[row + 5:row + 12, column + 3:column + 9] = tint * rng.uniform(0.25, 1)
save("textures/windows.png", city)

# --- The display -------------------------------------------------------------------------------------------
y, x = np.mgrid[0:256, 0:256] - 127.5


def picture(name, alpha, color):
    save(f"images/{name}", np.dstack([np.full_like(alpha, c) for c in color] + [alpha * 255]))


arrow = np.clip(np.minimum(70 - np.abs(y) - np.maximum(x - 20, 0) * 1.0, x + 100), 0, 1)
shaft = np.clip(np.minimum(np.minimum(34 - np.abs(y), x + 110), 30 - x), 0, 1)
head = np.clip(np.minimum(x - 10, 100 - x - np.abs(y)), 0, 1)
picture("go.png", np.maximum(shaft, head), (255, 225, 60))
wy, wx = np.mgrid[0:288, 0:512]
picture("shade.png", np.clip(np.hypot((wx - 256) / 256, (wy - 144) / 144) - 0.55, 0, 1) ** 1.5 * 0.95, (4, 0, 10))
fall = np.linspace(1, 0, 128)[:, None] ** 1.4 * np.ones((1, 16))
picture("top.png", fall * 0.85, (3, 0, 9))
bar = np.linspace(0, 1, 256)[None, :] * np.ones((32, 1))
shine = 1 - 0.45 * np.abs(np.linspace(-1, 1, 32))[:, None]
for name, a, b in (("health", (255, 40, 60), (255, 200, 50)), ("boss", (150, 20, 255), (255, 40, 160))):
    color = np.array(a) * (1 - bar[..., None]) + np.array(b) * bar[..., None]
    save(f"images/{name}.png", np.dstack([color * shine[..., None], np.full((32, 256), 255.0)]))
