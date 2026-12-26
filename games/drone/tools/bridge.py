"""Where the Golden Gate Bridge and its roads are, in the coordinates of make_terrain.py."""
import math

NORTH_TOWER = (-91.3, -625.2)  # 37.82553 N, 122.47925 W
SOUTH_TOWER = (61.9, 645.4)    # 37.81407 N, 122.47759 W
MIDDLE = tuple((a + b) / 2 for a, b in zip(NORTH_TOWER, SOUTH_TOWER))
LENGTH = math.dist(NORTH_TOWER, SOUTH_TOWER)
TO_NORTH = tuple((a - b) / LENGTH for a, b in zip(NORTH_TOWER, SOUTH_TOWER))
TO_EAST = (-TO_NORTH[1], TO_NORTH[0])
YAW = math.degrees(math.atan2(-TO_NORTH[0], -TO_NORTH[1]))
ROAD_HEIGHT = 72.0
PANEL = 15.24
SIDE_SPAN_END = 983.0


def at(north, east=0.0):
    """A place along the bridge, measured from its middle."""
    return (MIDDLE[0] + TO_NORTH[0] * north + TO_EAST[0] * east,
            MIDDLE[1] + TO_NORTH[1] * north + TO_EAST[1] * east)


def walk(points, height, end_height):
    """Panels along a curve through the points, as [x, y, z, yaw]."""
    lengths = [math.dist(a, b) for a, b in zip(points, points[1:])]
    total = sum(lengths)
    panels = []
    for i in range(int(total // PANEL)):
        along = (i + 0.5) * PANEL
        share = along / total
        for a, b, length in zip(points, points[1:], lengths):
            if along <= length:
                break
            along -= length
        t = min(along / length, 1.0)
        yaw = math.degrees(math.atan2(-(b[0] - a[0]), -(b[1] - a[1])))
        panels.append([a[0] + (b[0] - a[0]) * t, height + (end_height - height) * share,
                       a[1] + (b[1] - a[1]) * t, yaw])
    return panels


def smooth(points, rounds=3):
    """Cuts corners until the line looks curved."""
    for _ in range(rounds):
        cut = [points[0]]
        for a, b in zip(points, points[1:]):
            cut.append((a[0] * 0.75 + b[0] * 0.25, a[1] * 0.75 + b[1] * 0.25))
            cut.append((a[0] * 0.25 + b[0] * 0.75, a[1] * 0.25 + b[1] * 0.75))
        points = cut + [points[-1]]
    return points


def road():
    """Every panel of the bridge and its approaches."""
    span = walk([at(-SIDE_SPAN_END), at(SIDE_SPAN_END)], ROAD_HEIGHT, ROAD_HEIGHT)
    north = walk(smooth([at(SIDE_SPAN_END), at(1100), (-124, -1190), (-150, -1290), (-215, -1375),
                         (-300, -1445)]), ROAD_HEIGHT, ROAD_HEIGHT + 2)
    south = walk(smooth([at(-SIDE_SPAN_END), at(-1080), (124, 1210), (160, 1300), (225, 1385),
                         (320, 1455)]), ROAD_HEIGHT, 63.0)
    return span + north + south
