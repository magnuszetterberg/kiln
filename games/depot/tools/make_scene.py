#!/usr/bin/env python3
"""Writes the scene, the prefabs, the materials, and project.json of the depot: python3 tools/make_scene.py

The prefab of the arm is not from here: tools/models.sh makes it from the URDF description of the UR10e.
"""
import json, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
def w(path, data): open(path,"w").write(json.dumps(data, indent=1)+"\n")
def mat(name, color, rough=0.6, **more): w(f"materials/{name}.material.json", {"base_color": color, "roughness": rough, **more})
for old in os.listdir("materials"): os.remove("materials/"+old)
mat("floor",[0.40,0.41,0.42],0.7); mat("wall",[0.78,0.78,0.76],0.85); mat("steel",[0.55,0.57,0.6],0.4,metallic=1)
mat("dark",[0.05,0.05,0.055],0.55); mat("yellow",[0.92,0.7,0.08],0.5); mat("crate",[0.62,0.45,0.25],0.75)
mat("line",[0.95,0.75,0.1],0.6); mat("plastic",[0.03,0.03,0.035],0.45); mat("aluminium",[0.62,0.63,0.66],0.35,metallic=1)
mat("rack",[0.1,0.25,0.6],0.5); mat("screen",[0.1,0.6,0.9],0.3,emissive=[0.3,1.8,2.7])
M=lambda n: f"materials/{n}.material.json"
def box(pos, size, material, parent=None, collider=True, **more):
    e={"transform":{"position":pos,"scale":size},"mesh":{"source":"cube","material":M(material)}}
    if collider: e["collider"]={}
    if parent: e["parent"]=parent
    e.update(more); return e
def cyl(pos, size, material, parent=None, rotation=None, **more):
    e={"transform":{"position":pos,"scale":size},"mesh":{"source":"cylinder","material":M(material)}}
    if rotation: e["transform"]["rotation"]=rotation
    if parent: e["parent"]=parent
    e.update(more); return e
def model(file, parent=None, pos=None, material=None, **more):
    e={"mesh":{"source":f"meshes/{file}.glb"}}
    if material: e["mesh"]["material"]=M(material)
    if pos: e["transform"]={"position":pos}
    if parent: e["parent"]=parent
    e.update(more); return e
def solid(pos, size, parent=None, **collider):
    e={"transform":{"position":pos,"scale":size},"collider":collider}
    if parent: e["parent"]=parent
    return e

w("prefabs/crate.prefab.json", {"entities": {"crate": {
    "transform": {"scale": [0.3,0.3,0.3]}, "mesh": {"source":"cube","material":M("crate")},
    "collider": {"friction": 0.9}, "rigid_body": {"mass": 2, "damping": 0.3, "angular_damping": 0.6}}}})

# --- conveyor: along Z, crates move toward +Z. The origin is on the floor below its middle.
L0, L1, TOP = -5.0, -1.75, 0.7
c={"conveyor": {"transform": {}, "script": {"source": "scripts/conveyor.lua"}}}
mid=(L0+L1)/2; length=L1-L0
c["bed"]=box([0,TOP/2-0.03,mid],[0.5,TOP-0.06,length],"steel","conveyor")
c["rail_left"]=box([-0.29,TOP-0.02,mid],[0.05,0.16,length],"yellow","conveyor")
c["rail_right"]=box([0.29,TOP-0.02,mid],[0.05,0.16,length],"yellow","conveyor")
c["stop"]=box([0,TOP+0.02,L1+0.02],[0.63,0.1,0.04],"yellow","conveyor")
c["surface"]=solid([0,TOP-0.01,mid],[0.5,0.02,length],"conveyor",friction=0.3)
n=int(length/0.13)
for i in range(n):
    z=L0+0.07+i*(length-0.1)/(n-1)
    c[f"roller_{i+1}"]=cyl([0,TOP-0.035,z],[0.07,0.52,0.07],"aluminium","conveyor",rotation=[0,0,90])
    c[f"mark_{i+1}"]=box([0.2,0,0],[0.9,0.06,1.04],"dark",f"roller_{i+1}",collider=False)
c["house_top"]=box([0,TOP+0.62,-4.6],[0.9,0.06,0.8],"dark","conveyor")
c["house_left"]=box([-0.42,TOP+0.3,-4.6],[0.06,0.6,0.8],"dark","conveyor")
c["house_right"]=box([0.42,TOP+0.3,-4.6],[0.06,0.6,0.8],"dark","conveyor")
w("prefabs/conveyor.prefab.json", {"entities": c})

# --- rover: -Z is ahead, and its origin is on the floor.
r={"rover": {"transform": {}, "rigid_body": {"mass": 60, "center_of_mass":[0,0.12,0], "angular_damping": 0.5},
    "script": {"source":"scripts/rover.lua"},
    "ros_twist": {"topic":"rover/cmd_vel"},
    "ros_odometry": {"topic":"rover/odom"}, "ros_imu": {"topic":"rover/imu","reliable":True},
    "ros_joint_states": {"topic":"rover/joint_states","command_topic":"rover/joint_command"}}}
r["chassis"]=solid([0,0.19,0],[0.7,0.38,1.0],"rover",part=True,friction=0)
r["chassis_shape"]=model("rover","rover")
r["bed"]={"parent":"rover","transform":{"position":[0,0.42,0.12]},"collider":{"size":[0.62,0.04,0.66],"friction":0.9},"rigid_body":{"mass":8},
    "joint":{"type":"hinge","anchor":[0.31,-0.02,0],"axis":[0,0,1],"min":-45,"max":0,"motor":"position","strength":600,"speed":35,"name":"bed_tilt"}}
r["bed_shape"]=model("bed","bed")
for name,pos,size in (("rim_front",[0,0.055,-0.32],[0.62,0.07,0.02]),("rim_back",[0,0.055,0.32],[0.62,0.07,0.02]),("rim_left",[-0.3,0.055,0],[0.02,0.07,0.66])):
    r[name]=solid(pos,size,"bed",part=True,friction=0.9)
r["velodyne"]={"parent":"rover","transform":{"position":[0,0.94,0.47]},"mesh":{"source":"meshes/sensors/vlp16.glb"},
    "ros_lidar":{"topic":"rover/velodyne_points","samples":900,"rings":16,"rate":10,"min_elevation":-15,"max_elevation":15,"min_range":0.4,"max_range":100,"reliable":True}}
r["base_scan"]={"parent":"rover","transform":{"position":[0,0.2,-0.565]},"mesh":{"source":"meshes/sensors/lds.glb","material":M("plastic")},
    "ros_lidar":{"topic":"rover/scan","samples":270,"min_angle":-135,"max_angle":135,"rate":10,"min_range":0.16,"max_range":8,"reliable":True}}
r["head_pan"]={"parent":"rover","transform":{"position":[0,0.43,-0.42]},"collider":{"size":[0.1,0.08,0.1]},"rigid_body":{"mass":6},
    "joint":{"type":"hinge","axis":[0,1,0],"min":-150,"max":150,"motor":"position","strength":80,"speed":90,"name":"head_pan"}}
r["head_pan_shape"]=model("pan","head_pan")
r["head_tilt"]={"parent":"head_pan","transform":{"position":[0,0.08,0]},"collider":{"size":[0.124,0.029,0.026]},"rigid_body":{"mass":1.5},
    "joint":{"type":"hinge","axis":[1,0,0],"min":-45,"max":45,"motor":"position","strength":20,"speed":90,"name":"head_tilt"}}
r["head_tilt_shape"]=model("sensors/d455","head_tilt",[0,0,-0.008],"aluminium")
r["camera_link"]={"parent":"head_tilt","transform":{"position":[0.0115,0,-0.013]},"camera":{"fov":58,"near":0.05,"far":60},
    "ros_camera":{"topic":"rover/camera","width":640,"height":480,"rate":15,"depth":True,"reliable":True}}
for i,(x,z) in enumerate([(-0.39,-0.3),(0.39,-0.3),(-0.39,0.3),(0.39,0.3)]):
    r[f"wheel_{i+1}"]=model("wheel","rover",[x,0.14,z])
w("prefabs/rover.prefab.json", {"entities": r})

# --- drone
d={"drone": {"transform": {}, "collider": {"size":[0.5,0.12,0.5]}, "rigid_body": {"mass": 2, "gravity": 0, "angular_damping": 0.9, "damping": 0.5},
    "script": {"source":"scripts/drone.lua"},
    "ros_twist": {"topic":"drone/cmd_vel"}, "ros_odometry": {"topic":"drone/odom"}, "ros_imu": {"topic":"drone/imu","reliable":True}}}
d["frame"]=model("drone","drone",[0,0,0])
for i,(x,z) in enumerate([(-0.2,-0.2),(0.2,-0.2),(-0.2,0.2),(0.2,0.2)]):
    d[f"rotor_{i+1}"]=model("rotor","frame",[x,0.04,z])
d["camera_link"]={"parent":"drone","transform":{"position":[0,-0.048,-0.14],"rotation":[-55,0,0]},"camera":{"fov":70,"near":0.05,"far":60},
    "ros_camera":{"topic":"drone/camera","width":640,"height":480,"rate":15,"reliable":True}}
w("prefabs/drone.prefab.json", {"entities": d})

# --- a rack with crates, along X, for the walls
k={"rack": {"transform": {}}}
for i,x in enumerate([-1.2,0,1.2]):
    for j,z in enumerate([-0.25,0.25]):
        k[f"post_{i}_{j}"]=box([x,1.0,z],[0.06,2.0,0.06],"rack","rack")
for i,y in enumerate([0.12,0.8,1.5]):
    k[f"board_{i}"]=box([0,y,0],[2.46,0.04,0.56],"steel","rack")
spots=[(-0.85,0.14),(-0.4,0.14),(0.5,0.14),(0.9,0.14),(-0.8,0.82),(0.2,0.82),(0.75,0.82),(-0.3,1.52),(0.6,1.52)]
for i,(x,y) in enumerate(spots):
    k[f"crate_{i}"]=box([x,y+0.15,0.02*(i%3-1)],[0.3,0.3,0.3],"crate","rack")
w("prefabs/rack.prefab.json", {"entities": k})

# --- scene
s={}
s["camera"]={"transform":{"position":[1,9.5,9.6],"rotation":[-46,0,0]},"camera":{"fov":50}}
s["sky"]={"environment":{"color":[0.55,0.62,0.75],"intensity":0.7}}
s["sun"]={"transform":{"rotation":[-55,35,0]},"light":{"intensity":3,"angle":2}}
s["floor"]=box([1,-0.1,-0.5],[16.4,0.2,9.4],"floor"); s["floor"]["collider"]={"friction":0.8}
s["wall_back"]=box([1,1.5,-5.1],[16.4,3,0.2],"wall")
s["wall_west"]=box([-7.1,1.5,-0.5],[0.2,3,9.4],"wall")
s["wall_east"]=box([9.1,1.5,-0.5],[0.2,3,9.4],"wall")
s["wall_front"]=box([1,0.5,4.1],[16.4,1,0.2],"wall")
s["divider_north"]=box([3.5,1.2,-2.5],[0.15,2.4,5.0],"wall")
s["divider_south"]=box([3.5,1.2,2.8],[0.15,2.4,2.4],"wall")
s["divider_top"]=box([3.5,2.3,0.8],[0.15,0.2,1.6],"wall")
s["gate_rail"]=box([3.66,2.26,1.65],[0.06,0.08,3.5],"dark",collider=False)
s["gate"]={"transform":{"position":[3.66,1.1,0.8]},"collider":{"size":[0.08,2.2,1.7]},"rigid_body":{"mass":40},
    "joint":{"type":"slide","axis":[0,0,1],"min":0,"max":1.75,"motor":"position","strength":2000,"speed":1.2,"name":"gate_slide"},
    "script":{"source":"scripts/gate.lua"},"ros_joint_states":{"topic":"gate/joint_states","command_topic":"gate/joint_command"}}
s["gate_shape"]=model("gate","gate")
s["conveyor"]={"prefab":"prefabs/conveyor.prefab.json"}
s["cabinet"]=box([-0.9,0.8,-4.6],[0.6,1.6,0.4],"dark")
s["cabinet_screen"]=box([0,0.25,0.51],[0.6,0.2,0.02],"screen","cabinet",collider=False)
s["pedestal"]=model("pedestal",None,[0,0,-1.0])
s["pedestal_block"]=solid([0,0.3,-1.0],[0.36,0.6,0.36])
s["arm"]={"prefab":"prefabs/ur10e.prefab.json","transform":{"position":[0,0.6,-1.0],"rotation":[0,90,0]},"script":{"source":"scripts/arm.lua"},
    "ros_joint_states":{"topic":"arm/joint_states","command_topic":"arm/joint_command"}}
s["cup"]=model("cup","arm/tool0")
for i,x in enumerate([-0.85,0.85]):
    s[f"bollard_{i+1}"]=cyl([x,0.25,-0.62],[0.12,0.5,0.12],"yellow"); s[f"bollard_{i+1}"]["collider"]={"shape":"cylinder","radius":0.5,"height":1}
s["rover"]={"prefab":"prefabs/rover.prefab.json","transform":{"position":[-3.5,0,0],"rotation":[0,-90,0]}}
s["bin_floor"]=box([8.1,0.02,-2.4],[1.3,0.04,1.8],"dark")
for name,pos,size in (("bin_near",[7.47,0.15,-2.4],[0.05,0.3,1.8]),("bin_far",[8.73,0.3,-2.4],[0.05,0.6,1.8]),("bin_north",[8.1,0.3,-3.3],[1.3,0.6,0.05]),("bin_south",[8.1,0.3,-1.5],[1.3,0.6,0.05])):
    s[name]=box(pos,size,"yellow")
s["pad"]=cyl([-5.5,0.01,2.5],[1.1,0.02,1.1],"dark"); s["pad"]["collider"]={"shape":"cylinder","radius":0.5,"height":1}
s["pad_ring"]=cyl([-5.5,0.012,2.5],[0.9,0.02,0.9],"line")
s["pad_middle"]=cyl([-5.5,0.014,2.5],[0.74,0.02,0.74],"dark")
s["drone"]={"prefab":"prefabs/drone.prefab.json","transform":{"position":[-5.5,0.11,2.5]}}
s["rack_west"]={"prefab":"prefabs/rack.prefab.json","transform":{"position":[-6.6,0,-2.2],"rotation":[0,90,0]}}
s["rack_back"]={"prefab":"prefabs/rack.prefab.json","transform":{"position":[-3.6,0,-4.6]}}
s["rack_east"]={"prefab":"prefabs/rack.prefab.json","transform":{"position":[6.0,0,3.5]}}
s["rack_door"]={"prefab":"prefabs/rack.prefab.json","transform":{"position":[2.0,0,-4.6]}}
# What is painted on the floor: the lane of the rover, where it stops, and a border around the arm.
lines=[("lane_north",[-1.6,0,-0.5],[6.4,0.06]),("lane_south",[-1.6,0,0.5],[6.4,0.06]),("dock_west",[-0.6,0,0],[0.06,1.0]),("dock_east",[0.6,0,0],[0.06,1.0]),
       ("gate_line",[2.9,0,0.8],[0.08,1.6]),("bin_line_north",[7.0,0,-3.0],[0.9,0.06]),("bin_line_south",[7.0,0,-1.8],[0.9,0.06]),
       ("cell_west",[-1.1,0,-1.5],[0.08,1.7]),("cell_east",[1.1,0,-1.5],[0.08,1.7]),("cell_south",[0,0,-0.66],[2.28,0.08])]
for name,pos,size in lines:
    s[name]=box([pos[0],0.003,pos[2]],[size[0],0.006,size[1]],"line",collider=False); s[name]["mesh"]["casts_shadows"]=False
s["depot"]={"script":{"source":"scripts/depot.lua"}}
s["hud"]={"ui":{"anchor":"top_left","x":24,"y":20,"padding":14,"color":[0,0,0],"opacity":0.45},"text":{"value":"Depot","size":24,"shadow":0.6}}
w("scenes/main.scene.json", {"entities": s})
w("project.json", {"name":"Depot","main_scene":"scenes/main.scene.json","width":1280,"height":720})
