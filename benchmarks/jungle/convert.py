"""Takes the plants, stones, and ground out of the Blender file. make.py starts this inside Blender.

    blender -b file.blend --python convert.py -- layout <folder>
    blender -b --factory-startup --python convert.py -- meshes <folder> <file.blend> <part>

Every mesh keeps all of its triangles. The materials are programs that only Blender can run, so their
color is measured at each vertex. Each material gets an image with the line through its colors, and
the U of a vertex says where on that line it is.
"""

import collections
import json
import re
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

WHAT, OUT = sys.argv[sys.argv.index("--") + 1], Path(sys.argv[sys.argv.index("--") + 2])
RAMP = 256


def triangles(mesh):
    return len(mesh.loops) - 2 * len(mesh.polygons)


def natural(name):
    return [int(part) if part.isdigit() else part for part in re.split(r"(\d+)", name.casefold())]


def meshes_in(collection, matrix):
    """The collections with meshes that this one shows, and where. Some only point to another one."""
    offset = matrix @ Matrix.Translation(-collection.instance_offset)
    if any(thing.type == "MESH" for thing in collection.all_objects):
        yield collection.name, offset
    for thing in collection.all_objects:
        if thing.instance_type == "COLLECTION" and thing.instance_collection:
            yield from meshes_in(thing.instance_collection, offset @ thing.matrix_basis)


def scattered(thing):
    """What a point cloud with a "strewn" modifier shows: a turn, a size, and one of a few kinds."""
    group = thing.modifiers[0].node_group
    kinds = next(node for node in group.nodes if node.bl_idname == "GeometryNodeCollectionInfo").inputs["Collection"].default_value
    children = sorted([*kinds.children, *kinds.objects], key=lambda child: natural(child.name))
    count = len(thing.data.vertices)
    places = np.empty(count * 3, np.float32)
    thing.data.vertices.foreach_get("co", places)
    values = {}
    for name, kind in (("turn", np.float32), ("size", np.float32), ("pick", np.int32)):
        values[name] = np.empty(count, kind)
        thing.data.attributes[name].data.foreach_get("value", values[name])
    for place, turn, size, pick in zip(places.reshape(-1, 3), *values.values()):
        matrix = Matrix.Translation(Vector(place.tolist())) @ Matrix.Rotation(float(turn), 4, "Z") @ Matrix.Scale(float(size), 4)
        child = children[int(pick) % len(children)]
        if isinstance(child, bpy.types.Collection):
            yield from meshes_in(child, matrix)
        elif child.type == "MESH":
            yield "object:" + child.name, matrix
        else:
            yield from meshes_in(child.instance_collection, matrix @ child.matrix_basis)


def layout():
    # Only the square. The file also has a bay with hills and forest around it, below "Vista".
    placed = collections.defaultdict(list)
    for name in ("Plants", "Rocks"):
        for thing in bpy.data.collections[name].all_objects:
            if thing.instance_type == "COLLECTION":
                found = meshes_in(thing.instance_collection, thing.matrix_basis)
            else:
                found = scattered(thing)
            for mesh, matrix in found:
                placed[mesh].append([round(v, 5) for row in matrix.row[:3] for v in row])
    things = {name: [bpy.data.objects[name[7:]]] if name.startswith("object:") else
              [thing for thing in bpy.data.collections[name].all_objects if thing.type == "MESH"] for name in placed}
    for name in ("Ground", "Ground sides"):
        placed["object:" + name] = [[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0]]
        things["object:" + name] = [bpy.data.objects[name]]
    ground = np.empty(len(bpy.data.objects["Ground"].data.vertices) * 3, np.float32)
    bpy.data.objects["Ground"].data.vertices.foreach_get("co", ground)
    np.save(OUT / "ground.npy", ground.reshape(-1, 3))
    cameras = {thing.name: {"place": list(thing.matrix_world.translation), "ahead": list(thing.matrix_world.to_quaternion() @ Vector((0, 0, -1))),
                            "lens": thing.data.lens} for thing in bpy.data.objects if thing.type == "CAMERA"}
    sky = next(node for node in bpy.context.scene.world.node_tree.nodes if node.bl_idname == "ShaderNodeTexSky")
    water = max(corner[2] for corner in bpy.data.objects["Water"].bound_box)
    names = sorted(placed, key=lambda name: (-len(placed[name]), name))
    (OUT / "layout.json").write_text(json.dumps({
        "meshes": [{"name": name, "triangles": sum(triangles(thing.data) for thing in things[name]), "places": placed[name]} for name in names],
        "cameras": cameras, "water": water, "sun": [sky.sun_elevation, sky.sun_rotation]}))


def measured(thing, kind):
    """What Blender's materials show at each vertex, as (vertices, 3)."""
    colors = thing.data.color_attributes.new("measured", "FLOAT_COLOR", "POINT")
    thing.data.color_attributes.active_color = colors
    if kind == "DIFFUSE":
        bpy.ops.object.bake(type=kind, pass_filter={"COLOR"}, target="VERTEX_COLORS")
    else:
        bpy.ops.object.bake(type=kind, target="VERTEX_COLORS")
    values = np.empty(len(thing.data.vertices) * 4, np.float32)
    thing.data.color_attributes["measured"].data.foreach_get("color", values)
    thing.data.color_attributes.remove(thing.data.color_attributes["measured"])
    return values.reshape(-1, 4)[:, :3]


def to_srgb(linear):
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * np.maximum(linear, 1e-9) ** (1 / 2.4) - 0.055)


def simple_material(name, roughness, image):
    made = bpy.data.materials.new(name)
    made.use_nodes = True
    shader = made.node_tree.nodes["Principled BSDF"]
    shader.inputs["Roughness"].default_value = roughness
    picture = made.node_tree.nodes.new("ShaderNodeTexImage")
    picture.image = image
    made.node_tree.links.new(picture.outputs["Color"], shader.inputs["Base Color"])
    made.use_backface_culling = False
    return made


def color_lines(thing):
    """Gives every material an image of its colors, and every vertex its place in there."""
    mesh = thing.data
    colors, rough = measured(thing, "DIFFUSE"), measured(thing, "ROUGHNESS")[:, 0]
    corners, slots, sizes = np.empty(len(mesh.loops), np.int32), np.empty(len(mesh.polygons), np.int32), np.empty(len(mesh.polygons), np.int32)
    mesh.loops.foreach_get("vertex_index", corners)
    mesh.polygons.foreach_get("material_index", slots)
    mesh.polygons.foreach_get("loop_total", sizes)
    slots = np.repeat(slots, sizes)
    uv = np.zeros((len(corners), 2), np.float32)
    uv[:, 1] = 0.5
    for index, slot in enumerate(thing.material_slots):
        mine = slots == index
        if not mine.any():
            continue
        own = colors[corners[mine]].astype(np.float64)
        middle = own.mean(0)
        line = np.linalg.eigh(np.cov((own - middle).T) + np.eye(3) * 1e-12)[1][:, -1]
        along = (own - middle) @ line
        low, high = np.percentile(along, (0.5, 99.5))
        share = np.clip((along - low) / max(high - low, 1e-6), 0, 1)
        # Half a pixel away from the edges, so that the first color does not mix with the last one.
        uv[mine, 0] = (0.5 + share * (RAMP - 1)) / RAMP
        ramp = np.ones((4, RAMP, 4), np.float32)
        ramp[..., :3] = to_srgb(np.clip(middle + np.linspace(low, high, RAMP)[:, None] * line, 0, 1))
        image = bpy.data.images.new(slot.material.name, RAMP, 4)
        image.pixels.foreach_set(ramp.ravel())
        image.pack()
        slot.material = simple_material(slot.material.name, float(rough[corners[mine]].mean()), image)
    layer = mesh.uv_layers.new(name="colors")
    layer.data.foreach_set("uv", uv.ravel())


def color_image(thing, size):
    """For land: one image seen from above, because its colors change more often than its vertices."""
    mesh = thing.data
    corners = np.empty(len(mesh.loops), np.int32)
    mesh.loops.foreach_get("vertex_index", corners)
    places = np.empty(len(mesh.vertices) * 3, np.float32)
    mesh.vertices.foreach_get("co", places)
    places = places.reshape(-1, 3)[:, :2]
    low, high = places.min(0), places.max(0)
    layer = mesh.uv_layers.new(name="colors")
    layer.data.foreach_set("uv", ((places - low) / (high - low))[corners].ravel())
    image = bpy.data.images.new(thing.name, size, size)
    for slot in thing.material_slots:
        node = slot.material.node_tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        slot.material.node_tree.nodes.active = node
    bpy.ops.object.bake(type="DIFFUSE", pass_filter={"COLOR"}, target="IMAGE_TEXTURES", margin=4)
    image.pack()
    for slot in thing.material_slots:
        slot.material = simple_material(slot.material.name, 0.9, image)


def convert_mesh(name, file):
    scene = bpy.context.scene
    if name.startswith("object:"):
        things = [bpy.data.objects[name[7:]]]
    else:
        things = [thing for thing in bpy.data.collections[name].all_objects if thing.type == "MESH"]
    for thing in things:
        if thing.name not in scene.collection.objects:
            scene.collection.objects.link(thing)
    bpy.ops.object.select_all(action="DESELECT")
    for thing in things:
        thing.hide_render = thing.hide_viewport = False
        thing.select_set(True)
    bpy.context.view_layer.objects.active = things[0]
    bpy.ops.object.convert(target="MESH")
    if len(things) > 1:
        bpy.ops.object.join()
    thing = bpy.context.view_layer.objects.active
    count = triangles(thing.data)
    if name == "object:Ground":
        color_image(thing, 4096)
    else:
        color_lines(thing)
    bpy.ops.export_scene.gltf(filepath=str(file), use_selection=True, export_yup=True, export_animations=False, export_attributes=False,
                              export_vertex_color="NONE", export_image_format="AUTO")
    bpy.data.objects.remove(thing)
    return count


def meshes():
    source, part = sys.argv[-2], sys.argv[-1]
    work = json.loads((OUT / f"work_{part}.json").read_text())
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.engine = "CYCLES"
    bpy.context.scene.cycles.device = "CPU"
    bpy.context.scene.cycles.samples = 1
    for first in range(0, len(work), 24):
        batch = work[first:first + 24]
        with bpy.data.libraries.load(source) as (_, wanted):
            wanted.collections = [mesh["name"] for mesh in batch if not mesh["name"].startswith("object:")]
            wanted.objects = [mesh["name"][7:] for mesh in batch if mesh["name"].startswith("object:")]
        for mesh in batch:
            count = convert_mesh(mesh["name"], OUT / "meshes" / mesh["file"])
            print("MADE", mesh["file"], count, mesh["triangles"], flush=True)
        for kind in (bpy.data.collections, bpy.data.objects):
            for thing in list(kind):
                kind.remove(thing)
        bpy.ops.outliner.orphans_purge(do_recursive=True)


{"layout": layout, "meshes": meshes}[WHAT]()
