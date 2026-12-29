# usage: blender -b --factory-startup --disable-autoexec --python lighter.py -- <in.glb> <out.glb> <share of triangles to keep> [zup]
# With a fourth word, the file keeps Z up, as URDF files expect of their meshes.
import bpy, sys
source, target, keep = sys.argv[sys.argv.index("--") + 1:][:3]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=source, merge_vertices=True)
before = after = 0
for o in [o for o in bpy.data.objects if o.type == "MESH"]:
    bpy.context.view_layer.objects.active = o
    o.data.calc_loop_triangles(); before += len(o.data.loop_triangles)
    if float(keep) < 1.0:
        o.modifiers.new("less", "DECIMATE").ratio = float(keep)
        bpy.ops.object.modifier_apply(modifier="less")
    o.data.calc_loop_triangles(); after += len(o.data.loop_triangles)
names = sorted({m.name for o in bpy.data.objects if o.type == "MESH" for m in o.data.materials if m})
print("TRIANGLES", before, "->", after, "MATERIALS", names)
bpy.ops.export_scene.gltf(filepath=target, export_format="GLB", export_apply=True, export_yup=len(sys.argv[sys.argv.index("--") + 1:]) < 4)
