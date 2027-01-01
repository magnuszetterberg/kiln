"""Where everything is: the hills, the road, and the trees. Y is up, and the road runs along Z."""
import numpy as np

SIZE = 2048.0  # meters of land, with a point in each meter
POINTS = 2049
LOW, HIGH = -40.0, 80.0  # of the image with the heights
END = 960.0  # the road goes from -END to END
WIDE = 3.4  # half of the road


def smooth(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def road(z):
    """The X of the middle of the road. Must match visit.lua."""
    return 62 * np.sin(z / 150) + 24 * np.sin(z / 57 + 1)


def hills(x, z):
    return (15 * np.sin(x / 190 + 0.6) * np.cos(z / 230 - 0.4) + 7 * np.sin(x / 83 + 1.7 * np.sin(z / 140)) * np.cos(z / 97 + 0.8)
            + 1.6 * np.sin(x / 23 + 1.3 * np.sin(z / 31)) * np.cos(z / 27 + x / 61) + 0.22 * np.sin(x / 4.1 + z / 9.3) * np.cos(z / 3.7 - x / 11))


def level(z):
    """The height of the road: that of the hills, without the short bumps."""
    steps = np.linspace(-45, 45, 31)
    weights = np.exp(-(steps / 22) ** 2)
    return sum(w * hills(road(z + d), z + d) for w, d in zip(weights, steps)) / weights.sum()


def beside(x, z):
    """Meters from the middle of the road, negative on the left. Good enough, because it never turns far from Z."""
    slope = (road(z + 0.5) - road(z - 0.5))
    return (x - road(z)) / np.sqrt(1 + slope ** 2)


def ground(x, z):
    x, z = np.asarray(x, float), np.asarray(z, float)
    off = np.abs(beside(x, z))
    k = smooth((off - 7.5) / 26)
    ditch = -0.75 * np.exp(-((off - 7.0) / 1.5) ** 2)
    # Lower below the road, so that the land never comes through it, also where it has few triangles far away
    below = -0.45 * (1 - smooth((off - WIDE + 1.1) / 1.0))
    return level(z) * (1 - k) + hills(x, z) * k + ditch + below
