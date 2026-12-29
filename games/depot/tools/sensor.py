# usage: blender -b --factory-startup --disable-autoexec --python sensor.py -- <out.glb> <share of triangles to keep> <file> <scale> <x> <y> <z> <rx> <ry> <rz> [more files with their numbers]
# Places the parts of a sensor as its URDF file does (meters and radians, in the axes of ROS), and writes one
# model for Kiln: Y up, looking along -Z.
import bpy, sys, math
from mathutils import Matrix, Euler
target, keep, *rest = sys.argv[sys.argv.index("--") + 1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
for i in range(0, len(rest), 8):
    source = rest[i]
    scale, x, y, z, rx, ry, rz = map(float, rest[i + 1:i + 8])
    before = set(bpy.data.objects)
    if source.endswith(".stl"):
        bpy.ops.wm.stl_import(filepath=source, global_scale=scale)
    else:
        bpy.ops.import_scene.gltf(filepath=source, merge_vertices=True)
    place = Matrix.Translation((x, y, z)) @ Euler((rx, ry, rz), "XYZ").to_matrix().to_4x4()
    # ROS looks along +X. Blender writes its +Y as -Z of the file, which is ahead in Kiln.
    ahead = Matrix.Rotation(math.pi / 2, 4, "Z")
    for o in set(bpy.data.objects) - before:
        if o.parent is None:
            o.matrix_world = ahead @ place @ o.matrix_world
bpy.context.view_layer.update()
before = after = 0
meshes = [o for o in bpy.data.objects if o.type == "MESH"]
for o in meshes:
    bpy.context.view_layer.objects.active = o
    o.data.calc_loop_triangles(); before += len(o.data.loop_triangles)
    if float(keep) < 1.0:
        o.modifiers.new("less", "DECIMATE").ratio = float(keep)
        bpy.ops.object.modifier_apply(modifier="less")
    o.data.calc_loop_triangles(); after += len(o.data.loop_triangles)
    o.data.validate()
low = [min((o.matrix_world @ v.co)[k] for o in meshes for v in o.data.vertices) for k in range(3)]
high = [max((o.matrix_world @ v.co)[k] for o in meshes for v in o.data.vertices) for k in range(3)]
print("TRIANGLES", before, "->", after, "FROM", [round(v, 4) for v in low], "TO", [round(v, 4) for v in high])
bpy.ops.export_scene.gltf(filepath=target, export_format="GLB", export_apply=True)
