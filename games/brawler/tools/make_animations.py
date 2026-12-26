"""Writes animations/ for the skeleton of make_fighters.py. usage: make_animations.py <project>

Angles are degrees around the axes of the mesh, which faces -Z: X bends forward (legs: positive swings the leg to the
front, spine: negative leans to the front), Y turns, and Z lifts the arms.
"""
import json
import pathlib
import sys

out = pathlib.Path(sys.argv[1]) / "animations"


def pose(**changes):
    """The fighting stance, with some bones changed."""
    bones = {"hips": {"position": [0, -0.04, 0]}, "spine": [-7, 14, 0], "chest": [0, 6, 0], "head": [4, -16, 0],
             "arm_r": [0, 42, -58], "forearm_r": [0, 112, 0], "arm_l": [0, -58, 48], "forearm_l": [0, -100, 0],
             "leg_r": [-14, 0, 0], "shin_r": [-20, 0, 0], "foot_r": [20, 0, 0],
             "leg_l": [22, 0, 0], "shin_l": [-22, 0, 0], "foot_l": [0, 0, 0]}
    bones.update(changes)
    return bones


def hips(x=0, y=0, z=0, turn=(0, 0, 0)):
    return {"position": [x, y, z], "rotation": list(turn)}


def save(name, length, poses, events=None, loop=False, smooth=True):
    value = {"length": length, "loop": loop, "poses": {str(k): v for k, v in poses.items()}}
    if not smooth:
        value["smooth"] = False
    if events:
        value["events"] = {str(k): v for k, v in events.items()}
    (out / f"{name}.animation.json").write_text(json.dumps(value, indent=1) + "\n")


save("idle", 0.8, {0: pose(), 0.4: pose(hips=hips(y=-0.065), spine=[-10, 14, 0], arm_r=[0, 40, -62], arm_l=[0, -56, 52]), 0.8: pose()}, loop=True)


def step(front, lift):
    """One moment of walking. Front: which leg is ahead, from 1 for the right to -1 for the left."""
    r, l = 30 * front, -30 * front
    return pose(hips=hips(y=-0.045 if abs(front) > 0.5 else -0.005), spine=[-8, 12 - 8 * front, 0],
                leg_r=[r, 0, 0], leg_l=[l, 0, 0],
                shin_r=[-10 if front > 0.5 else -34 if front < -0.5 else (-58 if lift == "r" else -6), 0, 0],
                shin_l=[-10 if front < -0.5 else -34 if front > 0.5 else (-58 if lift == "l" else -6), 0, 0],
                foot_r=[8 * front, 0, 0], foot_l=[-8 * front, 0, 0],
                arm_r=[0, 42 - 14 * front, -58], arm_l=[0, -58 - 14 * front, 48])


save("walk", 0.62, {0: step(1, ""), 0.155: step(0, "l"), 0.31: step(-1, ""), 0.465: step(0, "r"), 0.62: step(1, "")},
     {0: "step", 0.31: "step"}, loop=True)


def stride(front, lift):
    arms = dict(arm_r=[0, 10 - 70 * front, -66], forearm_r=[0, 80, 0], arm_l=[0, -10 - 70 * front, 66], forearm_l=[0, -80, 0])
    return pose(hips=hips(y=-0.07 if abs(front) > 0.5 else 0.01), spine=[-24, 14 * front, 0], head=[16, 0, 0],
                leg_r=[52 * front + 6, 0, 0], leg_l=[-52 * front + 6, 0, 0],
                shin_r=[-22 if front > 0.5 else -48 if front < -0.5 else (-105 if lift == "r" else -12), 0, 0],
                shin_l=[-22 if front < -0.5 else -48 if front > 0.5 else (-105 if lift == "l" else -12), 0, 0],
                foot_r=[0, 0, 0], foot_l=[0, 0, 0], **arms)


save("run", 0.44, {0: stride(1, ""), 0.11: stride(0, "l"), 0.22: stride(-1, ""), 0.33: stride(0, "r"), 0.44: stride(1, "")},
     {0: "step", 0.22: "step"}, loop=True)

# --- Attacks. The event "hit" is the moment they land. ----------------------------------------------
save("jab", 0.27, {0: pose(), 0.05: pose(spine=[-7, 24, 0]),
                   0.10: pose(arm_l=[0, -92, 3], forearm_l=[0, -3, 0], spine=[-11, -22, 0], head=[6, 14, 0], hips=hips(y=-0.05, z=-0.10), leg_l=[30, 0, 0], shin_l=[-26, 0, 0]),
                   0.15: pose(arm_l=[0, -90, 5], forearm_l=[0, -6, 0], spine=[-11, -20, 0], head=[6, 14, 0], hips=hips(y=-0.05, z=-0.10), leg_l=[30, 0, 0], shin_l=[-26, 0, 0]),
                   0.27: pose()}, {0.10: "hit"})
save("cross", 0.32, {0: pose(), 0.06: pose(spine=[-6, -22, 0], arm_r=[0, 12, -56], forearm_r=[0, 125, 0]),
                     0.13: pose(arm_r=[0, 92, -3], forearm_r=[0, 3, 0], spine=[-13, 40, 0], head=[8, -34, 0], hips=hips(y=-0.06, z=-0.14, turn=(0, 14, 0)), leg_r=[-26, 0, 0], foot_r=[34, 0, 0]),
                     0.19: pose(arm_r=[0, 90, -5], forearm_r=[0, 5, 0], spine=[-13, 38, 0], head=[8, -34, 0], hips=hips(y=-0.06, z=-0.14, turn=(0, 14, 0)), leg_r=[-26, 0, 0], foot_r=[34, 0, 0]),
                     0.32: pose()}, {0.13: "hit"})
save("upper", 0.48, {0: pose(), 0.10: pose(hips=hips(y=-0.22), spine=[-26, -26, 0], arm_r=[0, 30, -78], forearm_r=[0, 95, 0], leg_r=[8, 0, 0], shin_r=[-64, 0, 0], foot_r=[46, 0, 0], leg_l=[48, 0, 0], shin_l=[-70, 0, 0], foot_l=[20, 0, 0]),
                     0.19: pose(hips=hips(y=0.05, z=-0.10), spine=[10, 34, 0], head=[14, -26, 0], arm_r=[0, 78, 20], forearm_r=[0, 24, 74], leg_r=[-16, 0, 0], shin_r=[-8, 0, 0], leg_l=[14, 0, 0], shin_l=[-10, 0, 0]),
                     0.28: pose(hips=hips(y=0.03, z=-0.10), spine=[12, 36, 0], head=[14, -26, 0], arm_r=[0, 78, 30], forearm_r=[0, 24, 78], leg_r=[-16, 0, 0], shin_r=[-8, 0, 0], leg_l=[14, 0, 0], shin_l=[-10, 0, 0]),
                     0.48: pose()}, {0.18: "hit"})
kick_out = dict(leg_r=[98, 0, 0], shin_r=[-4, 0, 0], foot_r=[10, 0, 0], spine=[24, 10, 0], head=[-14, -12, 0], leg_l=[-4, 0, 0], shin_l=[-6, 0, 0], arm_r=[0, 10, -50], forearm_r=[0, 60, 0],
                hips=hips(y=-0.02, z=-0.06, turn=(6, 0, 0)))
save("kick", 0.46, {0: pose(), 0.09: pose(leg_r=[74, 0, 0], shin_r=[-108, 0, 0], leg_l=[2, 0, 0], shin_l=[-10, 0, 0], spine=[4, 10, 0], hips=hips(y=-0.03)),
                    0.17: pose(**kick_out), 0.25: pose(**{**kick_out, "leg_r": [94, 0, 0], "shin_r": [-10, 0, 0]}),
                    0.33: pose(leg_r=[60, 0, 0], shin_r=[-80, 0, 0], leg_l=[4, 0, 0], shin_l=[-10, 0, 0], spine=[4, 10, 0]), 0.46: pose()}, {0.17: "hit"})
air = dict(leg_r=[30, 0, 0], shin_r=[-85, 0, 0], leg_l=[58, 0, 0], shin_l=[-92, 0, 0], foot_l=[-20, 0, 0], arm_r=[0, 10, -25], arm_l=[0, -10, 25], forearm_r=[0, 70, 0], forearm_l=[0, -70, 0], spine=[-12, 0, 0])
save("jump", 0.3, {0: pose(hips=hips(y=-0.16), leg_r=[20, 0, 0], shin_r=[-60, 0, 0], leg_l=[40, 0, 0], shin_l=[-60, 0, 0]), 0.12: pose(**air), 0.3: pose(**air)})
fly = dict(leg_r=[86, 0, 0], shin_r=[-3, 0, 0], foot_r=[14, 0, 0], leg_l=[42, 0, 0], shin_l=[-118, 0, 0], spine=[20, 14, 0], head=[-12, -12, 0], arm_r=[0, -10, -40], forearm_r=[0, 40, 0],
           arm_l=[0, -60, 30], hips=hips(turn=(10, 0, 0)))
save("jumpkick", 0.3, {0: pose(**air), 0.08: pose(**fly), 0.3: pose(**fly)}, {0.08: "hit"})
spin = {}
for i in range(9):  # two turns with the leg out
    swing = 1 if 1 <= i <= 7 else 0
    spin[round(0.07 * i, 2)] = pose(hips=hips(y=0.10 * swing, turn=(0, -90 * i, 0)), leg_r=[20 * swing - 10, 0, 74 * swing], shin_r=[-6, 0, 0], leg_l=[10, 0, 0], shin_l=[-30 * swing - 10, 0, 0],
                                    arm_r=[0, 10, 10 * swing - 50 * (1 - swing)], arm_l=[0, -10, -10 * swing + 50 * (1 - swing)], forearm_r=[0, 20, 0], forearm_l=[0, -20, 0], spine=[-4, 0, 0])
save("spin", 0.62, {**spin, 0.62: pose()}, {0.10: "hit", 0.38: "hit"}, smooth=False)
save("swing", 0.44, {0: pose(), 0.12: pose(arm_r=[0, -28, 38], forearm_r=[0, 78, 0], spine=[4, -38, 0], head=[4, 26, 0]),
                     0.21: pose(arm_r=[0, 86, -18], forearm_r=[0, 12, 0], spine=[-18, 36, 0], head=[10, -26, 0], hips=hips(y=-0.07, z=-0.12), leg_l=[34, 0, 0], shin_l=[-32, 0, 0]),
                     0.30: pose(arm_r=[0, 118, -34], forearm_r=[0, 20, 0], spine=[-18, 48, 0], head=[10, -34, 0], hips=hips(y=-0.07, z=-0.12), leg_l=[34, 0, 0], shin_l=[-32, 0, 0]),
                     0.44: pose()}, {0.20: "hit"})
save("slam", 0.95, {0: pose(), 0.38: pose(arm_r=[0, 52, 62], forearm_r=[0, 50, 0], arm_l=[0, -52, -62], forearm_l=[0, -50, 0], spine=[20, 0, 0], head=[-6, 0, 0], hips=hips(y=0.02)),
                    0.50: pose(arm_r=[0, 60, 64], forearm_r=[0, 50, 0], arm_l=[0, -60, -64], forearm_l=[0, -50, 0], spine=[24, 0, 0], head=[-8, 0, 0], hips=hips(y=0.03)),
                    0.60: pose(arm_r=[0, 82, -30], forearm_r=[0, 20, 0], arm_l=[0, -82, 30], forearm_l=[0, -20, 0], spine=[-46, 0, 0], head=[26, 0, 0], hips=hips(y=-0.22, z=-0.1), leg_l=[52, 0, 0], shin_l=[-66, 0, 0], leg_r=[8, 0, 0], shin_r=[-60, 0, 0], foot_r=[40, 0, 0]),
                    0.75: pose(arm_r=[0, 82, -30], forearm_r=[0, 20, 0], arm_l=[0, -82, 30], forearm_l=[0, -20, 0], spine=[-44, 0, 0], head=[26, 0, 0], hips=hips(y=-0.22, z=-0.1), leg_l=[52, 0, 0], shin_l=[-66, 0, 0], leg_r=[8, 0, 0], shin_r=[-60, 0, 0], foot_r=[40, 0, 0]),
                    0.95: pose()}, {0.60: "hit"})

# --- Being hit, falling, and getting up -------------------------------------------------------------
reel = dict(spine=[22, -14, 0], head=[24, 14, 0], arm_r=[0, 24, -52], forearm_r=[0, 54, 0], arm_l=[0, -24, 48], forearm_l=[0, -54, 0], hips=hips(y=-0.05, z=0.10), leg_r=[-24, 0, 0], shin_r=[-22, 0, 0])
save("hurt", 0.36, {0: pose(), 0.05: pose(**reel), 0.16: pose(**reel), 0.36: pose()})
bent = dict(spine=[-46, 0, 0], head=[-10, 0, 0], arm_r=[0, 58, -78], forearm_r=[0, 100, 0], arm_l=[0, -58, 78], forearm_l=[0, -100, 0], hips=hips(y=-0.10, z=0.14), leg_r=[10, 0, 0], shin_r=[-40, 0, 0], leg_l=[34, 0, 0], shin_l=[-40, 0, 0])
save("hurt_low", 0.40, {0: pose(), 0.06: pose(**bent), 0.20: pose(**bent), 0.40: pose()})
stars = dict(spine=[-22, 0, 0], head=[-22, 0, 0], arm_r=[0, 10, -78], forearm_r=[0, 20, 0], arm_l=[0, -10, 78], forearm_l=[0, -20, 0], hips=hips(y=-0.09), leg_r=[2, 0, 0], shin_r=[-28, 0, 0], leg_l=[18, 0, 0], shin_l=[-30, 0, 0])
save("dizzy", 0.9, {0: pose(**stars), 0.225: pose(**{**stars, "spine": [-18, 0, 9], "head": [-14, 0, 12]}), 0.45: pose(**{**stars, "spine": [-26, 0, 0], "head": [-26, 0, 0]}),
                    0.675: pose(**{**stars, "spine": [-18, 0, -9], "head": [-14, 0, -12]}), 0.9: pose(**stars)}, loop=True)
flat = dict(hips=hips(y=-0.80, z=0.2, turn=(88, 0, 0)), spine=[0, 0, 0], chest=[0, 0, 0], head=[4, 10, 0], arm_r=[0, -4, 20], forearm_r=[0, 16, 0], arm_l=[0, 4, -34], forearm_l=[0, -30, 0],
            leg_r=[4, 0, 4], shin_r=[-6, 0, 0], leg_l=[26, 0, -4], shin_l=[-46, 0, 0], foot_r=[-10, 0, 0], foot_l=[-10, 0, 0])
save("fall", 0.62, {0: pose(**reel), 0.16: pose(hips=hips(y=0.05, z=0.10, turn=(48, 0, 0)), spine=[14, 0, 0], head=[-16, 0, 0], arm_r=[0, 60, -10], arm_l=[0, -60, 10], forearm_r=[0, 20, 0], forearm_l=[0, -20, 0], leg_r=[34, 0, 0], shin_r=[-20, 0, 0], leg_l=[50, 0, 0], shin_l=[-30, 0, 0]),
                    0.36: pose(**{**flat, "leg_r": [40, 0, 0], "leg_l": [56, 0, 0]}), 0.46: pose(**{**flat, "hips": hips(y=-0.74, z=0.2, turn=(84, 0, 0))}), 0.62: pose(**flat)}, {0.36: "land"})
save("lie", 1, {0: pose(**flat), 1: pose(**flat)}, loop=True)
save("getup", 0.72, {0: pose(**flat),
                     0.26: pose(hips=hips(y=-0.74, z=0.1, turn=(24, 0, 0)), spine=[-26, 0, 0], head=[-8, 0, 0], arm_r=[0, -30, -62], forearm_r=[0, 0, 0], arm_l=[0, -60, 60], leg_r=[104, 0, 0], shin_r=[-112, 0, 0], foot_r=[10, 0, 0], leg_l=[84, 0, 0], shin_l=[-64, 0, 0], foot_l=[-10, 0, 0]),
                     0.48: pose(hips=hips(y=-0.42, turn=(-14, 0, 0)), spine=[-24, 0, 0], head=[10, 0, 0], arm_r=[0, 50, -70], arm_l=[0, -50, 70], leg_r=[40, 0, 0], shin_r=[-120, 0, 0], foot_r=[50, 0, 0], leg_l=[100, 0, 0], shin_l=[-98, 0, 0]),
                     0.72: pose()})

# --- Holding and throwing -----------------------------------------------------------------------------
hold = dict(arm_r=[0, 84, -12], forearm_r=[0, 22, 0], arm_l=[0, -84, 12], forearm_l=[0, -22, 0], spine=[-10, 0, 0], head=[4, 0, 0])
save("hold", 0.6, {0: pose(**hold), 0.3: pose(**{**hold, "hips": hips(y=-0.06)}), 0.6: pose(**hold)}, loop=True)
save("held", 0.6, {0: pose(**{**stars, "spine": [-34, 0, 0]}), 0.3: pose(**{**stars, "spine": [-30, 0, 4]}), 0.6: pose(**{**stars, "spine": [-34, 0, 0]})}, loop=True)
save("knee", 0.36, {0: pose(**hold), 0.14: pose(arm_r=[0, 70, -46], forearm_r=[0, 60, 0], arm_l=[0, -70, 46], forearm_l=[0, -60, 0], spine=[-4, 0, 0], leg_r=[104, 0, 0], shin_r=[-122, 0, 0], leg_l=[-4, 0, 0], shin_l=[-4, 0, 0], hips=hips(y=0.03, z=-0.10)),
                    0.20: pose(arm_r=[0, 70, -46], forearm_r=[0, 60, 0], arm_l=[0, -70, 46], forearm_l=[0, -60, 0], spine=[-4, 0, 0], leg_r=[104, 0, 0], shin_r=[-122, 0, 0], leg_l=[-4, 0, 0], shin_l=[-4, 0, 0], hips=hips(y=0.03, z=-0.10)),
                    0.36: pose(**hold)}, {0.14: "hit"})
save("throw", 0.55, {0: pose(**hold), 0.14: pose(**{**hold, "hips": hips(y=-0.20, turn=(0, 40, 0)), "spine": [-30, 20, 0], "leg_l": [46, 0, 0], "shin_l": [-60, 0, 0], "leg_r": [10, 0, 0], "shin_r": [-56, 0, 0]}),
                     0.28: pose(**{**hold, "hips": hips(y=0.0, turn=(0, 130, 0)), "arm_r": [0, 70, 50], "arm_l": [0, -70, -50], "spine": [6, 30, 0]}),
                     0.38: pose(**{**hold, "hips": hips(y=-0.08, turn=(0, 180, 0)), "spine": [-40, 0, 0]}), 0.55: pose(**{**hold, "hips": hips(y=-0.04, turn=(0, 180, 0))})}, {0.26: "throw"})
save("pickup", 0.32, {0: pose(), 0.14: pose(hips=hips(y=-0.42), spine=[-52, 0, 0], arm_r=[0, 70, -60], forearm_r=[0, 20, 0], leg_r=[40, 0, 0], shin_r=[-110, 0, 0], foot_r=[60, 0, 0], leg_l=[84, 0, 0], shin_l=[-94, 0, 0]), 0.32: pose()}, {0.14: "take"})

# --- Showing off -------------------------------------------------------------------------------------
win = dict(arm_r=[0, 10, 72], forearm_r=[0, 10, 0], arm_l=[0, -14, 52], forearm_l=[0, -96, 0], spine=[6, 0, 0], head=[10, 0, 0], leg_r=[-2, 0, 0], shin_r=[-4, 0, 0], foot_r=[6, 0, 0], leg_l=[6, 0, 0], shin_l=[-6, 0, 0], hips=hips())
save("win", 0.9, {0: pose(**win), 0.45: pose(**{**win, "arm_r": [0, 20, 48], "forearm_r": [0, 50, 0], "hips": hips(y=-0.05)}), 0.9: pose(**win)}, loop=True)
save("taunt", 1.0, {0: pose(), 0.2: pose(arm_r=[0, 84, -14], forearm_r=[0, 10, 0], spine=[4, 10, 0], head=[8, -10, 0]), 0.4: pose(arm_r=[0, 84, -14], forearm_r=[0, 70, 0], spine=[4, 10, 0], head=[12, -10, 0]),
                    0.6: pose(arm_r=[0, 84, -14], forearm_r=[0, 10, 0], spine=[4, 10, 0], head=[8, -10, 0]), 0.8: pose(arm_r=[0, 84, -14], forearm_r=[0, 70, 0], spine=[4, 10, 0], head=[12, -10, 0]), 1.0: pose()})
