"""The road of the rally: where it goes, how high it is, and what the co-driver says about it."""
import math
import random

# Corners of the road from start to finish, as X and Z in meters. The road is straight between them.
CORNERS = [
    (-690, 700), (-600, 610), (-500, 640), (-400, 700), (-270, 660), (-170, 540), (-240, 430), (-350, 400),
    (-470, 340), (-590, 420), (-700, 330), (-640, 200), (-510, 150), (-380, 210), (-250, 150), (-130, 220),
    (-70, 350), (10, 480), (110, 620), (250, 690), (400, 640), (440, 510), (340, 430), (210, 400), (160, 290),
    (250, 200), (380, 250), (490, 340), (610, 430), (720, 330), (670, 190), (540, 110), (400, 60), (260, 80),
    (120, 100), (0, 40), (-110, -50), (-240, -20), (-390, 30), (-540, -20), (-660, -130), (-590, -260),
    (-440, -240), (-320, -160), (-190, -170), (-110, -280), (-180, -390), (-310, -430), (-450, -440),
    (-600, -500), (-620, -640), (-480, -710), (-330, -640), (-200, -570), (-80, -490), (40, -390), (60, -250),
    (170, -160), (310, -140), (440, -200), (460, -330), (340, -400), (230, -480), (250, -620), (380, -690),
    (540, -640), (650, -520), (690, -380), (670, -240), (710, -100)]
WIDTH = 6.0
STEP = 1.0


def _radius(turn, chance):
    """A corner that turns more is also tighter, with some surprises."""
    if turn > 100:
        return chance.uniform(13, 19)
    if turn > 72:
        return chance.uniform(20, 42)
    if turn > 45:
        return chance.uniform(32, 85)
    return chance.uniform(80, 210)


def plan():
    """Returns the points of the middle of the road, STEP apart, and its corners."""
    chance = random.Random(4)
    points, corners = [CORNERS[0]], []
    for before, here, after in zip(CORNERS, CORNERS[1:], CORNERS[2:]):
        a = math.atan2(here[1] - before[1], here[0] - before[0])
        b = math.atan2(after[1] - here[1], after[0] - here[0])
        turn = (b - a + math.pi) % (2 * math.pi) - math.pi
        shortest = min(math.dist(before, here), math.dist(here, after)) * 0.48
        radius = min(_radius(abs(math.degrees(turn)), chance), shortest / math.tan(max(abs(turn), 0.02) / 2))
        cut = radius * math.tan(abs(turn) / 2)
        start = (here[0] - math.cos(a) * cut, here[1] - math.sin(a) * cut)
        side = math.copysign(1, turn)
        middle = (start[0] - math.sin(a) * radius * side, start[1] + math.cos(a) * radius * side)
        corners.append({"turn": math.degrees(turn), "radius": radius, "start": start, "arc": abs(turn) * radius})
        count = max(3, int(radius * abs(turn) / 2))
        for i in range(count + 1):
            angle = a + turn * i / count
            points.append((middle[0] + math.sin(angle) * radius * side, middle[1] - math.cos(angle) * radius * side))
    points.append(CORNERS[-1])
    points = _even(points)
    # Ease in and out of the corners, as real roads do.
    for _ in range(3):
        points = [points[0]] + [((a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3)
                                for a, b, c in zip(points, points[1:], points[2:])] + [points[-1]]
    points = _even(points)
    for corner in corners:
        corner["at"] = min(range(len(points)), key=lambda i: math.dist(points[i], corner["start"]))
    return points, corners


def _even(points):
    """The same line with points STEP apart."""
    result, left = [points[0]], STEP
    for a, b in zip(points, points[1:]):
        length = math.dist(a, b)
        at = left
        while at <= length:
            result.append((a[0] + (b[0] - a[0]) * at / length, a[1] + (b[1] - a[1]) * at / length))
            at += STEP
        left = at - length
    return result


def grade(radius):
    """How fast a corner is, from 1 to 6, or 0 for a hairpin."""
    for number, limit in enumerate((20, 27, 38, 55, 85, 130)):
        if radius < limit:
            return number
    return 6


def notes(corners, crests, length):
    """What the co-driver reads: [distance, kind, direction, extra, meters to the next note]."""
    result = []
    for corner in corners:
        number = grade(corner["radius"])
        extra = "long" if corner["arc"] > 75 else "short" if corner["arc"] < 14 else ""
        result.append([corner["at"], "hairpin" if number == 0 else str(number),
                       "right" if corner["turn"] > 0 else "left", extra])
    for at, height in crests:
        result.append([at, "jump" if height > 1.05 else "crest", "", ""])
    result.append([length - 1, "finish", "", ""])
    result.sort()
    for note, following in zip(result, result[1:] + [None]):
        note.append(following[0] - note[0] if following else 0)
    return result


if __name__ == "__main__":
    road, turns = plan()
    print(len(road), "m,", len(turns), "corners")
    print(sorted((grade(c["radius"]) for c in turns)))
