"""Where the journey starts on the real Earth, and which pictures and heights it needs from there.

The land is a set of squares inside each other, from a few kilometers to a part of the globe. All
have about as many points and pixels, so that the land is sharp from every height.
"""

import math
import subprocess

import numpy as np

RADIUS = 6_360_000.0
SITE = (61.279, 13.45)  # latitude and longitude of the hangar, in a forest in Dalarna, Sweden

# Width in meters, points of the heights, and pixels of the picture. All are around the hangar.
SQUARES = {"land_1": (36_000.0, 4097, 4096), "land_2": (160_000.0, 4097, 8192), "land_3": (800_000.0, 4097, 8192),
           "land_4": (3_000_000.0, 2049, 8192)}
# Zoom of the tiles with heights.
HEIGHT_ZOOM = {"land_1": 12, "land_2": 11, "land_3": 9, "land_4": 7}
PIECE = 2048  # pixels of a downloaded picture
# Across and down.
PIECES = {"land_1": (2, 2), "land_2": (4, 4), "land_3": (4, 4), "land_4": (6, 3), "globe": (8, 4)}


def places(x, z):
    """Latitude and longitude, in degrees, below points of the plane that touches the Earth at the site."""
    up = np.sqrt(np.maximum(RADIUS**2 - x * x - z * z, 0)) / RADIUS
    east, north = x / RADIUS, -z / RADIUS
    lat, lon = (math.radians(v) for v in SITE)
    toward_pole = north * math.cos(lat) + up * math.sin(lat)
    outward = up * math.cos(lat) - north * math.sin(lat)
    return np.degrees(np.arcsin(np.clip(toward_pole, -1, 1))), np.degrees(lon + np.arctan2(east, outward))


def grid(points, wide):
    line = np.linspace(-wide / 2, wide / 2, points)
    return line[None, :].repeat(points, 0), line[:, None].repeat(points, 1)


def bounds(name):
    """West, south, east, and north of the pictures of a square."""
    if name == "globe":
        return -180.0, -90.0, 180.0, 90.0
    lat, lon = places(*grid(257, SQUARES[name][0] * 1.01))
    return tuple(round(float(v), 5) for v in (lon.min(), lat.min(), lon.max(), lat.max()))


def pictures(name):
    """The pieces of a picture as (file, address)."""
    west, south, east, north = bounds(name)
    across, down = PIECES[name]
    width, height = (east - west) / across, (north - south) / down
    for j in range(down):
        for i in range(across):
            box = (west + i * width, north - (j + 1) * height, west + (i + 1) * width, north - j * height)
            yield (f"earth/{name}_{i}_{j}.jpg", "https://tiles.maps.eox.at/wms?service=wms&request=getmap&version=1.1.1&layers=s2cloudless"
                   f"&styles=&srs=EPSG:4326&format=image/jpeg&width={PIECE}&height={PIECE}&bbox=" + ",".join(f"{v:.6f}" for v in box))


def mercator(lat, lon, zoom):
    """Place in pixels of the map of heights."""
    size = 256 * 2**zoom
    y = np.arcsinh(np.tan(np.radians(np.clip(lat, -85, 85)))) / math.pi
    return (lon / 360 + 0.5) * size, (0.5 - y / 2) * size


def height_tiles(name):
    zoom = HEIGHT_ZOOM[name]
    u, v = mercator(*places(*grid(1025, SQUARES[name][0] * 1.005)), zoom)
    # A pixel more, because heights are blended.
    tiles = {(int(i), int(j)) for d in (-1, 1) for i, j in np.unique(np.stack([(u + d) // 256, (v + d) // 256], -1).reshape(-1, 2), axis=0)}
    return zoom, sorted(tiles)


def heights(name):
    zoom, tiles = height_tiles(name)
    for i, j in tiles:
        yield f"heights/{zoom}_{i}_{j}.png", f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{zoom}/{i}/{j}.png"


def load(paths, size):
    """Many images of the same size at once, as (count, height, size, 3). Size is their width."""
    kind = {".png": "png", ".jpg": "mjpeg"}[paths[0].suffix]
    done = subprocess.run(["ffmpeg", "-v", "error", "-f", "image2pipe", "-c:v", kind, "-i", "-", "-f", "rawvideo", "-pix_fmt", "rgb24",
                           "-fps_mode", "passthrough", "-"], input=b"".join(path.read_bytes() for path in paths), capture_output=True, check=True)
    return np.frombuffer(done.stdout, np.uint8).reshape(len(paths), -1, size, 3)


def load_picture(folder, name):
    """All pieces of a picture as one."""
    across, down = PIECES[name]
    pieces = load([folder / file for file, _ in pictures(name)], PIECE)
    return pieces.reshape(down, across, PIECE, PIECE, 3).swapaxes(1, 2).reshape(down * PIECE, across * PIECE, 3)


def sample(field, u, v):
    """Blends the four pixels around each place, which is in pixels from the corner."""
    u, v = np.clip(u - 0.5, 0, field.shape[1] - 1.001), np.clip(v - 0.5, 0, field.shape[0] - 1.001)
    i, j = u.astype(np.int32), v.astype(np.int32)
    a, b = (u - i).astype(np.float32), (v - j).astype(np.float32)
    if field.ndim == 3:
        a, b = a[..., None], b[..., None]
    return ((field[j, i] * (1 - a) + field[j, i + 1] * a) * (1 - b) + (field[j + 1, i] * (1 - a) + field[j + 1, i + 1] * a) * b)


class Heights:
    """Meters above the sea, from the tiles of a square."""

    def __init__(self, folder, name):
        self.zoom, tiles = height_tiles(name)
        self.left, self.top = min(i for i, _ in tiles), min(j for _, j in tiles)
        wide, high = max(i for i, _ in tiles) - self.left + 1, max(j for _, j in tiles) - self.top + 1
        self.field = np.zeros((high * 256, wide * 256), np.float32)
        colors = load([folder / file for file, _ in heights(name)], 256).astype(np.float32)
        for (i, j), c in zip(tiles, colors):
            y, x = (j - self.top) * 256, (i - self.left) * 256
            self.field[y:y + 256, x:x + 256] = c[..., 0] * 256 + c[..., 1] + c[..., 2] / 256 - 32768

    def at(self, x, z):
        u, v = mercator(*places(x, z), self.zoom)
        # The bottom of the sea is covered.
        return np.maximum(sample(self.field, u - self.left * 256, v - self.top * 256), 0)
