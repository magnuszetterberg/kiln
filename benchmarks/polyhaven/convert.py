"""Takes a scene of Poly Haven out of its Blender file. make.py starts this inside Blender.

    blender -b --factory-startup --disable-autoexec file.blend --python convert.py -- <folder> <settings as JSON>

Every mesh keeps all of its triangles. Materials are programs that only Blender can run, so their
results are written into images:

* Most only depend on the UV of the mesh. They are drawn once on a flat square, in the size of
  their own images, and the mesh keeps its UV.
* Others mix images by place in the world, or by colors painted on the mesh. They are drawn on the
  surface itself, which gets a new UV for that.
"""

import collections
import json
import math
import re
import sys
import time
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

OUT = Path(sys.argv[sys.argv.index("--") + 1])
SETTINGS = json.loads(sys.argv[sys.argv.index("--") + 2])
ATLAS = 4096
RANDOM = ("ShaderNodeObjectInfo", "ShaderNodeNewGeometry", "ShaderNodeHairInfo")
# What several things that become one still have to know: the place in each, and where that one is.
OWN = {("ShaderNodeTexCoord", "Object"): "own_place", ("ShaderNodeObjectInfo", "Location"): "own_location"}


def file_name(name):
    return re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_") or "unnamed"


def say(*words):
    print("MADE", *words, flush=True)


# ---------------------------------------------------------------------------------------- Meshes


class Mesh:
    """Triangles as Blender would render them, by corner."""

    def __init__(self, mesh, slots):
        mesh.calc_loop_triangles()
        corners, count = len(mesh.loops), len(mesh.loop_triangles)
        self.places = read(mesh.vertices, "co", (len(mesh.vertices), 3), np.float32)
        self.corners = read(mesh.loops, "vertex_index", corners, np.int32)
        self.normals = read(mesh.corner_normals, "vector", (corners, 3), np.float32)
        self.triangles = read(mesh.loop_triangles, "loops", (count, 3), np.int32)
        polygons = read(mesh.loop_triangles, "polygon_index", count, np.int32)
        index = mesh.attributes.get("material_index")
        slot = read(index.data, "value", len(mesh.polygons), np.int32) if index else np.zeros(len(mesh.polygons), np.int32)
        self.slot = np.clip(slot, 0, max(len(slots) - 1, 0))[polygons]
        self.slots = slots
        self.uvs = {layer.name: read(layer.uv, "vector", (corners, 2), np.float32) for layer in mesh.uv_layers}
        self.main_uv = next((layer.name for layer in mesh.uv_layers if layer.active_render), None)
        self.colors, self.vectors = {}, {}
        for layer in mesh.attributes:
            if layer.name in self.uvs or layer.domain not in ("POINT", "CORNER"):
                continue
            size = corners if layer.domain == "CORNER" else len(mesh.vertices)
            if layer.data_type in ("FLOAT_COLOR", "BYTE_COLOR"):
                values = read(layer.data, "color", (size, 4), np.float32)
                self.colors[layer.name] = values if layer.domain == "CORNER" else values[self.corners]
            elif layer.data_type == "FLOAT_VECTOR" and layer.name != "position" and layer.domain == "CORNER":
                self.vectors[layer.name] = read(layer.data, "vector", (size, 3), np.float32)
            elif layer.data_type == "FLOAT2":
                values = read(layer.data, "vector", (size, 2), np.float32)
                self.uvs[layer.name] = values if layer.domain == "CORNER" else values[self.corners]


def read(items, field, shape, kind):
    values = np.empty(shape, kind)
    items.foreach_get(field, values.ravel() if values.ndim == 1 else (flat := np.empty(values.size, kind)))
    return values if values.ndim == 1 else flat.reshape(shape)


def build(name, mesh, chosen, matrix=None, displaced=None):
    """A mesh in Blender with only these triangles. Returns it, and which corners it is made of."""
    corners = mesh.triangles[chosen].ravel()
    used, index = np.unique(mesh.corners[corners], return_inverse=True)
    places = (mesh.places if displaced is None else displaced)[used].astype(np.float64)
    normals = mesh.normals[corners].astype(np.float64)
    if matrix is not None:
        m = np.array(matrix)
        places = places @ m[:3, :3].T + m[:3, 3]
        normals = normals @ np.linalg.inv(m[:3, :3])
        if np.linalg.det(m[:3, :3]) < 0:
            flip = np.arange(len(corners)).reshape(-1, 3)[:, ::-1].ravel()
            corners, index, normals = corners[flip], index[flip], normals[flip]
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-12)
    made = bpy.data.meshes.new(name)
    count = len(corners) // 3
    made.vertices.add(len(used))
    made.vertices.foreach_set("co", places.astype(np.float32).ravel())
    made.loops.add(count * 3)
    made.loops.foreach_set("vertex_index", index.astype(np.int32))
    made.polygons.add(count)
    made.polygons.foreach_set("loop_start", np.arange(0, count * 3, 3, dtype=np.int32))
    made.update(calc_edges=True)
    made.polygons.foreach_set("use_smooth", np.ones(count, bool))
    made.normals_split_custom_set(normals.astype(np.float32))
    return made, corners


def add_uv(made, name, values):
    layer = made.uv_layers.new(name=name)
    layer.uv.foreach_set("vector", values.astype(np.float32).ravel())
    return layer


def export(made, path):
    thing = bpy.data.objects.new("export", made)
    bpy.context.scene.collection.objects.link(thing)
    bpy.ops.object.select_all(action="DESELECT")
    thing.select_set(True)
    bpy.context.view_layer.objects.active = thing
    path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(path), use_selection=True, export_yup=True, export_animations=False, export_attributes=False,
                              export_vertex_color="NONE", export_materials="NONE", export_apply=False)
    bpy.data.objects.remove(thing)
    bpy.data.meshes.remove(made)


# ------------------------------------------------------------------------------------- Materials


class Material:
    """Finds the one Principled BSDF that says how a material looks, which can be inside of groups."""

    def __init__(self, source):
        self.source = source
        self.tree = source.node_tree
        output = next((node for node in self.tree.nodes if node.bl_idname == "ShaderNodeOutputMaterial" and node.is_active_output), None)
        self.output = output.name if output else None
        self.path, self.shader, self.alpha = [], None, None
        self.volume = bool(output and output.inputs["Volume"].links)
        if output and output.inputs["Surface"].links:
            self.find(output.inputs["Surface"].links[0], [])
        self.kinds, self.sizes, self.mappings = set(), [0], set()
        if self.shader:
            tree = self.tree_at(self.tree)
            shader = tree.nodes[self.shader]
            for name in ("Base Color", "Metallic", "Roughness", "Normal", "Alpha", "Emission Color"):
                self.look(shader.inputs[name], self.path, set())
        if output:
            self.look(output.inputs["Displacement"], [], set())
        self.on_surface = bool(self.kinds & {"place", "painted", "noise"}) and not self.alpha

    def tree_at(self, tree, copy=False):
        for name in self.path:
            node = tree.nodes[name]
            if copy:
                node.node_tree = node.node_tree.copy()
            tree = node.node_tree
        return tree

    def find(self, link, path):
        node = link.from_node
        if node.bl_idname == "ShaderNodeBsdfPrincipled":
            self.path, self.shader = path, node.name
            if node.inputs["Alpha"].links or node.inputs["Alpha"].default_value < 1:
                self.alpha = self.alpha or (path, node.name, "Alpha", False)
            return True
        if node.bl_idname == "ShaderNodeGroup":
            inside = next((inner for inner in node.node_tree.nodes if inner.bl_idname == "NodeGroupOutput" and inner.is_active_output), None)
            socket = inside and next((s for s in inside.inputs if s.identifier == link.from_socket.identifier), None)
            return bool(socket and socket.links and self.find(socket.links[0], path + [node.name]))
        shaders = [socket for socket in node.inputs if socket.type == "SHADER"]
        for number, socket in enumerate(shaders):
            if socket.links and self.find(socket.links[0], path):
                clear = [other for other in shaders if other.links and other.links[0].from_node.bl_idname == "ShaderNodeBsdfTransparent"]
                factor = node.inputs[0]
                if node.bl_idname == "ShaderNodeMixShader" and clear and not self.alpha and factor.links and not is_light_path(factor):
                    self.alpha = (path, node.name, factor.name, number == 0)
                return True
        return bool(node.bl_idname == "NodeReroute" and node.inputs[0].links and self.find(node.inputs[0].links[0], path))

    def look(self, socket, path, seen):
        """Notes what the value of a socket depends on."""
        for link in socket.links:
            self.look_at(link, path, seen)

    def look_at(self, link, path, seen):
        node, kind = link.from_node, link.from_node.bl_idname
        if (tuple(path), node.name, link.from_socket.name) in seen:
            return
        seen.add((tuple(path), node.name, link.from_socket.name))
        if kind == "NodeGroupInput":
            tree = self.tree
            for name in path[:-1]:
                tree = tree.nodes[name].node_tree
            outer = next(s for s in tree.nodes[path[-1]].inputs if s.identifier == link.from_socket.identifier)
            return self.look(outer, path[:-1], seen)
        if kind == "ShaderNodeGroup":
            inside = next(inner for inner in node.node_tree.nodes if inner.bl_idname == "NodeGroupOutput" and inner.is_active_output)
            return self.look(next(s for s in inside.inputs if s.identifier == link.from_socket.identifier), path + [node.name], seen)
        if kind == "ShaderNodeTexImage" and node.image:
            self.sizes.append(max(node.image.size))
        elif kind == "ShaderNodeTexCoord" and link.from_socket.name in ("Object", "Generated", "Camera", "Window", "Reflection"):
            self.kinds.add("place")
        elif kind == "ShaderNodeNewGeometry" and link.from_socket.name in ("Position", "Normal", "True Normal"):
            self.kinds.add("place")
        elif kind == "ShaderNodeAttribute" and node.attribute_name in OWN.values():
            self.kinds.add("place")
        elif kind == "ShaderNodeVertexColor":
            self.kinds.add("painted")
        elif kind in ("ShaderNodeTexNoise", "ShaderNodeTexVoronoi", "ShaderNodeTexMusgrave"):
            self.kinds.add("noise")
        for inner in node.inputs:
            self.look(inner, path, seen)

    def uv_name(self):
        """The UV that the images use, if it is not the main one."""
        names = [getattr(node, "attribute_name", "") or getattr(node, "uv_map", "") for node in self.tree.nodes
                 if node.bl_idname in ("ShaderNodeAttribute", "ShaderNodeUVMap")]
        return next((name for name in names if name and name not in OWN.values()), None)

    # A copy of the material whose light is one of its values, or which is only the Principled BSDF.
    def only(self, name=None, path=None, node=None, displacement=False):
        made = self.source.copy()
        made.displacement_method = "BUMP"
        trees = [made.node_tree]
        for step in (self.path if path is None else path):
            group = trees[-1].nodes[step]
            group.node_tree = group.node_tree.copy()
            trees.append(group.node_tree)
        tree = trees[-1]
        output = made.node_tree.nodes[self.output]
        height = output.inputs["Displacement"].links[0].from_socket if output.inputs["Displacement"].links else None
        if displacement:
            # Moved, because light cannot be negative.
            tree = trees[0]
            add = tree.nodes.new("ShaderNodeVectorMath")
            add.inputs[1].default_value = (1, 1, 1)
            tree.links.new(height, add.inputs[0])
            result = tree.nodes.new("ShaderNodeEmission")
            tree.links.new(add.outputs[0], result.inputs["Color"])
            tree.links.new(result.outputs[0], output.inputs["Surface"])
            tree.links.remove(output.inputs["Displacement"].links[0])
            return made
        shader = tree.nodes[node or self.shader]
        if name:
            source = shader.inputs[name]
            result = tree.nodes.new("ShaderNodeEmission")
            if source.links:
                tree.links.new(source.links[0].from_socket, result.inputs["Color"])
            else:
                value = source.default_value
                result.inputs["Color"].default_value = (*value[:3], 1) if hasattr(value, "__len__") else (value, value, value, 1)
            if height:
                made.node_tree.links.remove(output.inputs["Displacement"].links[0])
        else:
            result = shader
        for level in range(len(trees) - 1, 0, -1):
            inside = next(inner for inner in trees[level].nodes if inner.bl_idname == "NodeGroupOutput" and inner.is_active_output)
            group = trees[level - 1].nodes[(self.path if path is None else path)[level - 1]]
            number = next(i for i, socket in enumerate(inside.inputs) if socket.type == "SHADER")
            trees[level].links.new(result.outputs[0], inside.inputs[number])
            result = type("Group", (), {"outputs": [group.outputs[number]]})
        made.node_tree.links.new(result.outputs[0], output.inputs["Surface"])
        return made

    def constant(self, name):
        socket = self.tree_at(self.tree).nodes[self.shader].inputs[name]
        if socket.links:
            return None
        value = socket.default_value
        return [float(v) for v in value[:3]] if hasattr(value, "__len__") else float(value)


def is_light_path(socket):
    return any(link.from_node.bl_idname == "ShaderNodeLightPath" for link in socket.links)


def settle(material):
    """Gives everything that is random for each copy its middle value, and reads places from the mesh."""
    trees, done = [material.node_tree], set()
    while trees:
        tree = trees.pop()
        if tree.name in done:
            continue
        done.add(tree.name)
        for node in list(tree.nodes):
            if node.bl_idname == "ShaderNodeGroup" and node.node_tree:
                trees.append(node.node_tree)
            for socket in node.outputs:
                own = OWN.get((node.bl_idname, socket.name))
                if own and socket.links and not getattr(node, "object", None):
                    source = tree.nodes.new("ShaderNodeAttribute")
                    source.attribute_name = own
                    for link in list(socket.links):
                        tree.links.new(source.outputs["Vector"], link.to_socket)
            for socket in node.outputs if node.bl_idname in RANDOM else ():
                if "Random" in socket.name:
                    for link in list(socket.links):
                        value = tree.nodes.new("ShaderNodeValue")
                        value.outputs[0].default_value = 0.5
                        tree.links.new(value.outputs[0], link.to_socket)


# --------------------------------------------------------------------------------------- Drawing


def use_gpu():
    preferences = bpy.context.preferences.addons["cycles"].preferences
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 1
    scene.cycles.use_denoising = False
    scene.cycles.use_adaptive_sampling = False
    scene.render.bake.use_selected_to_active = False
    for kind in ("OPTIX", "CUDA", "HIP", "ONEAPI", "METAL"):
        try:
            preferences.compute_device_type = kind
            preferences.get_devices()
        except TypeError:
            continue
        if any(device.type == kind for device in preferences.devices):
            for device in preferences.devices:
                device.use = device.type != "CPU"
            scene.cycles.device = "GPU"
            return


def bake(things, materials, size, kind="EMIT", margin=0):
    """Draws on things, each with its own material, into one image. Returns linear values."""
    image = bpy.data.images.new("bake", size, size, alpha=True, float_buffer=True, is_data=True)
    image.generated_color = (0, 0, 0, 0)
    bpy.ops.object.select_all(action="DESELECT")
    for material in set(materials):
        node = material.node_tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        material.node_tree.nodes.active = node
    for thing, material in zip(things, materials):
        thing.data.materials.clear()
        thing.data.materials.append(material)
        thing.select_set(True)
    bpy.context.view_layer.objects.active = things[0]
    bpy.ops.object.bake(type=kind, target="IMAGE_TEXTURES", margin=margin, margin_type="EXTEND", use_clear=False, normal_space="TANGENT")
    values = np.empty(size * size * 4, np.float32)
    image.pixels.foreach_get(values)
    bpy.data.images.remove(image)
    for material in set(materials):
        bpy.data.materials.remove(material)
    return values.reshape(size, size, 4)


def to_srgb(linear):
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * np.maximum(linear, 1e-9) ** (1 / 2.4) - 0.055)


def save(values, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    height, width = values.shape[:2]
    image = bpy.data.images.new("save", width, height, alpha=True)
    image.alpha_mode = "CHANNEL_PACKED"
    image.pixels.foreach_set(np.clip(values, 0, 1).astype(np.float32).ravel())
    image.filepath_raw, image.file_format = str(path), "PNG"
    image.save()
    bpy.data.images.remove(image)


def looks(material, name, draw):
    """Writes the images of a material, and returns it as Kiln has it. Draw makes one of them."""
    result = {"base_color": [1, 1, 1], "roughness": 1.0, "metallic": 1.0}
    size = None
    color = material.constant("Base Color")
    alpha = None
    if material.alpha:
        path, node, socket, inverted = material.alpha
        alpha = draw(lambda: material.only(socket, path, node))[..., 0]
        alpha = 1 - alpha if inverted else alpha
        if float(alpha.max() - alpha.min()) < 0.01:
            # The same everywhere, so this is glass, and not a leaf.
            result.update(transparency="glass", opacity=round(float(alpha.mean()), 3))
            alpha = None
        else:
            part = float(((alpha > 0.1) & (alpha < 0.9)).mean())
            result.update({"transparency": "fade"} if part > 0.25 else {"transparency": "cutout", "cutoff": 0.5}, double_sided=True)
    if color is None or alpha is not None:
        image = draw(lambda: material.only("Base Color"))
        image[..., :3] = to_srgb(np.clip(image[..., :3], 0, 1))
        image[..., 3] = 1 if alpha is None else alpha
        size = image.shape[0]
        save(image, OUT / "textures" / f"{name}_color.png")
        result["base_color_texture"] = f"textures/{name}_color.png"
    else:
        result["base_color"] = [round(min(v, 1), 4) for v in color]
    rough, metal = material.constant("Roughness"), material.constant("Metallic")
    if rough is None or metal is None:
        image = np.ones((1, 1, 4), np.float32)
        parts = [draw(lambda: material.only("Roughness"))[..., 0] if rough is None else None, draw(lambda: material.only("Metallic"))[..., 0] if metal is None else None]
        shape = next(part for part in parts if part is not None).shape
        image = np.ones((*shape, 4), np.float32)
        for channel, part, value in ((1, parts[0], rough), (2, parts[1], metal)):
            image[..., channel] = value if part is None else part
        save(image, OUT / "textures" / f"{name}_rough.png")
        result["metallic_roughness_texture"] = f"textures/{name}_rough.png"
    else:
        result.update(roughness=round(rough, 4), metallic=round(metal, 4))
    has_bumps = material.constant("Normal") is None if material.tree_at(material.tree).nodes[material.shader].inputs["Normal"].links else False
    if has_bumps or material.tree.nodes[material.output].inputs["Displacement"].links:
        image = draw(lambda: material.only(), "NORMAL")
        image[..., 3] = 1
        save(image, OUT / "textures" / f"{name}_normal.png")
        result["normal_texture"] = f"textures/{name}_normal.png"
    strength = material.constant("Emission Strength")
    glow = material.constant("Emission Color")
    if strength is None or strength > 0:
        strength = strength or 1.0
        if glow is None:
            image = draw(lambda: material.only("Emission Color"))
            image[..., :3] = to_srgb(np.clip(image[..., :3], 0, 1))
            image[..., 3] = 1
            save(image, OUT / "textures" / f"{name}_glow.png")
            result.update(emissive=[round(strength, 3)] * 3, emissive_texture=f"textures/{name}_glow.png")
        elif max(glow) > 0:
            result["emissive"] = [round(v * strength, 3) for v in glow]
    return result


def flat_square(size, uv_names):
    made = bpy.data.meshes.new("square")
    made.from_pydata([(0, 0, 0), (size, 0, 0), (size, size, 0), (0, size, 0)], [], [(0, 1, 2, 3)])
    corners = np.array([(0, 0), (1, 0), (1, 1), (0, 1)], np.float32)
    for name in uv_names:
        add_uv(made, name, corners)
    thing = bpy.data.objects.new("square", made)
    bpy.context.scene.collection.objects.link(thing)
    return thing


def write_material(name, values):
    (OUT / "materials").mkdir(parents=True, exist_ok=True)
    (OUT / "materials" / f"{name}.material.json").write_text(json.dumps(values, indent=2) + "\n")


# ------------------------------------------------------------------------------------ The scene


def as_rendered():
    """The window of Blender shows simpler shapes than its pictures."""
    for thing in bpy.data.objects:
        for modifier in thing.modifiers:
            modifier.show_viewport = modifier.show_render
            if modifier.type == "SUBSURF":
                modifier.levels = modifier.render_levels
    # Scenes with many plants only show stand-ins there.
    for tree in bpy.data.node_groups:
        for node in [node for node in tree.nodes if node.bl_idname == "GeometryNodeIsViewport"]:
            never = tree.nodes.new("FunctionNodeInputBool")
            never.boolean = False
            for link in list(node.outputs[0].links):
                tree.links.new(never.outputs[0], link.to_socket)
    bpy.context.view_layer.update()


def gather():
    """All meshes that Blender would render, and where they are."""
    meshes, places = {}, collections.defaultdict(list)
    for item in bpy.context.evaluated_depsgraph_get().object_instances:
        thing = item.object
        if thing.type not in ("MESH", "CURVE", "SURFACE", "FONT", "META") or not item.show_self or thing.original.hide_render or thing.data is None:
            continue
        if thing.type != "MESH" or not thing.data.polygons or thing.original.name in SETTINGS["skip"]:
            continue
        data = thing.data
        key = (thing.original.name, data.name, len(data.polygons), len(data.vertices))
        if key not in meshes:
            slots = [slot.material.original if slot.material else None for slot in thing.material_slots] or [material and material.original for material in data.materials]
            meshes[key] = Mesh(data, slots or [None])
        places[key].append(item.matrix_world.copy())
    return meshes, places


def axes(matrix):
    """From Z up to Y up, for something whose own axes stay the same: lights and cameras."""
    turned = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]], np.float64) @ np.array(matrix)[:3]
    return [round(float(v), 6) for v in turned.ravel()]


def lights():
    found = []
    for item in bpy.context.evaluated_depsgraph_get().object_instances:
        thing = item.object
        if thing.type != "LIGHT" or thing.original.hide_render:
            continue
        light = thing.data
        power = light.energy * 2 ** getattr(light, "exposure", 0)
        entry = {"name": file_name(thing.name), "type": light.type, "color": list(light.color), "power": power, "matrix": axes(item.matrix_world)}
        if light.type == "AREA":
            entry["size"] = [light.size, light.size_y if light.shape in ("RECTANGLE", "ELLIPSE") else light.size]
        elif light.type == "SUN":
            entry["angle"] = math.degrees(light.angle)
        else:
            entry["radius"] = light.shadow_soft_size
            if light.type == "SPOT":
                entry.update(angle=math.degrees(light.spot_size), blend=light.spot_blend)
        found.append(entry)
    return found


def main():
    began = time.monotonic()
    scene = bpy.context.scene
    for material in bpy.data.materials:
        if material.node_tree:
            settle(material)
    as_rendered()
    meshes, places = gather()
    total = sum(len(mesh.triangles) * len(places[key]) for key, mesh in meshes.items())
    say("read", len(meshes), "meshes,", sum(len(found) for found in places.values()), "places,", total, "triangles", round(time.monotonic() - began, 1), "s")
    layout = {"meshes": [], "lights": lights(), "triangles": total, "cameras": [
        {"name": thing.name, "matrix": axes(thing.matrix_world), "lens": thing.data.lens, "sensor": thing.data.sensor_width}
        for thing in bpy.data.objects if thing.type == "CAMERA"]}
    # Some images are placed by a thing that nobody sees, such as a sign on a wall.
    guides = {node.object.name for tree in [material.node_tree for material in bpy.data.materials if material.node_tree] + list(bpy.data.node_groups)
              for node in tree.nodes if node.bl_idname == "ShaderNodeTexCoord" and node.object}
    # Everything else out of the way, so that nothing is in front of what is drawn.
    materials = {material.name: Material(material) for material in bpy.data.materials if material.node_tree and material.users}
    for thing in list(bpy.data.objects):
        if thing.name in guides:
            thing.hide_render = True
        else:
            bpy.data.objects.remove(thing)
    use_gpu()

    uses = collections.defaultdict(list)
    for key, mesh in meshes.items():
        for index, slot in enumerate(mesh.slots):
            chosen = np.flatnonzero(mesh.slot == index)
            if len(chosen):
                uses[slot.name if slot else None].append((key, chosen))
    if SETTINGS["only"]:
        before = json.loads((OUT / "layout.json").read_text())["meshes"]
        uses = {name: users for name, users in uses.items() if SETTINGS["only"] in (name or "none")}
        again = tuple(file_name(name or "none") for name in uses)
        layout["meshes"] = [mesh for mesh in before if re.sub(r"_\d+$", "", mesh["material"]) not in again and mesh["material"] not in again]
    for name, users in sorted(uses.items(), key=lambda item: str(item[0])):
        material = materials.get(name) if name else None
        special = SETTINGS["materials"].get(name or "none")
        if special == "skip" or (material and material.volume):
            say("skipped", name)
            continue
        if special is None and (material is None or not material.shader):
            say("WITHOUT A PRINCIPLED BSDF", name, sum(len(chosen) for _, chosen in users))
            special = {"base_color": [0.5, 0.5, 0.5], "roughness": 0.8}
        started = time.monotonic()
        if special is None and material.on_surface:
            draw_on_surface(name, material, users, meshes, places, layout)
        else:
            draw_flat(name, material, special, users, meshes, places, layout)
        say(name, "on the surface" if special is None and material.on_surface else "flat", len(users), round(time.monotonic() - started, 1), "s")
    (OUT / "layout.json").write_text(json.dumps(layout) + "\n")
    say("all in", round(time.monotonic() - began), "s")


def draw_flat(name, material, special, users, meshes, places, layout):
    made_name = file_name(name or "none")
    if special is None:
        names = sorted({uv for key, _ in users for uv in meshes[key].uvs}) or ["UVMap"]
        # The size of the image on the mesh, which says how steep its bumps are.
        world = flat = 0.0
        for key, chosen in users[:20]:
            mesh = meshes[key]
            if not mesh.uvs:
                continue
            uv = mesh.uvs[material.uv_name() if material.uv_name() in mesh.uvs else mesh.main_uv][mesh.triangles[chosen]]
            corner = mesh.places[mesh.corners[mesh.triangles[chosen]]] @ np.array(places[key][0])[:3, :3].T
            world += np.linalg.norm(np.cross(corner[:, 1] - corner[:, 0], corner[:, 2] - corner[:, 0]), axis=1).sum()
            a, b = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
            flat += np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum()
        square = flat_square(math.sqrt(world / flat) if flat > 0 else 1.0, names)
        size = min(max(material.sizes), ATLAS) or 64
        values = looks(material, made_name, lambda make, kind="EMIT": bake([square], [make()], size, kind))
        bpy.data.objects.remove(square)
    else:
        values = dict(special)
    values.update(SETTINGS["glow"].get(name, {}))
    write_material(made_name, values)
    for number, (key, chosen) in enumerate(users):
        mesh, found = meshes[key], places[key]
        if name == SETTINGS["blockers"]:
            turn_away(mesh, chosen, np.array(found[0]))
        # One that is alone is written where it is, and so are those that are leaning or mirrored.
        together = len(found) > 1 and all(is_simple(matrix) for matrix in found)
        for copy, matrix in enumerate([None] if together else found):
            made, corners = build("mesh", mesh, chosen, matrix)
            if mesh.uvs:
                wanted = material.uv_name() if material else None
                add_uv(made, "UVMap", mesh.uvs[wanted if wanted in mesh.uvs else mesh.main_uv or next(iter(mesh.uvs))][corners])
            file = f"meshes/{made_name}/{number}{f'_{copy}' if copy else ''}.glb"
            export(made, OUT / file)
            layout["meshes"].append({"file": file, "material": made_name, "triangles": len(chosen),
                                     "places": [[round(float(v), 6) for v in np.array(m)[:3].ravel()] for m in found] if together else None})


def turn_away(mesh, chosen, m):
    """Lets triangles face away from the way of the camera. They are not seen from there, but their shadows are."""
    corner = mesh.places[mesh.corners[mesh.triangles[chosen]]] @ m[:3, :3].T + m[:3, 3]
    facing = np.cross(corner[:, 1] - corner[:, 0], corner[:, 2] - corner[:, 0]) * np.sign(np.linalg.det(m[:3, :3]))
    wrong = chosen[np.einsum("ij,ij->i", facing, corner.mean(1) - np.array(SETTINGS["middle"])) < 0]
    mesh.triangles[wrong] = mesh.triangles[wrong][:, ::-1]
    mesh.normals[mesh.triangles[wrong].ravel()] *= -1


def is_simple(matrix):
    m = np.array(matrix)[:3, :3]
    size = np.linalg.norm(m, axis=0)
    return np.linalg.det(m) > 0 and np.allclose((m / size).T @ (m / size), np.eye(3), atol=1e-3)


def draw_on_surface(name, material, users, meshes, places, layout):
    """Cuts all surfaces of a material into parts that fit into one image each."""
    pieces = []  # key, place, triangles, middles in the world, areas in pixels
    middle = np.array(SETTINGS["middle"])
    for key, chosen in users:
        mesh = meshes[key]
        for matrix in places[key]:
            m = np.array(matrix)
            corner = mesh.places[mesh.corners[mesh.triangles[chosen]]] @ m[:3, :3].T + m[:3, 3]
            area = 0.5 * np.linalg.norm(np.cross(corner[:, 1] - corner[:, 0], corner[:, 2] - corner[:, 0]), axis=1)
            # Close to the way of the camera, details matter most.
            away = np.linalg.norm((corner.mean(1) - middle) / np.array(SETTINGS["reach"]), axis=1)
            density = SETTINGS["pixels_per_meter"] / np.maximum(1.0, 2 ** np.round(np.log2(np.maximum(away, 1.0))))
            pieces.append((key, matrix, chosen, corner.mean(1), area * density**2, density))
    room = 0.6 * ATLAS**2
    order = np.concatenate([np.stack([np.full(len(p[2]), i), np.arange(len(p[2]))], 1) for i, p in enumerate(pieces)])
    along = np.concatenate([p[3][:, SETTINGS["along"]] for p in pieces])
    pixels = np.concatenate([p[4] for p in pieces])
    sort = np.argsort(along, kind="stable")
    part = np.zeros(len(order), np.int32)
    part[sort] = np.minimum(np.cumsum(pixels[sort]) / room, 1e6).astype(np.int32)
    for number in range(part.max() + 1):
        mine = order[part == number]
        if len(mine) == 0:
            continue
        made_name = f"{file_name(name)}_{number}"
        things, sizes = [], []
        # Blender needs seconds for each thing, so all that are turned the same way become one. Images
        # that are projected from the sides follow the axes of a thing, so others cannot join.
        groups = collections.defaultdict(list)
        for index in np.unique(mine[:, 0]):
            m = np.array(pieces[index][1])[:3, :3]
            turn = np.linalg.qr(m)[0] if not is_simple(m) else m / np.linalg.norm(m, axis=0)
            groups[tuple(turn.round(3).ravel() + 0.0)].append((index, turn))
        for members in groups.values():
            turn = Matrix(members[0][1].tolist()).to_4x4()
            parts = []
            for index, _ in members:
                key, matrix, chosen, _, _, density = pieces[index]
                own = mine[mine[:, 0] == index, 1]
                mesh = meshes[key]
                made, corners = build("piece", mesh, chosen[own], turn.inverted() @ matrix)
                parts.append((made, mesh, corners, mesh.places[mesh.corners[corners]], np.array(matrix)[:3, 3]))
                sizes.append(np.repeat(density[own], 3))
            thing = bpy.data.objects.new("piece", join(parts))
            thing.matrix_world = turn
            bpy.context.scene.collection.objects.link(thing)
            things.append(thing)
        bpy.context.view_layer.update()
        share = unwrap(things, sizes)
        size = ATLAS if share > 0.25 else ATLAS // 2 if share > 0.06 else ATLAS // 4
        displaced = displace(things, material)
        values = looks(material, made_name, lambda make, kind="EMIT": bake(things, [make()] * len(things), size, kind, 8))
        write_material(made_name, values)
        for i, thing in enumerate(things):
            # The bumps are measured from the surface as it was, so its normals stay.
            uv = read(thing.data.uv_layers["baked"].uv, "vector", (len(thing.data.loops), 2), np.float32)
            plain = Mesh(thing.data, [None])
            made, corners = build("mesh", plain, np.arange(len(plain.triangles)), thing.matrix_world, displaced[i])
            add_uv(made, "UVMap", uv[corners])
            file = f"meshes/{made_name}/{i}.glb"
            triangles = len(plain.triangles)
            export(made, OUT / file)
            layout["meshes"].append({"file": file, "material": made_name, "triangles": triangles, "places": None})
        for thing in things:
            data = thing.data
            bpy.data.objects.remove(thing)
            bpy.data.meshes.remove(data)
        say("  part", number, len(things), "things", size, "pixels", round(share, 2), "full")


def join(parts):
    """One mesh out of several, with the UVs and painted colors of each."""
    places, index, normals, first = [], [], [], 0
    for made, *_ in parts:
        places.append(read(made.vertices, "co", (len(made.vertices), 3), np.float32))
        index.append(read(made.loops, "vertex_index", len(made.loops), np.int32) + first)
        normals.append(read(made.corner_normals, "vector", (len(made.loops), 3), np.float32))
        first += len(made.vertices)
    index = np.concatenate(index)
    result = bpy.data.meshes.new("piece")
    result.vertices.add(first)
    result.vertices.foreach_set("co", np.concatenate(places).ravel())
    result.loops.add(len(index))
    result.loops.foreach_set("vertex_index", index)
    result.polygons.add(len(index) // 3)
    result.polygons.foreach_set("loop_start", np.arange(0, len(index), 3, dtype=np.int32))
    result.update(calc_edges=True)
    result.polygons.foreach_set("use_smooth", np.ones(len(index) // 3, bool))
    result.normals_split_custom_set(np.concatenate(normals))
    # The main UV of each has the same name here. Without one, a mesh gets zeros, as in Blender.
    names = {name for _, mesh, *_ in parts for name in mesh.uvs if name != mesh.main_uv}
    for name in ["main", *sorted(names)][:7]:
        add_uv(result, name, np.concatenate([
            mesh.uvs.get(mesh.main_uv if name == "main" else name, np.zeros((len(mesh.corners), 2), np.float32))[corners] for _, mesh, corners, *_ in parts]))
    result.uv_layers["main"].active_render = True
    for name in sorted({name for _, mesh, *_ in parts for name in mesh.colors}):
        values = [mesh.colors.get(name, np.zeros((len(mesh.corners), 4), np.float32))[corners] for _, mesh, corners, *_ in parts]
        result.color_attributes.new(name, "FLOAT_COLOR", "CORNER").data.foreach_set("color", np.concatenate(values).ravel())
    for name, values in (("own_place", [own for *_, own, _ in parts]),
                         ("own_location", [np.tile(where, (len(corners), 1)) for _, _, corners, _, where in parts])):
        result.attributes.new(name, "FLOAT_VECTOR", "CORNER").data.foreach_set("vector", np.concatenate(values).astype(np.float32).ravel())
    for made, *_ in parts:
        bpy.data.meshes.remove(made)
    return result


def unwrap(things, sizes):
    """Gives things a UV without overlaps in one image together. Returns how much of it is used."""
    joined = bpy.data.meshes.new("joined")
    places, corners, first = [], [], 0
    for thing in things:
        m = np.array(thing.matrix_world)
        own = read(thing.data.vertices, "co", (len(thing.data.vertices), 3), np.float32) @ m[:3, :3].T + m[:3, 3]
        places.append(own)
        corners.append(read(thing.data.loops, "vertex_index", len(thing.data.loops), np.int32) + first)
        first += len(own)
    corners = np.concatenate(corners)
    joined.vertices.add(first)
    joined.vertices.foreach_set("co", np.concatenate(places).astype(np.float32).ravel())
    joined.loops.add(len(corners))
    joined.loops.foreach_set("vertex_index", corners)
    joined.polygons.add(len(corners) // 3)
    joined.polygons.foreach_set("loop_start", np.arange(0, len(corners), 3, dtype=np.int32))
    joined.update(calc_edges=True)
    thing = bpy.data.objects.new("joined", joined)
    bpy.context.scene.collection.objects.link(thing)
    bpy.ops.object.select_all(action="DESELECT")
    thing.select_set(True)
    bpy.context.view_layer.objects.active = thing
    joined.uv_layers.new(name="baked")
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.0, area_weight=0.0, correct_aspect=True, scale_to_bounds=False)
    bpy.ops.uv.select_all(action="SELECT")
    bpy.ops.uv.average_islands_scale()
    bpy.ops.object.mode_set(mode="OBJECT")
    # Things farther away are smaller.
    uv = read(joined.uv_layers["baked"].uv, "vector", (len(corners), 2), np.float32)
    scale = np.concatenate(sizes)
    joined.uv_layers["baked"].uv.foreach_set("vector", (uv * (scale / scale.max())[:, None]).astype(np.float32).ravel())
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.uv.select_all(action="SELECT")
    bpy.ops.uv.pack_islands(rotate=True, rotate_method="CARDINAL", scale=True, margin_method="FRACTION", margin=4 / ATLAS, shape_method="AABB")
    bpy.ops.object.mode_set(mode="OBJECT")
    uv = read(joined.uv_layers["baked"].uv, "vector", (len(corners), 2), np.float32)
    a, b = uv[1::3] - uv[::3], uv[2::3] - uv[::3]
    share = float(0.5 * np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum())
    bpy.data.objects.remove(thing)
    bpy.data.meshes.remove(joined)
    first = 0
    for thing in things:
        count = len(thing.data.loops)
        layer = add_uv(thing.data, "baked", uv[first:first + count])
        thing.data.uv_layers.active = layer
        first += count
    return share


def displace(things, material):
    """Where the vertices are after the displacement of the material, which Blender does when it renders."""
    links = material.tree.nodes[material.output].inputs["Displacement"].links
    if not links or material.source.displacement_method == "BUMP":
        return [None] * len(things)
    bpy.ops.object.select_all(action="DESELECT")
    made = material.only(displacement=True)
    for thing in things:
        thing.data.color_attributes.active_color = thing.data.color_attributes.new("moved", "FLOAT_COLOR", "POINT")
        thing.data.materials.clear()
        thing.data.materials.append(made)
        thing.select_set(True)
    bpy.context.view_layer.objects.active = things[0]
    bpy.ops.object.bake(type="EMIT", target="VERTEX_COLORS")
    result = []
    for thing in things:
        count = len(thing.data.vertices)
        moved = read(thing.data.color_attributes["moved"].data, "color", (count, 4), np.float32)[:, :3] - 1
        inverse = np.linalg.inv(np.array(thing.matrix_world)[:3, :3])
        result.append(read(thing.data.vertices, "co", (count, 3), np.float32) + moved @ inverse.T)
        thing.data.color_attributes.remove(thing.data.color_attributes["moved"])
    bpy.data.materials.remove(made)
    return result


main()
