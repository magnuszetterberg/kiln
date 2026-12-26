# Part of make_scene.py: fighters, effects, sounds, the display, and the menu.

BANGERS, PIXEL = "fonts/Bangers-Regular.ttf", "fonts/PressStart2P-Regular.ttf"

for kind in ("rico", "maya", "spike", "vex", "rocko", "crusher", "baron"):
    parts = {"body": {"mesh": {"source": f"meshes/{kind}.glb", "rig": "fighter.rig.json"},
                      "animator": {"animation": "animations/idle.animation.json"}},
             "hand": {"parent": "body", "bone_attachment": {"bone": "hand_r"}}}
    for weapon in ("bat", "pipe", "knife"):
        parts[weapon] = {"parent": "hand", "transform": {"position": [0.07, 0, 0], "rotation": [-20, 0, 0]},
                         "mesh": {"source": f"meshes/{weapon}.glb", "visible": False}}
    write(f"prefabs/{kind}.prefab.json", {"entities": parts})

entities["ground"] = {"transform": {"position": [40, -0.5, 0], "scale": [150, 1, 30]}, "collider": {}}
entities["spark"] = {"transform": {"position": [0, -5, 0]},
                     "particles": {"look": "spark", "emitting": False, "life": 0.28, "speed": 6.5, "spread": 180, "gravity": 0.8, "drag": 3,
                                   "size": 0.045, "end_size": 0.01, "stretch": 0.028, "color": [1, 0.75, 0.3], "end_color": [1, 0.25, 0.05], "glow": 26, "opacity": 1}}
entities["dust"] = {"transform": {"position": [0, -5, 0], "rotation": [90, 0, 0]},
                    "particles": {"emitting": False, "life": 0.7, "speed": 1.6, "spread": 85, "radius": 0.3, "drag": 3, "gravity": -0.02, "size": 0.25,
                                  "end_size": 1.0, "opacity": 0.22, "color": [0.6, 0.58, 0.6], "end_color": [0.6, 0.58, 0.6]}}
entities["flash"] = {"transform": {"position": [0, -5, 0]}, "light": {"type": "point", "color": [1, 0.7, 0.35], "intensity": 0, "range": 5, "shadows": False}}
for i in range(1, 6):
    entities[f"word_{i}"] = {"transform": {"position": [0, -5, 0]}}
    entities[f"word_{i}_text"] = {"parent": f"word_{i}", "ui": {"follow": True, "anchor": "bottom", "visible": False},
                                  "text": {"value": "", "size": 40, "font": BANGERS, "shadow": 1, "align": "center"}}
for name in ("menu", "street", "boss"):
    entities[f"music_{name}"] = {"audio_source": {"clip": f"sounds/music_{name}.ogg", "loop": True, "play_on_start": False, "group": "music"}}
entities["rain_sound"] = {"audio_source": {"clip": "sounds/rain.wav", "loop": True, "volume": 0.22, "group": "effects"}}
for name in ("moves", "fight", "items", "effects", "players", "enemies", "game"):
    entities[name] = {"script": {"source": f"scripts/{name}.lua"}}

# --- The display -------------------------------------------------------------------------------------------


def words(value, size, tint=(1, 1, 1), font=PIXEL, align="left", shadow=1.0):
    return {"value": value, "size": size, "color": list(tint), "font": font, "align": align, "shadow": shadow}


def ui(name, parent, x=0, y=0, anchor="top_left", **more):
    entities[name] = {"parent": parent, "ui": {"anchor": anchor, "x": x, "y": y}}
    for key in ("width", "height", "color", "opacity", "corner_radius", "visible", "stack", "gap", "padding", "fill_x", "fill_y"):
        if key in more:
            entities[name]["ui"][key] = more.pop(key)
    entities[name].update(more)


def health_bar(name, parent, width, x, y, image="health", height=16):
    ui(f"{name}_frame", parent, x, y, width=width + 6, height=height + 6, color=[0.01, 0.01, 0.02], opacity=0.9, corner_radius=3)
    if name.startswith("p"):
        ui(f"{name[:2]}_lost", f"{name}_frame", 3, 3, width=width, height=height, color=[0.9, 0.85, 0.75], opacity=0.9)
    ui(name, f"{name}_frame", 3, 3, width=width, height=height, image={"source": f"images/{image}.png"})


def face(name, parent, x, y, size, tint):
    ui(f"{name}_card", parent, x, y, width=size + 6, height=size + 6, color=list(tint), opacity=1, corner_radius=5)
    ui(name, f"{name}_card", 3, 3, width=size, height=size, image={"source": "images/face_rico.png"})


entities["hud"] = {"ui": {"fill_x": True, "fill_y": True, "visible": False}, "script": {"source": "scripts/hud.lua"}}
ui("top", "hud", height=190, fill_x=True, image={"source": "images/top.png"})
for name, anchor, tint in (("p1", "top_left", (0.10, 0.35, 1)), ("p2", "top_right", (1, 0.15, 0.10))):
    ui(name, "hud", -28 if name == "p2" else 28, 22, anchor=anchor, width=400, height=130)
    face(f"{name}_face", name, 0, 0, 72, tint)
    ui(f"{name}_name", name, 90, 0, text=words("RICO", 26, font=BANGERS))
    ui(f"{name}_score", name, 240, 8, text=words("000000", 14, (1, 0.9, 0.5)))
    health_bar(f"{name}_health", name, 300, 88, 34)
    ui(f"{name}_lives", name, 90, 64, text=words("x3", 13))
    ui(f"{name}_combo", name, 0, 92, visible=False, text=words("", 38, (1, 0.72, 0.1), BANGERS))
ui("join", "hud", -28, 30, anchor="top_right", text=words("PLAYER 2: PRESS START OR F2", 12, (0.7, 0.85, 1)))
ui("enemy", "hud", 24, 152, width=290, height=58, padding=4, color=[0.01, 0.01, 0.02], opacity=0.65, corner_radius=6, visible=False)
face("enemy_face", "enemy", 0, 0, 44, (0.5, 0.02, 0.05))
ui("enemy_name", "enemy", 60, 0, text=words("", 20, font=BANGERS))
health_bar("enemy_health", "enemy", 200, 58, 26, height=10)
ui("boss", "hud", 0, -26, anchor="bottom", width=566, height=56, visible=False)
ui("boss_name", "boss", 0, 0, anchor="top", text=words("", 28, (1, 0.35, 0.6), BANGERS, "center"))
health_bar("boss_health", "boss", 560, 0, 34, "boss")
ui("go", "hud", -50, -40, anchor="right", width=150, height=150, visible=False, image={"source": "images/go.png"})
ui("go_text", "go", 0, 118, anchor="top", text=words("GO!", 44, (1, 0.88, 0.25), BANGERS, "center"))
ui("banner", "hud", 0, -110, anchor="center", stack="column", gap=10, visible=False)
ui("banner_title", "banner", text=words("", 72, (1, 0.25, 0.6), BANGERS, "center"), fill_x=True)
ui("banner_subtitle", "banner", text=words("", 18, (1, 1, 1), align="center"), fill_x=True)
ui("continue", "hud", 0, -30, anchor="center", stack="column", gap=14, visible=False)
ui("continue_title", "continue", text=words("CONTINUE?", 64, (1, 0.25, 0.6), BANGERS, "center"), fill_x=True)
ui("continue_count", "continue", text=words("9", 96, (1, 0.85, 0.2), BANGERS, "center"), fill_x=True)
ui("continue_help", "continue", text=words("PUNCH TO GO ON", 16, align="center"), fill_x=True)

entities["menu_shade"] = {"ui": {"fill_x": True, "fill_y": True}, "image": {"source": "images/shade.png"}}
entities["menu"] = {"ui": {"fill_x": True, "fill_y": True}, "script": {"source": "scripts/menu.lua"}}
ui("title_glow", "menu", 64, 44, text=words("", 128, (0.1, 0.75, 1), BANGERS))
ui("title", "menu", 60, 40, text=words("NEON FISTS", 128, (1, 0.05, 0.32), BANGERS))
ui("tagline", "menu", 70, 178, text=words("A STREET FIGHT FOR ONE OR TWO", 15, (0.55, 0.85, 1)))
ui("buttons", "menu", 64, 236, stack="column", gap=9)
for name, selected in (("one", True), ("two", False), ("hero", False), ("difficulty", False), ("quit", False)):
    ui("button_" + name, "buttons", width=350, padding=11, color=[0.02, 0.01, 0.05], opacity=0.82, corner_radius=6,
       text=words("", 27, font=BANGERS), button={"hover_color": [0.75, 0.03, 0.28], "pressed_color": [0.3, 0.01, 0.1], "selected": selected})
ui("best", "menu", -40, 60, anchor="top_right", text=words("", 16, (1, 0.85, 0.3)))
ui("help_card", "menu", 0, -20, anchor="bottom", padding=14, color=[0.01, 0.005, 0.03], opacity=0.75, corner_radius=8)
ui("help_all", "help_card", stack="column", gap=9)
ui("help_table", "help_all", stack="row", gap=34)
for column in (("", "PLAYER 1", "PLAYER 2", "GAMEPAD"), ("MOVE", "W A S D", "ARROWS", "STICK"), ("PUNCH", "F", "J  or  numpad 1", "X"),
               ("KICK", "G", "K  or  numpad 2", "Y"), ("JUMP", "H", "L  or  numpad 3", "A"), ("SPIN", "R", "I  or  numpad 5", "B"),
               ("PAUSE", "ESC", "ESC", "START")):
    name = "help_" + (column[0].lower() or "who")
    ui(name, "help_table", text=words("\n".join(column), 15, (0.85, 0.88, 1), font="", shadow=0))
ui("help", "help_all", text=words("", 15, (1, 0.75, 0.35), font="", shadow=0))

write("materials/plank.material.json", {"base_color": [0.38, 0.23, 0.11], "roughness": 0.85})
write("materials/drum.material.json", {"base_color": [0.42, 0.10, 0.02], "roughness": 0.5, "metallic": 0.3})

actions = {"pause": ["escape", "pad1_start"], "mute": ["m"], "join": ["f2", "pad2_start", "pad2_a"],
           "k1_x": ["d", "-a"], "k1_y": ["w", "-s"], "k1_punch": ["f"], "k1_kick": ["g"], "k1_jump": ["h", "space"], "k1_special": ["r", "t"],
           "k2_x": ["right", "-left"], "k2_y": ["up", "-down"], "k2_punch": ["j", "numpad_1"], "k2_kick": ["k", "numpad_2"],
           "k2_jump": ["l", "numpad_3", "numpad_0"], "k2_special": ["i", "numpad_5"]}
for i in (1, 2):
    actions |= {f"g{i}_x": [f"pad{i}_left_x", f"pad{i}_right", f"-pad{i}_left"], f"g{i}_y": [f"pad{i}_left_y", f"pad{i}_up", f"-pad{i}_down"],
                f"g{i}_punch": [f"pad{i}_x"], f"g{i}_kick": [f"pad{i}_y"], f"g{i}_jump": [f"pad{i}_a"], f"g{i}_special": [f"pad{i}_b"]}
write("project.json", {"name": "Neon Fists", "main_scene": "scenes/main.scene.json", "width": 1280, "height": 720,
                       "audio_groups": {"music": 0.5, "effects": 0.9, "voice": 1.0}, "actions": actions})
