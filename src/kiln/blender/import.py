# Turns the open .blend file into a scene for Kiln. `kiln import` runs this inside Blender:
#   blender -b --factory-startup --disable-autoexec <file.blend> --python import.py -- \
#       <project> <name> <result.json> <largest image made of several> <detailed|quick>
#
# What makes it fast: a few Blenders share the materials, meshes go from Blender's memory to .glb files
# through NumPy, images that Kiln can read are copied, and only what is left is baked, on a square
# in an empty scene. Baking in the scene itself would load all of it for every single image.
import collections
import concurrent.futures
import copy
import hashlib
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import zlib

import bpy
import mathutils
import numpy as np

PROJECT, NAME, RESULT, LARGEST_BAKE, DETAIL = sys.argv[sys.argv.index("--") + 1:][:5]
IS_DETAILED = DETAIL == "detailed"
# Only for helpers: the file for what this one has converted.
SHARE = sys.argv[sys.argv.index("--") + 6:]
LARGEST_BAKE = int(LARGEST_BAKE)
# From Blender's axes, where Z is up, to those of Kiln, where Y is up.
AXES = mathutils.Matrix(((1, 0, 0, 0), (0, 0, 1, 0), (0, -1, 0, 0), (0, 0, 0, 1)))
READABLE = (".png", ".jpg", ".jpeg", ".tga", ".bmp")
# With fewer places than this, entities are easier to work with than a file of copies.
FEWEST_COPIES = 3
# For painted surfaces that get images of their own: how sharp they are near the camera, which holds
# up to the distance in meters. Farther away, they need fewer.
PIXELS_PER_METER = 512
SHARP_DISTANCE = 8
FEWEST_PIXELS_PER_METER = 24
# How much of an image is used after its parts are packed.
PACKED = 0.75

notes = collections.OrderedDict()
writers = concurrent.futures.ThreadPoolExecutor(min(8, os.cpu_count() or 1))
writing = []


def note(text, name):
    notes.setdefault(text, set()).add(name)


used_names = collections.defaultdict(set)


def unique_name(kind, name):
    base = re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_") or kind
    result, number = base, 2
    while result in used_names[kind]:
        result, number = f"{base}_{number}", number + 1
    used_names[kind].add(result)
    return result


names_of_things = {}


def name_things():
    """Names for all materials and images, which are the same in every helper."""
    for kind, things in (("materials", bpy.data.materials), ("images", bpy.data.images)):
        for thing in sorted(things, key=lambda thing: thing.name_full):
            name = thing.name
            if kind == "images":
                name = os.path.splitext(os.path.basename(bpy.path.abspath(thing.filepath)))[0] or name
                key = kind, os.path.normpath(bpy.path.abspath(thing.filepath))
                if thing.filepath and key in names_of_things:
                    names_of_things[kind, thing.name_full] = names_of_things[key]
                    continue
                names_of_things[key] = unique_name(kind, name)
                names_of_things[kind, thing.name_full] = names_of_things[key]
            else:
                names_of_things[kind, thing.name_full] = unique_name(kind, name)


def write_whole(path, write):
    """Two helpers can write the same image, so it appears at once."""
    unfinished = f"{path}.{os.getpid()}.{threading.get_ident()}"
    write(unfinished)
    os.replace(unfinished, path)


def project_file(folder, name):
    path = f"{folder}/{NAME}/{name}"
    os.makedirs(os.path.join(PROJECT, folder, NAME), exist_ok=True)
    return path, os.path.join(PROJECT, path)


def rounded(values, digits=5):
    return [round(float(value), digits) + 0.0 for value in values]


# Images


def write_png(path, pixels):
    """Pixels are rows from the top, with 3 or 4 bytes each. Kiln compresses images itself, so
    these only need to be quick to write."""
    height, width, channels = pixels.shape
    # Storing the difference to the row above makes them a lot smaller at no cost.
    rows = np.empty((height, 1 + width * channels), np.uint8)
    rows[:, 0] = 2
    flat = pixels.reshape(height, -1)
    rows[0, 1:] = flat[0]
    rows[1:, 1:] = flat[1:] - flat[:-1]

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", width, height, 8, 2 if channels == 3 else 6, 0, 0, 0)
    with open(path, "wb") as file:
        file.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                   chunk(b"IDAT", zlib.compress(rows, 1)) + chunk(b"IEND", b""))


def to_bytes(values, is_color):
    values = np.clip(np.nan_to_num(values), 0, 1)
    if is_color:
        values = np.where(values <= 0.0031308, values * 12.92,
                          1.055 * np.power(np.maximum(values, 1e-9), 1 / 2.4) - 0.055)
    return (values * 255 + 0.5).astype(np.uint8)


def size_in_file(path):
    """The size of an image from the start of its file, or None. Blender reads all of an image to
    tell its size."""
    with open(path, "rb") as file:
        start = file.read(1 << 16)
        if start.startswith(b"\x89PNG"):
            return struct.unpack(">II", start[16:24])
        if start.startswith(b"\x76\x2f\x31\x01"):
            place = start.find(b"dataWindow\0box2i\0")
            if place < 0:
                return None
            left, top, right, bottom = struct.unpack("<4i", start[place + 21:place + 37])
            return right - left + 1, bottom - top + 1
        if start.startswith(b"\xff\xd8"):
            place = 2
            while True:
                file.seek(place)
                head = file.read(9)
                if len(head) < 9 or head[0] != 0xFF:
                    return None
                if 0xC0 <= head[1] <= 0xCF and head[1] not in (0xC4, 0xC8, 0xCC):
                    height, width = struct.unpack(">HH", head[5:9])
                    return width, height
                place += 2 + struct.unpack(">H", head[2:4])[0]
    return None


image_sizes = {}


def image_size(image):
    """Width and height, which are 0 if the image is missing."""
    if image.name_full not in image_sizes:
        size = None
        path = bpy.path.abspath(image.filepath, library=image.library)
        if image.source == "FILE" and not image.packed_file and not image.is_dirty:
            size = size_in_file(path) if os.path.isfile(path) else (0, 0)
        image_sizes[image.name_full] = tuple(size or image.size)
    return image_sizes[image.name_full]


copied_images = {}


def copy_image(image):
    """The path in the project of an image that Kiln can read as it is, or None."""
    source = bpy.path.abspath(image.filepath, library=image.library)
    suffix = os.path.splitext(source)[1].lower()
    if suffix not in READABLE or image.source != "FILE" or image.is_dirty:
        return None
    key = os.path.normpath(source)
    if key not in copied_images:
        path, target = project_file("images", names_of_things["images", image.name_full] + suffix)
        if image.packed_file:
            with open(target, "wb") as file:
                file.write(image.packed_file.data)
        elif os.path.isfile(source):
            writing.append(writers.submit(write_whole, target,
                                          lambda path: shutil.copyfile(source, path)))
        else:
            return None
        copied_images[key] = path
    return copied_images[key]


data_images = {}


def data_of(image):
    """The numbers of an image without colors, such as a normal map, as rows from the top."""
    key = names_of_things["images", image.name_full]
    if key not in data_images:
        values = np.empty(image.size[0] * image.size[1] * image.channels, np.float32)
        image.pixels.foreach_get(values)
        values = values.reshape(image.size[1], image.size[0], image.channels)[::-1]
        data_images[key] = (np.clip(values, 0, 1) * 255 + 0.5).astype(np.uint8)
    return data_images[key]


# Materials


class Graph:
    """Follows the nodes of a material, also into groups. A place is a node with the groups that
    it is in, from the outside in."""

    def __init__(self, tree):
        self.tree = tree

    @staticmethod
    def source(socket, groups):
        """The output that feeds an input, or None if it only has a value. Returns the input that
        has the value too, which can be on a group."""
        while True:
            link = next((l for l in socket.links if not l.is_muted and l.is_valid), None)
            if link is None:
                return None, groups, socket
            output, node = link.from_socket, link.from_node
            if node.mute and node.internal_links:
                socket = next((l.from_socket for l in node.internal_links
                               if l.to_socket == output), node.internal_links[0].from_socket)
            elif node.bl_idname == "NodeReroute":
                socket = node.inputs[0]
            elif node.bl_idname == "NodeGroupInput" and groups:
                outer = groups[-1]
                socket = next(s for s in outer.inputs if s.identifier == output.identifier)
                groups = groups[:-1]
            elif node.bl_idname == "ShaderNodeGroup" and node.node_tree:
                inner = next((n for n in node.node_tree.nodes
                              if n.bl_idname == "NodeGroupOutput" and n.is_active_output), None)
                if inner is None:
                    return None, groups, socket
                socket = next(s for s in inner.inputs if s.identifier == output.identifier)
                groups = groups + (node,)
            else:
                return output, groups, socket

    @classmethod
    def before(cls, socket, groups, seen=None):
        """All nodes that an input depends on, with their groups."""
        seen = {} if seen is None else seen
        output, inside, _ = cls.source(socket, groups)
        if output is not None:
            key = (output.node.as_pointer(), tuple(g.as_pointer() for g in inside))
            if key not in seen:
                seen[key] = (output.node, inside)
                for other in output.node.inputs:
                    cls.before(other, inside, seen)
        return seen

    @staticmethod
    def outside(output, groups):
        """An output in the material itself with the value of one that is inside of groups."""
        for group in reversed(groups):
            tree = group.node_tree
            known = tree.interface.new_socket(name="kiln", in_out="OUTPUT",
                                              socket_type="NodeSocketColor")
            end = next(n for n in tree.nodes
                       if n.bl_idname == "NodeGroupOutput" and n.is_active_output)
            tree.links.new(output, next(s for s in end.inputs if s.identifier == known.identifier))
            output = next(s for s in group.outputs if s.identifier == known.identifier)
        return output


class Channel:
    """One property of a surface: a number or color, or what the nodes make of images."""

    def __init__(self, value, socket=None, groups=()):
        self.value = value
        self.output, self.groups, self.nodes = None, (), []
        if socket is None:
            return
        self.output, self.groups, constant = Graph.source(socket, groups)
        if self.output is None:
            if hasattr(constant, "default_value"):
                value = constant.default_value
                self.value = value if isinstance(value, float) else tuple(value)[:3]
        else:
            self.nodes = list(Graph.before(socket, groups).values())

    def images(self):
        return [node for node, _ in self.nodes
                if node.bl_idname == "ShaderNodeTexImage" and node.image and image_size(node.image)[0]]


def surface_of(material):
    """The channels of a material, or None if it has no surface."""
    channels = {"color": Channel((0.8, 0.8, 0.8)), "alpha": Channel(1.0), "roughness": Channel(0.5),
                "metallic": Channel(0.0), "emission": Channel((0.0, 0.0, 0.0)),
                "emission_strength": Channel(1.0), "normal": Channel(None), "mixed_normal": None,
                "any_normal": None, "casts_shadows": True,
                "normal_strength": 1.0, "transmission": Channel(0.0), "ior": 1.0, "coat": 0.0,
                "coat_roughness": 0.03, "sheen": 0.0}
    if not material.use_nodes or not material.node_tree:
        channels["color"] = Channel(tuple(material.diffuse_color)[:3])
        channels["roughness"] = Channel(material.roughness)
        channels["metallic"] = Channel(material.metallic)
        return channels
    end = material.node_tree.get_output_node("CYCLES") or material.node_tree.get_output_node("ALL")
    if end is None:
        return None

    def number(node, groups, name, default):
        socket = node.inputs.get(name)
        channel = Channel(default, socket, groups) if socket else Channel(default)
        return channel.value if isinstance(channel.value, float) else default

    def take(node, groups):
        kind = node.bl_idname

        def channel(name, socket):
            if socket in node.inputs:
                channels[name] = Channel(channels[name].value, node.inputs[socket], groups)

        channel("color", "Base Color" if "Base Color" in node.inputs else "Color")
        channel("roughness", "Roughness")
        if kind == "ShaderNodeBsdfPrincipled":
            channel("metallic", "Metallic")
            channel("alpha", "Alpha")
            channel("emission", "Emission Color")
            channel("emission_strength", "Emission Strength")
            channel("transmission", "Transmission Weight")
            channels["ior"] = number(node, groups, "IOR", 1.45)
            channels["coat"] = number(node, groups, "Coat Weight", 0.0)
            channels["coat_roughness"] = number(node, groups, "Coat Roughness", 0.03)
            channels["sheen"] = number(node, groups, "Sheen Weight", 0.0)
        elif kind in ("ShaderNodeBsdfGlass", "ShaderNodeBsdfRefraction"):
            channels["transmission"] = Channel(1.0)
            channels["ior"] = number(node, groups, "IOR", 1.45)
        elif kind in ("ShaderNodeBsdfGlossy", "ShaderNodeBsdfAnisotropic", "ShaderNodeBsdfMetallic"):
            channels["metallic"] = Channel(1.0)
        elif kind == "ShaderNodeEmission":
            channels["emission"], channels["color"] = channels["color"], Channel((0.0, 0.0, 0.0))
            channel("emission_strength", "Strength")
        if "Normal" in node.inputs:
            output, inside, _ = Graph.source(node.inputs["Normal"], groups)
            if output is not None:
                channels["any_normal"] = Channel(None, node.inputs["Normal"], groups)
            if output is not None and output.node.bl_idname == "ShaderNodeNormalMap":
                normal = output.node
                channels["normal"] = Channel(None, normal.inputs["Color"], inside)
                channels["normal_strength"] = number(normal, inside, "Strength", 1.0)
            elif output is not None:
                channels["mixed_normal"] = channels["any_normal"]

    def walk(socket, groups):
        """Takes the most important shader. Returns whether there is one that can be seen."""
        output, inside, _ = Graph.source(socket, groups)
        if output is None:
            return False
        node = output.node
        if node.bl_idname == "ShaderNodeMixShader":
            factor, first, second = node.inputs[0], node.inputs[1], node.inputs[2]
            driver, _, _ = Graph.source(factor, inside)
            if driver is not None and any(n.bl_idname == "ShaderNodeLightPath"
                                          for n, _ in Graph.before(factor, inside).values()):
                # A trick for faster or nicer light. Shows what the camera sees.
                seen = driver.node.bl_idname == "ShaderNodeLightPath" and driver.name == "Is Camera Ray"
                order = (second, first) if seen else (first, second)
                hidden, _, _ = Graph.source(order[1], inside)
                if hidden and hidden.node.bl_idname == "ShaderNodeBsdfTransparent":
                    channels["casts_shadows"] = False
                return walk(order[0], inside) or walk(order[1], inside)
            kinds = []
            for side in (first, second):
                end_of_side, _, _ = Graph.source(side, inside)
                kinds.append(end_of_side.node.bl_idname if end_of_side else "")
            clear = [kind == "ShaderNodeBsdfTransparent" for kind in kinds]
            if clear[0] != clear[1]:
                if not walk(second if clear[0] else first, inside):
                    return False
                alpha = Channel(0.5, factor, inside)
                alpha.is_inverted = clear[1]
                if alpha.output is None and alpha.is_inverted:
                    alpha.value = 1 - alpha.value
                channels["alpha"] = alpha
                return True
            if "ShaderNodeBsdfPrincipled" == kinds[1] != kinds[0]:
                first, second = second, first
            note("only the main one of several mixed surfaces is used", material.name)
            return walk(first, inside) or walk(second, inside)
        if node.bl_idname == "ShaderNodeAddShader":
            note("only the main one of several mixed surfaces is used", material.name)
            return walk(node.inputs[0], inside) or walk(node.inputs[1], inside)
        if node.bl_idname in ("ShaderNodeBsdfTransparent", "ShaderNodeHoldout"):
            return False
        take(node, inside)
        return True

    if not walk(end.inputs["Surface"], ()):
        return None
    return channels


# Nodes whose result depends on more than the place in an image.
OBJECT_NODES = {
    "ShaderNodeVertexColor": "vertex colors", "ShaderNodeAttribute": "attributes",
    "ShaderNodeObjectInfo": "a random value per object", "ShaderNodeNewGeometry": "the shape",
    "ShaderNodeAmbientOcclusion": "occlusion", "ShaderNodeBevel": "bevels",
    "ShaderNodeLayerWeight": "the angle of view", "ShaderNodeFresnel": "the angle of view",
    "ShaderNodeCameraData": "the distance", "ShaderNodeWireframe": "the shape"}


def constant(socket, groups):
    """The value of an input as a number or vector, or None if it is not the same everywhere."""
    output, groups, last = Graph.source(socket, groups)
    if output is None:
        value = getattr(last, "default_value", None)
        return value if value is None or isinstance(value, (int, float)) else tuple(value)[:3]
    node = output.node
    if node.bl_idname in ("ShaderNodeValue", "ShaderNodeRGB"):
        value = output.default_value
        return value if isinstance(value, float) else tuple(value)[:3]
    if node.bl_idname == "ShaderNodeCombineXYZ":
        values = tuple(constant(part, groups) for part in node.inputs)
        return None if any(not isinstance(value, (int, float)) for value in values) else values
    return None


class Mapping:
    """How images lie on a mesh: where their coordinates come from, and a matrix that changes them."""

    def __init__(self, kind="UV", layer="", matrix=None, is_box=False):
        self.kind, self.layer, self.is_box = kind, layer, is_box
        self.matrix = matrix or mathutils.Matrix.Identity(4)

    def size(self):
        return max(self.matrix.to_3x3().col[0].length, 1e-6)

    def key(self):
        return self.kind, self.layer, self.is_box, tuple(
            round(value, 5) for row in self.matrix for value in row)

    def to_json(self):
        return self.kind, self.layer, [list(row) for row in self.matrix], self.is_box

    @staticmethod
    def from_json(values):
        kind, layer, matrix, is_box = values
        return Mapping(kind, layer, mathutils.Matrix(matrix), is_box)

    def changed(self, matrix):
        return Mapping(self.kind, self.layer, matrix @ self.matrix, self.is_box)


def vector(value):
    return mathutils.Vector((value,) * 3 if isinstance(value, (int, float)) else value or (0, 0, 0))


def mapping_from(socket, groups, default):
    """Follows the nodes that make coordinates. What is not a matrix is left out."""
    output, groups, _ = Graph.source(socket, groups)
    if output is None:
        return Mapping(default)
    node, kind = output.node, output.node.bl_idname
    if kind == "ShaderNodeMapping":
        scale = vector(constant(node.inputs["Scale"], groups))
        turn = mathutils.Euler(vector(constant(node.inputs["Rotation"], groups))).to_matrix().to_4x4()
        matrix = turn @ mathutils.Matrix.Diagonal((*scale, 1))
        if "Location" in node.inputs and node.vector_type in ("POINT", "TEXTURE"):
            matrix = mathutils.Matrix.Translation(
                vector(constant(node.inputs["Location"], groups))) @ matrix
        if node.vector_type == "TEXTURE":
            matrix = matrix.inverted_safe()
        return mapping_from(node.inputs["Vector"], groups, default).changed(matrix)
    if kind == "ShaderNodeVectorMath" and node.operation in ("ADD", "SUBTRACT", "MULTIPLY", "SCALE",
                                                             "DIVIDE"):
        first, second = node.inputs[0], node.inputs[1]
        if node.operation == "SCALE":
            second = node.inputs["Scale"]
        value = constant(second, groups)
        if value is None and node.operation in ("ADD", "MULTIPLY"):
            first, value = second, constant(first, groups)
        if value is None:
            first, value = node.inputs[0], (1, 1, 1) if node.operation != "ADD" else (0, 0, 0)
        value = vector(value)
        if node.operation in ("ADD", "SUBTRACT"):
            matrix = mathutils.Matrix.Translation(value if node.operation == "ADD" else -value)
        else:
            if node.operation == "DIVIDE":
                value = mathutils.Vector(1 / part if part else 0 for part in value)
            matrix = mathutils.Matrix.Diagonal((*value, 1))
        return mapping_from(first, groups, default).changed(matrix)
    if kind == "ShaderNodeUVMap":
        return Mapping("UV", node.uv_map)
    if kind == "ShaderNodeAttribute":
        return Mapping("UV", node.attribute_name)
    if kind == "ShaderNodeTexCoord":
        if output.name == "Object" and node.object:
            return Mapping("World", matrix=node.object.matrix_world.inverted_safe())
        return Mapping(output.name if output.name in ("Object", "Generated") else "UV")
    if kind == "ShaderNodeNewGeometry" and output.name == "Position":
        return Mapping("World")
    linked = next((part for part in node.inputs if part.is_linked and part.type == "VECTOR"), None)
    return mapping_from(linked, groups, default) if linked else Mapping(default)


def mapping_of(node, groups):
    is_image = node.bl_idname == "ShaderNodeTexImage"
    result = mapping_from(node.inputs["Vector"], groups, "UV" if is_image else "Generated")
    result.is_box = is_image and node.projection == "BOX" and result.kind != "UV"
    return result


class Baker:
    """Draws what nodes make of images onto a square, alone in a scene of its own."""

    def __init__(self):
        self.scene = None

    def start(self):
        self.scene = bpy.data.scenes.new("kiln_bake")
        bpy.context.window.scene = self.scene
        self.scene.render.engine = "CYCLES"
        cycles = self.scene.cycles
        cycles.device, cycles.samples, cycles.use_denoising = "CPU", 1, False
        cycles.use_adaptive_sampling = False
        # Only what the nodes say is needed, and no light.
        cycles.max_bounces = 0
        mesh = bpy.data.meshes.new("kiln_square")
        mesh.from_pydata([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], [], [(0, 1, 2, 3)])
        self.square = bpy.data.objects.new("kiln_square", mesh)
        self.scene.collection.objects.link(self.square)
        bpy.context.view_layer.objects.active = self.square
        self.square.select_set(True)
        self.mesh = mesh

    def bake(self, material, outputs, size, layers=(), paints=None, subject=None, is_normal=False):
        """The colors of up to 3 outputs, or of one, as rows from the top of red, green, and blue.
        On the square, or on a mesh with its place in the world."""
        if self.scene is None:
            self.start()
        if subject:
            mesh = self.square.data = subject.mesh
            self.square.matrix_world = subject.matrix
            for slot in range(len(mesh.materials)):
                mesh.materials[slot] = material
        else:
            mesh = self.square.data = self.mesh
            self.square.matrix_world = mathutils.Matrix.Identity(4)
            # Nodes can ask for a UV map by name, and for colors.
            while mesh.uv_layers:
                mesh.uv_layers.remove(mesh.uv_layers[0])
            for layer in sorted(set(layers) - {""}) or ["UVMap"]:
                uv = mesh.uv_layers.new(name=layer)
                uv.uv.foreach_set("vector", (0, 0, 1, 0, 1, 1, 0, 1))
            while mesh.color_attributes:
                mesh.color_attributes.remove(mesh.color_attributes[0])
            for name, color in (paints or {}).items():
                paint = mesh.color_attributes.new(name=name or "kiln", type="FLOAT_COLOR", domain="POINT")
                paint.data.foreach_set("color", [*color] * 4)
                if not name:
                    mesh.color_attributes.render_color_index = len(mesh.color_attributes) - 1
            mesh.materials.clear()
            mesh.materials.append(material)
        tree = material.node_tree
        image = bpy.data.images.new("kiln_bake", *size, float_buffer=True, is_data=True)
        target = tree.nodes.new("ShaderNodeTexImage")
        target.image = image
        for node in tree.nodes:
            node.select = False
        target.select = True
        tree.nodes.active = target
        light = tree.nodes.new("ShaderNodeBsdfDiffuse" if is_normal else "ShaderNodeEmission")
        if is_normal:
            if outputs:
                tree.links.new(outputs[0], light.inputs["Normal"])
        elif len(outputs) == 1:
            tree.links.new(outputs[0], light.inputs["Color"])
        else:
            parts = tree.nodes.new("ShaderNodeCombineColor")
            for index, output in enumerate(outputs):
                if isinstance(output, float):
                    parts.inputs[index].default_value = output
                else:
                    tree.links.new(output, parts.inputs[index])
            tree.links.new(parts.outputs[0], light.inputs["Color"])
        end = tree.get_output_node("CYCLES") or tree.get_output_node("ALL")
        before = end.inputs["Surface"].links[0].from_socket
        tree.links.new(light.outputs[0], end.inputs["Surface"])
        bpy.ops.object.bake(type="NORMAL" if is_normal else "EMIT", margin=16 if subject else 0,
                            margin_type="EXTEND", use_clear=True)
        tree.links.new(before, end.inputs["Surface"])
        pixels = np.empty(size[0] * size[1] * 4, np.float32)
        image.pixels.foreach_get(pixels)
        tree.nodes.remove(light)
        tree.nodes.remove(target)
        bpy.data.images.remove(image)
        return pixels.reshape(size[1], size[0], 4)[::-1, :, :3]


class Subject:
    """A mesh that a material is baked on, and where it is in the world. With a size, the active UV
    map of the mesh is made for the image, and not the one that the material uses."""

    def __init__(self, mesh, matrix, size=None, name=""):
        self.mesh, self.matrix, self.size, self.name = mesh, matrix, size, name


class Converted:
    """A material that is written: its file, how its images lie on meshes, whether it blocks light,
    and the images that are only at one place: their materials with the mapping of each. If it is
    baked on all surfaces that have it, the path is empty, and it has those surfaces instead."""

    def __init__(self, path, mapping, casts_shadows=True, signs=(), surfaces=()):
        self.path, self.mapping, self.casts_shadows, self.signs = path, mapping, casts_shadows, signs
        self.surfaces = list(surfaces)

    def to_json(self):
        return [self.path, self.mapping.to_json(), self.casts_shadows,
                [(path, mapping.to_json()) for path, mapping in self.signs], self.surfaces]

    @staticmethod
    def from_json(values):
        path, mapping, casts_shadows, signs, surfaces = values
        return Converted(path, Mapping.from_json(mapping), casts_shadows,
                         [(path, Mapping.from_json(mapping)) for path, mapping in signs], surfaces)


baker = Baker()
# Images that several materials can share.
made_images = {}
named_images = {}


def write_material(name, content):
    path, target = project_file("materials", name + ".material.json")
    with open(target, "w") as file:
        json.dump(content, file)
    return path


def is_sign(node, mapping, main):
    """Whether an image is a sign or a stain at one place, and not all over the material."""
    return (node.extension != "REPEAT" and mapping.kind in ("Object", "World") and
            not mapping.is_box and mapping.key() != main.key())


def convert_material(material, paints, subject):
    """Writes the .material.json file. Returns what meshes need to know, or None for an invisible
    one.
    Paints are the colors that the vertices of its meshes have on average. The subject is the only
    mesh with this material, if it has a place in the image for each of its triangles."""
    surface = surface_of(material)
    if surface is None:
        note("without a surface, so nothing with this material is shown", material.name)
        return None
    name = names_of_things["materials", material.name_full]
    result = {}
    channels = [c for kind, c in surface.items() if isinstance(c, Channel) and kind != "any_normal"]
    nodes = [node for channel in channels for node, _ in channel.nodes]
    reasons = {OBJECT_NODES[node.bl_idname] for node in nodes if node.bl_idname in OBJECT_NODES}
    subject = subject if reasons or (subject and subject.size) else None
    has_heights = False
    if subject and subject.size:
        # Names of other files have no hyphens.
        name = f"{name}-{subject.name}"
        end = material.node_tree.get_output_node("CYCLES") or material.node_tree.get_output_node("ALL")
        has_heights = end.inputs["Displacement"].is_linked
        # The shape stays, so heights become bumps.
        material.displacement_method = "BUMP"
    for reason in () if subject else sorted(reasons):
        note(f"does not change with {reason}, as it does in Blender", material.name)

    for node in nodes:
        if node.bl_idname == "ShaderNodeTexImage" and node.image and not image_size(node.image)[0]:
            note("image files are missing", os.path.basename(node.image.filepath) or node.image.name)

    # The meshes get the mapping of the largest image, and the others repeat inside of it.
    placed, others = {}, []
    for channel in channels:
        for node, groups in channel.nodes:
            if node.bl_idname == "ShaderNodeTexImage" and node.image and image_size(node.image)[0]:
                placed[node.as_pointer()] = (node, mapping_of(node, groups))
            elif node.bl_idname.startswith("ShaderNodeTex") and "Vector" in node.inputs:
                others.append((node, mapping_of(node, groups)))
    mappings = [mapping for _, mapping in placed.values()]
    if subject or not mappings:
        main = Mapping()
    else:
        mappings = [mapping for node, mapping in placed.values()
                    if node.extension == "REPEAT"] or mappings[:1]
        kinds = collections.Counter(mapping.kind for mapping in mappings)
        # Of those that are as common, the one that hides seams better.
        kind = max(kinds, key=lambda kind: (kinds[kind], kind != "UV"))
        main = min((m for m in mappings if m.kind == kind), key=lambda m: m.size())
        main.is_box = any(m.is_box for m in mappings if m.kind == kind)
        if len(kinds) > 1:
            note("images are placed in several ways, of which one is used", material.name)

    def source_file(channel, wanted=("Color",)):
        """The image, if the channel is just one that Kiln can read, with the mapping of the mesh."""
        if subject or channel.output is None or channel.output.name not in wanted:
            return None
        node = channel.output.node
        if node.bl_idname != "ShaderNodeTexImage" or node.as_pointer() not in placed:
            return None
        if placed[node.as_pointer()][1].key() != main.key() or node.extension != "REPEAT":
            return None
        return copy_image(node.image)

    def plain_data(channel):
        """What identifies the numbers of a channel, if they are those of an image without changes:
        the image, and which of its colors, where None is all of them."""
        if subject:
            return None
        if channel.output is None:
            return round(min(max(float(channel.value), 0.0), 1.0) * 255)
        output, groups, color = channel.output, channel.groups, None
        if output.node.bl_idname == "ShaderNodeSeparateColor" and output.node.mode == "RGB":
            color = ("Red", "Green", "Blue").index(output.name)
            output, groups, _ = Graph.source(output.node.inputs[0], groups)
        if output is None or output.name != "Color" or output.node.as_pointer() not in placed:
            return None
        node, mapping = placed[output.node.as_pointer()]
        if (mapping.key() != main.key() or node.extension != "REPEAT" or
                not node.image.colorspace_settings.is_data):
            return None
        name = names_of_things["images", node.image.name_full]
        named_images[name] = node.image
        return name, color

    def pack(roughness, metallic):
        """The path of an image with both, made without baking, or None if that is not possible."""
        kinds = plain_data(roughness), plain_data(metallic)
        if None in kinds or ("pack", kinds) in made_images:
            return made_images.get(("pack", kinds)) if None not in kinds else None
        planes = []
        for kind in kinds:
            if isinstance(kind, tuple):
                image, color = data_of(named_images[kind[0]]), kind[1]
                kind = image[:, :, min(color or 0, image.shape[2] - 1)]
            planes.append(kind)
        shapes = {plane.shape for plane in planes if not isinstance(plane, int)}
        if len(shapes) != 1:
            return None
        pixels = np.full((*shapes.pop(), 3), 255, np.uint8)
        pixels[:, :, 1], pixels[:, :, 2] = planes
        owner = "_".join(f"{kind[0]}_{kind[1] or 0}"
                         if isinstance(kind, tuple) else str(kind) for kind in kinds)
        made_images["pack", kinds] = save("packed", pixels, False, owner)
        return made_images["pack", kinds]

    def size_of(channels):
        if subject and subject.size:
            # Shine is never as sharp as colors and bumps, and every pixel takes time.
            return (subject.size // (2 if len(channels) > 1 else 1),) * 2
        # An image for a whole object can have a street on it.
        width, height, largest = 4, 4, LARGEST_BAKE * (2 if subject else 1)
        for channel in channels:
            for node in channel.images():
                repeats = max(1, round(placed[node.as_pointer()][1].size() / main.size()))
                width = max(width, image_size(node.image)[0] * repeats)
                height = max(height, image_size(node.image)[1] * repeats)
            # One image keeps its size, unless this is for a quick look. Mixtures are slow to bake,
            # and rarely sharp everywhere.
            sources = {node.image.name_full: node.image for node in channel.images()}
            if len(sources) == 1 and LARGEST_BAKE >= 2048:
                largest = max(largest, *image_size(next(iter(sources.values()))))
            # Patterns without an image, down to what is calculated from the coordinates alone.
            if any((n.bl_idname.startswith("ShaderNodeTex") and
                    n.bl_idname != "ShaderNodeTexImage") or n.bl_idname == "ShaderNodeUVMap"
                   for n, _ in channel.nodes) and not sources:
                width, height = max(width, 1024), max(height, 1024)
        shrink = max(1, max(width, height) / largest)
        return int(width / shrink), int(height / shrink)

    is_prepared = False

    def bake(channels, is_normal=False):
        nonlocal is_prepared
        if not is_prepared and not subject:
            # The square shows the largest image once, because the meshes have its mapping.
            inverse = main.matrix.inverted_safe()
            for node, mapping in [*placed.values(), *others]:
                tree, matrix = node.id_data, mapping.matrix @ inverse
                if node.bl_idname == "ShaderNodeTexImage":
                    if node.projection == "BOX":
                        node.projection = "FLAT"
                    if is_sign(node, mapping, main):
                        matrix = (mathutils.Matrix.Translation((-9, -9, -9)) @
                                  mathutils.Matrix.Scale(0.001, 4))
                source = tree.nodes.new("ShaderNodeTexCoord")
                change = tree.nodes.new("ShaderNodeMapping")
                place, turn, scale = matrix.decompose()
                change.inputs["Location"].default_value = place
                change.inputs["Rotation"].default_value = turn.to_euler()
                change.inputs["Scale"].default_value = scale
                tree.links.new(source.outputs["UV"], change.inputs["Vector"])
                tree.links.new(change.outputs["Vector"], node.inputs["Vector"])
            is_prepared = True
        size = size_of([c for c in channels if isinstance(c, Channel)])
        for channel in channels:
            for node in channel.images() if isinstance(channel, Channel) and not subject else ():
                if image_size(node.image) == size:
                    node.interpolation = "Closest"
        outputs = [c if isinstance(c, float) else
                   float(c.value) if c.output is None else Graph.outside(c.output, c.groups)
                   for c in channels]
        layers = {n.uv_map for c in channels if isinstance(c, Channel) for n, _ in c.nodes
                  if n.bl_idname == "ShaderNodeUVMap"}
        return baker.bake(material, outputs, size, layers, paints, subject, is_normal)

    def is_plain(pixels):
        def spread(some):
            return float(np.max(np.ptp(some.reshape(-1, some.shape[-1]), axis=0)))

        # A few tell for most images that they are not.
        return spread(pixels[::31, ::31]) < 0.004 and spread(pixels) < 0.004

    def save(kind, pixels, is_color, owner=""):
        path, target = project_file("images", f"{owner or name}_{kind}.png")

        def write(path):
            write_png(path, pixels if pixels.dtype == np.uint8 else to_bytes(pixels, is_color))

        writing.append(writers.submit(write_whole, target, write))
        return path

    # Color, with how much can be seen through it.
    color, alpha, transmission = surface["color"], surface["alpha"], surface["transmission"]
    is_inverted = getattr(alpha, "is_inverted", False)
    # Kiln takes the alpha of the same image.
    has_own_alpha = (alpha.output is not None and alpha.output.name == "Alpha" and
                     not is_inverted and color.output is not None and
                     alpha.output.node == color.output.node)
    path = source_file(color) if has_own_alpha or alpha.output is None else None
    clear = None
    if transmission.output is not None:
        # Clear glass still has some color of its own.
        clear, path = 1 - bake([transmission])[:, :, :1] * 0.85, None
        result.update(transparency="glass", refraction=round(min(max(surface["ior"], 1.0), 3.0), 3))
        if clear.min() > 0.9:
            clear = None
            del result["transparency"], result["refraction"]
    elif transmission.value > 0.5 and alpha.output is None:
        result.update(transparency="glass", opacity=0.15,
                      refraction=round(min(max(surface["ior"], 1.0), 3.0), 3))
    if clear is None and alpha.output is not None:
        if path is None:
            clear = bake([alpha])[:, :, :1]
            clear = 1 - clear if is_inverted else clear
        if clear is not None and is_plain(clear):
            alpha = Channel(float(clear.mean()))
            clear = None
        else:
            # Leaves and fences are there or not, even if their edges are soft. Eyelashes and
            # stains are something between, which costs a lot more to draw.
            is_soft = clear is not None and (
                np.mean((clear > 0.1) & (clear < 0.9)) > 4 * np.mean(clear >= 0.9))
            result.update(transparency="fade" if is_soft else "cutout", double_sided=True)
    if "transparency" not in result and alpha.value < 0.999 and alpha.output is None:
        result.update(transparency="fade", opacity=round(max(alpha.value, 0.0), 4))

    result["base_color"] = [1, 1, 1]
    if path or (clear is None and (path := source_file(color))):
        result["base_color_texture"] = path
    elif color.output is None and clear is None:
        result["base_color"] = rounded(np.clip(color.value, 0, 1))
    else:
        if color.output is not None:
            pixels = bake([color])
        else:
            pixels = np.ones((*clear.shape[:2], 3), np.float32) * np.float32(color.value)
        if clear is not None:
            # Both have the size that they need.
            height = max(pixels.shape[0], clear.shape[0])
            width = max(pixels.shape[1], clear.shape[1])

            def grown(image):
                rows = np.arange(height) * image.shape[0] // height
                return image[rows][:, np.arange(width) * image.shape[1] // width]

            pixels = np.concatenate([grown(to_bytes(pixels, True)),
                                     grown(to_bytes(clear, False))], axis=2)
        if clear is None and is_plain(pixels):
            result["base_color"] = rounded(np.clip(pixels.reshape(-1, 3).mean(axis=0), 0, 1))
        else:
            result["base_color_texture"] = save("color", pixels, True)

    # Roughness is in green and metal in blue, so a gray image works if nothing is metal.
    roughness, metallic = surface["roughness"], surface["metallic"]
    path = None
    if metallic.output is None and metallic.value < 0.001:
        path = source_file(roughness)
    packed = None
    if path is None and not (roughness.output is None and metallic.output is None):
        packed = pack(roughness, metallic)
    if path or packed:
        result.update(metallic_roughness_texture=path or packed, roughness=1,
                      metallic=1 if packed else 0)
    elif roughness.output is None and metallic.output is None:
        result["roughness"] = round(min(max(roughness.value, 0.0), 1.0), 4)
        result["metallic"] = round(min(max(metallic.value, 0.0), 1.0), 4)
    else:
        pixels = bake([1.0, roughness, metallic])
        if is_plain(pixels):
            mean = np.clip(pixels.reshape(-1, 3).mean(axis=0), 0, 1)
            result["roughness"], result["metallic"] = rounded(mean[1:], 4)
        else:
            result.update(metallic_roughness_texture=save("roughness", pixels, False),
                          roughness=1, metallic=1)

    normal = surface["normal"]
    if subject and subject.size:
        # Images lie in other directions than before, so bumps have to be turned.
        if surface["any_normal"] or has_heights:
            pixels = bake([surface["any_normal"]] if surface["any_normal"] else [], is_normal=True)
            result["normal_texture"] = save("normal", pixels, False)
    elif normal.output is not None and surface["normal_strength"] > 0:
        path = source_file(normal)
        kind = plain_data(normal)
        if path is None and kind is not None and kind[1] is None:
            if kind not in made_images:
                pixels = data_of(named_images[kind[0]])
                made_images[kind] = save("map", pixels[:, :, :3], False, kind[0])
            path = made_images[kind]
        if path is None:
            pixels = bake([normal])
            path = None if is_plain(pixels) else save("normal", pixels, False)
        if path:
            result["normal_texture"] = path
            if abs(surface["normal_strength"] - 1) > 0.001:
                result["normal_strength"] = round(surface["normal_strength"], 4)
    elif surface["mixed_normal"]:
        pixels = bake([surface["mixed_normal"]], is_normal=True)
        if not is_plain(pixels):
            result["normal_texture"] = save("normal", pixels, False)

    emission, strength = surface["emission"], surface["emission_strength"]
    power = strength.value if strength.output is None else 1.0
    if power > 0 and (emission.output is not None or max(emission.value) > 0):
        if emission.output is None:
            result["emissive"] = rounded(np.array(emission.value) * power)
        else:
            path = source_file(emission)
            if path is None:
                pixels = bake([emission])
                path = save("light", pixels, True) if pixels.max() > 0.004 else None
            if path:
                result.update(emissive=[round(power, 4)] * 3, emissive_texture=path)

    is_glass = result.get("transparency") == "glass"
    if surface["coat"] > 0.01 and not is_glass:
        result.update(finish="clear_coat", finish_strength=round(min(surface["coat"], 1.0), 3),
                      finish_roughness=round(min(max(surface["coat_roughness"], 0.0), 1.0), 3))
    elif surface["sheen"] > 0.01 and not is_glass:
        result.update(finish="cloth", finish_strength=round(min(surface["sheen"], 1.0), 3),
                      finish_roughness=0.3)
    signs = []
    for node, mapping in () if subject else placed.values():
        picture = copy_image(node.image) if is_sign(node, mapping, main) else None
        if picture and any(node == other for other, _ in color.nodes):
            sign = names_of_things["images", node.image.name_full]
            signs.append((write_material(f"{name}_{sign}", {
                "base_color": [1, 1, 1], "base_color_texture": picture,
                "roughness": result.get("roughness", 0.5)}), mapping))
    return Converted(write_material(name, result), main, surface["casts_shadows"], signs)


# Meshes


class Part:
    """The triangles of a mesh with one material."""

    def __init__(self, positions, normals, uvs, triangles):
        self.arrays = positions, normals, uvs, triangles
        self.digest = hashlib.blake2b(digest_size=16)
        for array in self.arrays:
            self.digest.update(array.tobytes())
        self.digest = self.digest.digest()


def weld(vertices, normals, uvs):
    """Which corners are the first of their kind, and which of those every corner is."""
    packed = np.clip(np.round(normals * 511), -511, 511).astype(np.int64) + 512
    packed = packed[:, 0] | packed[:, 1] << 10 | packed[:, 2] << 20 | vertices.astype(np.int64) << 30
    places = np.ascontiguousarray(uvs, np.float32).view(np.int64).ravel()
    order = np.lexsort((places, packed))
    is_new = np.empty(len(order), bool)
    is_new[:1] = True
    is_new[1:] = (packed[order[1:]] != packed[order[:-1]]) | (places[order[1:]] != places[order[:-1]])
    group = np.empty(len(order), np.int64)
    group[order] = np.cumsum(is_new) - 1
    first = order[is_new]
    # In the order of the mesh, which the GPU likes better than a sorted one.
    ranks = np.argsort(first)
    place = np.empty(len(first), np.int64)
    place[ranks] = np.arange(len(first))
    return first[ranks], place[group]


def image_places(mesh, mapping, loops, vertices, positions, world):
    """Where each corner is in the images, before Kiln's flip of V."""
    if mapping.kind == "UV":
        layers = mesh.uv_layers
        layer = layers.get(mapping.layer) if mapping.layer else None
        layer = layer or next((l for l in layers if l.active_render), None)
        places = np.zeros((len(mesh.loops), 3), np.float32)
        if layer:
            values = np.empty(len(mesh.loops) * 2, np.float32)
            layer.uv.foreach_get("vector", values)
            places[:, :2] = values.reshape(-1, 2)
        places = places[loops]
    else:
        places = positions[vertices].astype(np.float32)
        if mapping.kind == "Generated":
            low, high = positions.min(axis=0), positions.max(axis=0)
            places = (places - low) / np.maximum(high - low, 1e-6)
        elif mapping.kind == "World":
            places = places @ np.array(world.to_3x3(), np.float32).T + np.float32(world.translation)
    matrix = np.array(mapping.matrix, np.float32)
    places = places @ matrix[:3, :3].T + matrix[:3, 3]
    if mapping.is_box:
        # As Cycles does it, so that writing is not mirrored.
        corners = positions[vertices].reshape(-1, 3, 3)
        across = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
        axis = np.abs(across).argmax(axis=1)
        is_mirrored = np.take_along_axis(across, axis[:, None], axis=1)[:, 0] > 0
        is_mirrored = np.repeat(np.where(axis == 0, ~is_mirrored, is_mirrored), 3)
        choices = np.array([[1, 2], [0, 2], [1, 0]])[np.repeat(axis, 3)]
        places = np.take_along_axis(places, choices, axis=1)
        places[:, 0] = np.where(is_mirrored, 1 - places[:, 0], places[:, 0])
    return places[:, :2]


def turned(vectors):
    """From Blender's axes to those of Kiln."""
    return np.column_stack((vectors[:, 0], vectors[:, 2], -vectors[:, 1])).astype(np.float32)


def read_mesh(mesh, materials, world, is_moved):
    """The parts of a mesh, with their materials. Moves it to its place in the world if asked to."""
    mesh.calc_loop_triangles()
    count = len(mesh.loop_triangles)
    if count == 0:
        return []
    loops = np.empty(count * 3, np.int32)
    mesh.loop_triangles.foreach_get("loops", loops)
    slots = np.empty(count, np.int32)
    mesh.loop_triangles.foreach_get("material_index", slots)
    vertex_of = np.empty(len(mesh.loops), np.int32)
    mesh.loops.foreach_get("vertex_index", vertex_of)
    positions = np.empty(len(mesh.vertices) * 3, np.float32)
    mesh.vertices.foreach_get("co", positions)
    positions = positions.reshape(-1, 3)
    normals = np.empty(len(mesh.loops) * 3, np.float32)
    mesh.corner_normals.foreach_get("vector", normals)
    normals = normals.reshape(-1, 3)
    shown, shown_normals = positions, normals
    if is_moved:
        shown = positions @ np.array(world.to_3x3(), np.float32).T + np.float32(world.translation)
        shown_normals = normals @ np.array(world.to_3x3().inverted_safe(), np.float32)
        shown_normals /= np.maximum(np.linalg.norm(shown_normals, axis=1, keepdims=True), 1e-9)

    parts = []
    slots = np.clip(slots, 0, len(materials) - 1)
    for slot in np.unique(slots):
        converted = materials[slot]
        if converted is None or converted.surfaces:
            continue
        mapping = converted.mapping
        here = loops.reshape(-1, 3)[slots == slot].ravel()
        vertices = vertex_of[here]
        uvs = image_places(mesh, mapping, here, vertices, positions, world).copy()
        uvs[:, 1] = 1 - uvs[:, 1]
        # Far from 0, there is little precision left, and whole numbers do not show in images that
        # repeat.
        uvs -= np.floor(uvs.min(axis=0))
        first, index = weld(vertices, shown_normals[here], uvs)
        parts.append((converted, Part(turned(shown[vertices[first]]),
                                      turned(shown_normals[here[first]]),
                                      np.ascontiguousarray(uvs[first], np.float32),
                                      index.astype(np.uint32))))
    return parts


def write_glb(path, part):
    positions, normals, uvs, triangles = part.arrays
    views, accessors, data, offset = [], [], [], 0
    for array, kind, component, target in ((positions, "VEC3", 5126, 34962),
                                           (normals, "VEC3", 5126, 34962),
                                           (uvs, "VEC2", 5126, 34962),
                                           (triangles, "SCALAR", 5125, 34963)):
        accessors.append({"bufferView": len(views), "componentType": component,
                          "count": len(array), "type": kind})
        views.append({"buffer": 0, "byteOffset": offset, "byteLength": array.nbytes, "target": target})
        data.append(array.tobytes())
        offset += array.nbytes
    accessors[0]["min"] = [float(v) for v in positions.min(axis=0)]
    accessors[0]["max"] = [float(v) for v in positions.max(axis=0)]
    text = json.dumps({
        "asset": {"version": "2.0", "generator": "kiln import"}, "scene": 0,
        "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                                    "indices": 3}]}],
        "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": offset}]},
        separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    with open(path, "wb") as file:
        file.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(text) + 8 + offset))
        file.write(struct.pack("<II", len(text), 0x4E4F534A) + text)
        file.write(struct.pack("<II", offset, 0x004E4942))
        for piece in data:
            file.write(piece)


def default_material():
    return Converted(write_material("default", {"base_color": [0.8, 0.8, 0.8]}), Mapping())


# The scene


def transform_of(matrix):
    place, turn, scale = matrix.decompose()
    result = {}
    if place.length > 1e-6:
        result["position"] = rounded(place, 4)
    angles = rounded((math.degrees(angle) for angle in turn.to_euler("XYZ")), 3)
    if any(angles):
        result["rotation"] = angles
    if max(abs(value - 1) for value in scale) > 1e-4:
        result["scale"] = rounded(scale)
    return result


def is_skewed(matrix):
    place, turn, scale = matrix.decompose()
    again = mathutils.Matrix.LocRotScale(place, turn, scale)
    size = max(max(abs(v) for v in scale), 1e-6)
    return max(abs(a - b) for x, y in zip(again, matrix) for a, b in zip(x, y)) > 1e-3 * size


def split_into_copies(places):
    """Groups of places that differ only by where they are, a turn around Y, and one size, which is
    what a .copies.json file can hold. Returns the first place of each, with the copies."""
    left = np.array([[list(row) for row in place] for place in places], np.float64)
    names = np.arange(len(left))
    while len(left):
        base = left[0]
        if abs(np.linalg.det(base[:3, :3])) < 1e-12:
            left, names = left[1:], names[1:]
            continue
        local = np.linalg.inv(base) @ left
        size = np.cbrt(np.linalg.det(local[:, :3, :3]))
        size = np.where(np.abs(size) < 1e-9, 1e-9, size)
        turn = np.arctan2(local[:, 0, 2], local[:, 0, 0])
        wanted = np.zeros((len(local), 3, 3))
        wanted[:, 0, 0] = wanted[:, 2, 2] = np.cos(turn)
        wanted[:, 0, 2], wanted[:, 2, 0], wanted[:, 1, 1] = np.sin(turn), -np.sin(turn), 1
        fits = (size > 0) & (np.abs(local[:, :3, :3] / size[:, None, None] - wanted)
                             .max(axis=(1, 2)) < 2e-3)
        fits[0] = True
        copies = np.column_stack((local[:, :3, 3], np.degrees(turn), size))[fits]
        yield names[0], copies
        left, names = left[~fits], names[~fits]


def convert_light(light, matrix):
    data = light.data
    result = {"type": {"SUN": "directional", "POINT": "point", "SPOT": "spot", "AREA": "area"}[data.type]}
    strength = data.energy * 2 ** getattr(data, "exposure", 0)
    color = np.array(data.color, np.float64)
    if getattr(data, "use_temperature", False):
        color = color * np.array(data.temperature_color)
    result["color"] = rounded(color / max(color.max(), 1e-6))
    strength *= max(color.max(), 1e-6)
    if data.type == "SUN":
        result["intensity"] = strength
        result["angle"] = round(min(math.degrees(data.angle), 20), 3)
    elif data.type == "AREA":
        scale = matrix.to_scale()
        width = data.size * scale.x
        height = (data.size_y if data.shape in ("RECTANGLE", "ELLIPSE") else data.size) * scale.y
        result.update(width=max(round(width, 4), 0.001), height=max(round(height, 4), 0.001))
        # Watts leave a rectangle evenly into half of all directions.
        result["intensity"] = strength / math.pi
    else:
        result["intensity"] = strength / (4 * math.pi)
        result["radius"] = round(data.shadow_soft_size, 4)
    if data.type == "SPOT":
        outer = min(math.degrees(data.spot_size) / 2, 89)
        result.update(outer_angle=round(outer, 3), inner_angle=round(outer * (1 - data.spot_blend), 3))
    if data.type != "SUN":
        # Where it is too weak to notice. Large lights are slow where they reach.
        result["range"] = round(min(max(math.sqrt(result["intensity"] / 0.05), 1), 100), 2)
    result["intensity"] = round(result["intensity"], 4)
    if not data.use_shadow:
        result["shadows"] = False
    # Without the scale, which is in its size.
    place, turn, _ = (AXES @ matrix).decompose()
    return {"transform": transform_of(mathutils.Matrix.LocRotScale(place, turn, None)), "light": result}


def convert_world(world):
    if world is None or not world.node_tree:
        return {"environment": {"color": rounded(world.color if world else (0.05,) * 3)}}
    end = world.node_tree.get_output_node("ALL") or world.node_tree.get_output_node("CYCLES")
    if end is None:
        return {}
    nodes = Graph.before(end.inputs["Surface"], ()).values()
    strength = 1.0
    for node, groups in nodes:
        if node.bl_idname == "ShaderNodeBackground":
            strength = Channel(1.0, node.inputs["Strength"], groups).value
            color = Channel((0.05,) * 3, node.inputs["Color"], groups).value
    result = {"intensity": round(float(strength), 4)}
    picture = next(((n, g) for n, g in nodes if n.bl_idname == "ShaderNodeTexEnvironment" and
                    n.image and image_size(n.image)[0]), None)
    if picture is None:
        if any(n.bl_idname == "ShaderNodeTexSky" for n, _ in nodes):
            return {"atmosphere": {}}
        result["color"] = rounded(np.clip(color, 0, 1))
        return {"environment": result}
    node, groups = picture
    path, target = project_file("images", unique_name("images", "sky") + ".hdr")
    source = bpy.path.abspath(node.image.filepath)
    if source.lower().endswith(".hdr") and os.path.isfile(source):
        shutil.copyfile(source, target)
    else:
        settings = bpy.data.scenes.new("kiln_sky")
        settings.render.image_settings.file_format = "HDR"
        settings.view_settings.view_transform = "Raw"
        node.image.save_render(target, scene=settings)
    result["image"] = path
    turn = mapping_from(node.inputs["Vector"], groups, "Generated").matrix.to_euler().z
    # The middle of the picture is toward +X in Blender, and toward -Z in Kiln. Blender turns the
    # direction that it looks up, and Kiln the picture, which is the other way around.
    result["rotation"] = round((180 - math.degrees(turn) - 90) % 360 - 180, 3)
    return {"environment": result}


def show_as_rendered():
    """Blender's window can show simpler shapes than its pictures, to be faster."""
    for thing in bpy.data.objects:
        for modifier in thing.modifiers:
            modifier.show_viewport = modifier.show_render
            if modifier.type in ("SUBSURF", "MULTIRES"):
                modifier.levels = modifier.render_levels
    for tree in bpy.data.node_groups:
        for node in [node for node in tree.nodes if node.bl_idname == "GeometryNodeIsViewport"]:
            never = tree.nodes.new("FunctionNodeInputBool")
            never.boolean = False
            for link in list(node.outputs[0].links):
                tree.links.new(never.outputs[0], link.to_socket)
    bpy.context.view_layer.update()


def objects_seen(graph):
    """Every object and copy that shows up in pictures: itself, the one that it came from, whether it
    is a copy, and its place."""
    for instance in graph.object_instances:
        thing = instance.object
        original = thing.original
        holder = instance.parent.original if instance.is_instance and instance.parent else original
        if thing.type not in ("MESH", "LIGHT") or original.hide_render or holder.hide_render:
            continue
        # As in rendered pictures, what repeats its children hides them where they really are.
        if not instance.is_instance and (not instance.show_self or (
                original.parent and original.parent.instance_type in ("VERTS", "FACES"))):
            continue
        if thing.type == "MESH" and not (original.visible_camera and holder.visible_camera):
            note("left out, because cameras do not see it", holder.name)
            continue
        yield thing, holder, instance.is_instance, instance.matrix_world.copy()


def materials_of(thing):
    slots = [slot.material for slot in thing.material_slots] or list(thing.data.materials)
    return tuple(material.name_full if material else None for material in slots) or (None,)


def painted(mesh, name):
    """The average of the colors that the vertices of a mesh have, and how many there are."""
    colors = mesh.color_attributes
    paint = colors.get(name) if name else (colors[colors.render_color_index] if len(colors) else None)
    if paint is None or not len(paint.data):
        return None
    values = np.empty(len(paint.data) * 4, np.float32)
    paint.data.foreach_get("color", values)
    return values.reshape(-1, 4).mean(axis=0), len(paint.data)


def covers_image(mesh):
    """Whether every triangle has a place of its own in an image, as far as sizes tell."""
    layer = next((layer for layer in mesh.uv_layers if layer.active_render), None)
    if layer is None:
        return False
    uvs = np.empty(len(mesh.loops) * 2, np.float32)
    layer.uv.foreach_get("vector", uvs)
    uvs = uvs.reshape(-1, 2)
    if uvs.min() < -0.01 or uvs.max() > 1.01:
        return False
    mesh.calc_loop_triangles()
    loops = np.empty(len(mesh.loop_triangles) * 3, np.int32)
    mesh.loop_triangles.foreach_get("loops", loops)
    a, b, c = np.moveaxis(uvs[loops].reshape(-1, 3, 2), 1, 0)
    area = np.abs((b - a)[:, 0] * (c - a)[:, 1] - (b - a)[:, 1] * (c - a)[:, 0]).sum() / 2
    return 0.2 < area < 1.02


def nodes_of(tree):
    for node in tree.nodes if tree else ():
        yield node
        if node.bl_idname == "ShaderNodeGroup":
            yield from nodes_of(node.node_tree)


def needs_surfaces(material):
    """Whether a material looks different at every place, so that only images of its own for all
    that has it can show it: if it is painted, or mixes images that are placed in several ways."""
    surface = surface_of(material)
    if surface is None or not surface["casts_shadows"]:
        return False
    # Leaves and glass are many and small.
    if any(surface[name].output for name in ("alpha", "transmission")) or (
            surface["alpha"].value < 1 or surface["transmission"].value > 0.5):
        return False
    kinds = set()
    for channel in surface.values():
        for node, groups in channel.nodes if isinstance(channel, Channel) else ():
            if node.bl_idname in ("ShaderNodeVertexColor", "ShaderNodeBevel") or (
                    node.bl_idname == "ShaderNodeAttribute" and node.attribute_type == "GEOMETRY"):
                return True
            if node.bl_idname == "ShaderNodeNewGeometry" and any(
                    node.outputs[name].is_linked for name in ("Normal", "True Normal", "Pointiness")):
                return True
            if node.bl_idname.startswith("ShaderNodeTex") and "Vector" in node.inputs:
                kinds.add(mapping_of(node, groups).kind)
    return len(kinds) > 1


class Piece:
    """The triangles of one object with one material, with all that the material can ask for."""

    def __init__(self, thing, owner, matrix, slot):
        mesh = thing.data
        mesh.calc_loop_triangles()
        count = len(mesh.loop_triangles)

        def read(items, field, width, kind=np.float32):
            values = np.empty(len(items) * width, kind)
            items.foreach_get(field, values)
            return values.reshape(-1, width) if width > 1 else values

        slots = read(mesh.loop_triangles, "material_index", 1, np.int32)
        last = max(len(thing.material_slots) or len(mesh.materials), 1) - 1
        chosen = np.clip(slots, 0, last) == slot
        self.is_mirrored = matrix.determinant() < 0
        loops = read(mesh.loop_triangles, "loops", 3, np.int32)[chosen]
        # The front has to stay the front when it is moved to its place.
        loops = (loops[:, [0, 2, 1]] if self.is_mirrored else loops).ravel()
        vertices = read(mesh.loops, "vertex_index", 1, np.int32)[loops]
        if not count:
            self.places = np.empty((0, 3), np.float32)
            return
        self.owner, self.matrix, self.casts_shadows = owner, matrix, thing.original.visible_shadow
        self.vertices = vertices
        places = read(mesh.vertices, "co", 3)
        self.places = places[vertices]
        low, high = places.min(axis=0), places.max(axis=0)
        self.box = low, np.maximum(high - low, 1e-6)
        self.normals = read(mesh.corner_normals, "vector", 3)[loops]
        self.uvs = {layer.name: read(layer.uv, "vector", 2)[loops] for layer in mesh.uv_layers}
        self.main_uv = next((l.name for l in mesh.uv_layers if l.active_render), "")
        self.colors = {}
        for layer in mesh.color_attributes:
            if len(layer.data):
                index = loops if layer.domain == "CORNER" else vertices
                self.colors[layer.name] = read(layer.data, "color", 4)[index]
        paints = mesh.color_attributes
        self.main_color = paints[paints.render_color_index].name if len(self.colors) else ""
        self.density = 0.0

    def part(self, chosen):
        """Only some of its triangles."""
        result = copy.copy(self)
        corners = (chosen[:, None] * 3 + np.arange(3)).ravel()
        for name in ("vertices", "places", "normals"):
            setattr(result, name, getattr(self, name)[corners])
        result.uvs = {name: values[corners] for name, values in self.uvs.items()}
        result.colors = {name: values[corners] for name, values in self.colors.items()}
        return result

    def world_places(self):
        matrix = np.array(self.matrix)
        return self.places @ matrix[:3, :3].T + matrix[:3, 3]

    def turn(self):
        """How it is turned, without its size. Images that are projected from the sides follow it."""
        return self.matrix.to_quaternion().to_matrix()


def share_images(pieces, camera):
    """Divides pieces over images, so that each has the pixels that it needs for its distance."""
    room = PACKED * LARGEST_BAKE ** 2
    ready = []
    for piece in pieces:
        if not len(piece.places):
            continue
        corners = piece.world_places().reshape(-1, 3, 3)
        areas = np.linalg.norm(np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]),
                               axis=1) / 2
        middles = corners.mean(axis=1)
        eye = np.array(camera.matrix_world.translation) if camera else middles.mean(axis=0)

        def density(chosen):
            away = np.linalg.norm(corners[chosen] - eye, axis=2).min()
            return max(PIXELS_PER_METER * min(1, SHARP_DISTANCE / max(away, 1e-3)),
                       FEWEST_PIXELS_PER_METER)

        def add(chosen, depth=0):
            """Large ones, such as the ground, are cut in the middle until they fit."""
            wanted = density(chosen)
            if areas[chosen].sum() * wanted ** 2 > room / 2 and len(chosen) > 1 and depth < 8:
                axis = np.ptp(middles[chosen], axis=0).argmax()
                order = chosen[np.argsort(middles[chosen, axis], kind="stable")]
                half = int(np.searchsorted(np.cumsum(areas[order]), areas[order].sum() / 2))
                half = min(max(half, 1), len(order) - 1)
                add(np.sort(order[:half]), depth + 1)
                add(np.sort(order[half:]), depth + 1)
                return
            made = piece.part(chosen)
            made.density = min(wanted, math.sqrt(room / max(areas[chosen].sum(), 1e-9)))
            made.pixels = areas[chosen].sum() * made.density ** 2
            ready.append(made)

        add(np.arange(len(areas)))
    groups = collections.defaultdict(list)
    for piece in ready:
        groups[tuple(round(value, 3) + 0.0 for row in piece.turn() for value in row)].append(piece)
    images = []
    for group in groups.values():
        # Those with the same sharpness together, because an image has one size.
        used = math.inf
        for piece in sorted(group, key=lambda piece: -piece.density):
            if used + piece.pixels > room:
                images.append([])
                used = 0
            images[-1].append(piece)
            used += piece.pixels
    return images


def joined_subject(pieces, number):
    """One mesh with all pieces and a place for each triangle in a new image."""
    turn = pieces[0].turn().to_4x4()
    inverse = np.array(turn.inverted())[:3, :3]
    mesh = bpy.data.meshes.new("kiln_surface")
    places = np.concatenate([piece.world_places() for piece in pieces]) @ inverse.T
    normals = []
    for piece in pieces:
        normal = piece.normals @ np.array(piece.matrix.to_3x3().inverted_safe())
        normals.append(normal @ inverse.T)
    normals = np.concatenate(normals)
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
    # Corners at the same vertex stay together, or unwrapping would make every triangle an island.
    first, index = 0, []
    for piece in pieces:
        index.append(piece.vertices.astype(np.int64) + first)
        first += int(piece.vertices.max()) + 1
    _, chosen, index = np.unique(np.concatenate(index), return_index=True, return_inverse=True)
    count = len(index) // 3
    mesh.vertices.add(len(chosen))
    mesh.vertices.foreach_set("co", places[chosen].astype(np.float32).ravel())
    mesh.loops.add(count * 3)
    mesh.loops.foreach_set("vertex_index", index.astype(np.int32))
    mesh.polygons.add(count)
    mesh.polygons.foreach_set("loop_start", np.arange(0, count * 3, 3, dtype=np.int32))
    mesh.update(calc_edges=True)
    mesh.polygons.foreach_set("use_smooth", np.ones(count, bool))
    mesh.normals_split_custom_set(normals.astype(np.float32))

    def joined(field, main, width):
        """The layers of all pieces. An empty name stands for the main one of each."""
        names = {name for piece in pieces for name in getattr(piece, field)}
        mains = {getattr(piece, main) for piece in pieces}
        shown = mains.pop() if len(mains) == 1 else "kiln_main"
        for name in sorted(names | {shown}):
            values = [getattr(piece, field).get(getattr(piece, main) if name == "kiln_main" else name)
                      for piece in pieces]
            values = [np.zeros((len(piece.places), width), np.float32) if value is None else value
                      for piece, value in zip(pieces, values)]
            yield name or "kiln_main", name == shown, np.concatenate(values)

    for name, is_main, values in list(joined("uvs", "main_uv", 2)):
        # Blender has 8 at most, and one is needed for the new image.
        if len(mesh.uv_layers) < 7 or is_main:
            layer = mesh.uv_layers.new(name=name)
            layer.uv.foreach_set("vector", values.ravel())
            layer.active_render = is_main
    for name, is_main, values in list(joined("colors", "main_color", 4)):
        layer = mesh.color_attributes.new(name=name, type="FLOAT_COLOR", domain="CORNER")
        layer.data.foreach_set("color", values.ravel())
        if is_main:
            mesh.color_attributes.render_color_index = len(mesh.color_attributes) - 1
    # What the material would have asked the objects for. See ask_for_attributes.
    for name, values in (
            ("kiln_object", [piece.places for piece in pieces]),
            ("kiln_generated", [(piece.places - piece.box[0]) / piece.box[1] for piece in pieces]),
            ("kiln_location", [np.tile(np.float32(piece.matrix.translation), (len(piece.places), 1))
                               for piece in pieces]),
            ("kiln_random", [np.full((len(piece.places), 3), zlib.crc32(piece.owner.encode()) / 2**32,
                                     np.float32) for piece in pieces])):
        layer = mesh.attributes.new(name=name, type="FLOAT_VECTOR", domain="CORNER")
        layer.data.foreach_set("vector", np.concatenate(values).astype(np.float32).ravel())
    mesh.materials.append(None)
    unwrap(mesh, np.concatenate([np.full(len(piece.places), piece.density) for piece in pieces]))
    pixels = sum(piece.pixels for piece in pieces)
    size = LARGEST_BAKE
    while size > 256 and pixels < PACKED * (size / 2) ** 2:
        size //= 2
    return Subject(mesh, turn, size, str(number))


def unwrap(mesh, densities):
    """Adds a UV map in which nothing overlaps, and makes it the active one."""
    if baker.scene is None:
        baker.start()
    layer = mesh.uv_layers.new(name="kiln_baked")
    mesh.uv_layers.active = layer
    thing = baker.square
    thing.data = mesh
    thing.matrix_world = mathutils.Matrix.Identity(4)
    bpy.context.view_layer.objects.active = thing
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0, area_weight=0,
                             correct_aspect=True, scale_to_bounds=False)
    bpy.ops.uv.select_all(action="SELECT")
    bpy.ops.uv.average_islands_scale()
    bpy.ops.object.mode_set(mode="OBJECT")
    uvs = np.empty(len(mesh.loops) * 2, np.float32)
    mesh.uv_layers["kiln_baked"].uv.foreach_get("vector", uvs)
    uvs *= np.repeat(densities / densities.max(), 2).astype(np.float32)
    mesh.uv_layers["kiln_baked"].uv.foreach_set("vector", uvs)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.uv.select_all(action="SELECT")
    bpy.ops.uv.pack_islands(rotate=True, rotate_method="CARDINAL", scale=True,
                            margin_method="FRACTION", margin=4 / LARGEST_BAKE, shape_method="AABB")
    bpy.ops.object.mode_set(mode="OBJECT")


def ask_for_attributes(tree):
    """Makes nodes that ask for something of the object read it from the mesh, because objects are
    joined. Its groups become its own, because other materials need them as they are."""
    def replace(output, name, field="Vector"):
        links = list(output.links)
        if links:
            source = tree.nodes.new("ShaderNodeAttribute")
            source.attribute_name = name
            for link in links:
                tree.links.new(source.outputs[field], link.to_socket)

    for node in list(tree.nodes):
        kind = node.bl_idname
        if kind == "ShaderNodeGroup" and node.node_tree:
            node.node_tree = node.node_tree.copy()
            ask_for_attributes(node.node_tree)
        elif kind == "ShaderNodeTexCoord":
            replace(node.outputs["Generated"], "kiln_generated")
            if node.object is None:
                replace(node.outputs["Object"], "kiln_object")
        elif kind == "ShaderNodeObjectInfo":
            replace(node.outputs["Location"], "kiln_location")
            replace(node.outputs["Random"], "kiln_random", "Fac")
        elif (kind.startswith("ShaderNodeTex") and kind != "ShaderNodeTexImage" and
              "Vector" in node.inputs and not node.inputs["Vector"].is_linked):
            source = tree.nodes.new("ShaderNodeAttribute")
            source.attribute_name = "kiln_generated"
            tree.links.new(source.outputs["Vector"], node.inputs["Vector"])


prepared_materials = set()


def convert_surfaces(material, pieces, number):
    """Bakes a material on some of the surfaces that have it, and writes those as meshes."""
    if material.name_full not in prepared_materials:
        ask_for_attributes(material.node_tree)
        prepared_materials.add(material.name_full)
    subject = joined_subject(pieces, number)
    converted = convert_material(material, {}, subject)
    uvs = np.empty(len(subject.mesh.loops) * 2, np.float32)
    subject.mesh.uv_layers["kiln_baked"].uv.foreach_get("vector", uvs)
    uvs = uvs.reshape(-1, 2)
    uvs[:, 1] = 1 - uvs[:, 1]
    baker.square.data = baker.mesh
    bpy.data.meshes.remove(subject.mesh)
    surfaces, first = [], 0
    stem = os.path.basename(converted.path).split(".")[0]
    for index, piece in enumerate(pieces):
        count = len(piece.places)
        matrix, places, normals = piece.matrix, piece.places, piece.normals
        if is_skewed(matrix):
            places = piece.world_places().astype(np.float32)
            normals = normals @ np.array(matrix.to_3x3().inverted_safe(), np.float32)
            normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
            matrix = mathutils.Matrix.Identity(4)
        own, vertices = uvs[first:first + count], piece.vertices
        if piece.is_mirrored and not is_skewed(piece.matrix):
            # Its transform mirrors it again.
            back = (np.arange(0, count, 3)[:, None] + np.array([0, 2, 1])).ravel()
            own, vertices, places, normals = own[back], vertices[back], places[back], normals[back]
        own = np.ascontiguousarray(own)
        chosen, corners = weld(vertices, normals, own)
        part = Part(turned(places[chosen]), turned(normals[chosen]),
                    np.ascontiguousarray(own[chosen]), corners.astype(np.uint32))
        path, target = project_file("meshes", f"{stem}-{index}.glb")
        writing.append(writers.submit(write_glb, target, part))
        surfaces.append((piece.owner, [list(row) for row in matrix], path, converted.path,
                         piece.casts_shadows, piece.world_places().mean(axis=0).tolist(), count // 3))
        first += count
    return Converted("", Mapping(), surfaces=surfaces)


def look_at_materials(graph):
    """The materials that are seen, with what their vertices are painted with, the mesh of those
    that only one has, and for those that need images of their own, the surfaces for each image."""
    wanted, sums, users = {}, collections.defaultdict(dict), collections.defaultdict(dict)
    pieces = collections.defaultdict(list)
    for thing, holder, is_copy, matrix in objects_seen(graph):
        if thing.type != "MESH":
            continue
        for slot, name in enumerate(materials_of(thing)):
            if name not in wanted:
                if IS_DETAILED and name and needs_surfaces(bpy.data.materials[name]):
                    pieces[name] = []
                nodes = list(nodes_of(bpy.data.materials[name].node_tree)) if name else []
                wanted[name] = ({getattr(n, "layer_name", None) or getattr(n, "attribute_name", "")
                                 for n in nodes
                                 if n.bl_idname in ("ShaderNodeVertexColor", "ShaderNodeAttribute")},
                                any(n.bl_idname in OBJECT_NODES for n in nodes))
            if name in pieces:
                pieces[name].append(Piece(thing, holder.name, matrix, slot))
            paints, is_special = wanted[name]
            if not is_special or thing.data.as_pointer() in users[name]:
                continue
            users[name][thing.data.as_pointer()] = None
            if len(users[name]) == 1 and not is_copy and covers_image(thing.data):
                mesh = bpy.data.meshes.new_from_object(thing, preserve_all_data_layers=True,
                                                       depsgraph=graph)
                users[name][thing.data.as_pointer()] = Subject(mesh, matrix)
            for paint in paints:
                found = painted(thing.data, paint)
                if found:
                    color, count = sums[name].get(paint, (0, 0))
                    sums[name][paint] = color + found[0] * found[1], count + found[1]
    return {name: ({paint: total / count for paint, (total, count) in sums[name].items()},
                   next(iter(users[name].values())) if len(users[name]) == 1 else None,
                   share_images(pieces[name], bpy.context.scene.camera) if name in pieces else None)
            for name in wanted}


def pixels_to_bake(material, subject):
    """Roughly how long a material takes, to share the work fairly."""
    images = {node.image.name_full: node.image for node in nodes_of(material.node_tree)
              if node.bl_idname == "ShaderNodeTexImage" and node.image}
    pixels = sum(image_size(image)[0] * image_size(image)[1] for image in images.values())
    return pixels * (4 if subject else 1) + 1


def free_memory():
    try:
        with open("/proc/meminfo") as file:
            return int(re.search(r"MemAvailable:\s+(\d+)", file.read()).group(1)) * 1024
    except OSError:
        return 16 << 30


def tasks_of(used):
    """What there is to convert, the slowest first: materials, and images for surfaces."""
    tasks = []
    for name, (_, subject, images) in used.items():
        if name is None:
            continue
        cost = pixels_to_bake(bpy.data.materials[name], subject)
        if images:
            # Images are read again for each of them.
            tasks += [(cost + 8 * LARGEST_BAKE ** 2, name, number) for number in range(len(images))]
        else:
            tasks.append((cost, name, -1))
    return sorted(tasks, key=lambda task: (-task[0], *task[1:]))


def convert_share(used, folder):
    """Does what no other Blender has taken yet."""
    result = {}
    for index, (_, name, number) in enumerate(tasks_of(used)):
        try:
            os.close(os.open(os.path.join(folder, f"{index}.taken"), os.O_CREAT | os.O_EXCL))
        except FileExistsError:
            continue
        material, (paints, subject, images) = bpy.data.materials[name], used[name]
        if number < 0:
            result[name] = convert_material(material, paints, subject)
        else:
            add_converted(result, name, convert_surfaces(material, images[number], number))
    return result


def add_converted(result, name, converted):
    """The surfaces of one material can come from several Blenders."""
    if converted and converted.surfaces and name in result:
        result[name].surfaces += converted.surfaces
    else:
        result[name] = converted


def convert_materials(used):
    """All materials, with the help of more Blenders if there is a lot to do. Baking in a single
    one leaves half of the processor idle, and reading images nearly all of it."""
    pixels = sum(cost for cost, _, _ in tasks_of(used))
    # Each needs the file, and all images of a material.
    count = min(4, (os.cpu_count() or 4) // 4, int(free_memory() / (5 << 30)), int(pixels / 5e7))
    with tempfile.TemporaryDirectory() as folder:
        helpers = []
        for index in range(1, count):
            path = os.path.join(folder, f"{index}.json")
            helpers.append((path, subprocess.Popen(
                [bpy.app.binary_path, "-b", "--factory-startup", "--disable-autoexec",
                 bpy.data.filepath, "--python-exit-code", "3", "--python", os.path.abspath(__file__),
                 "--", PROJECT, NAME, RESULT, str(LARGEST_BAKE), DETAIL, path],
                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)))
        try:
            converted = convert_share(used, folder)
            for path, helper in helpers:
                _, problems = helper.communicate()
                if helper.returncode != 0:
                    sys.exit("a helper failed:\n" + problems.decode(errors="replace"))
                with open(path) as file:
                    result = json.load(file)
                for name, found in result["materials"].items():
                    add_converted(converted, name, found and Converted.from_json(found))
                for text, names in result["notes"].items():
                    notes.setdefault(text, set()).update(names)
        finally:
            for _, helper in helpers:
                if helper.poll() is None:
                    helper.kill()
                    helper.wait()
    if None in used:
        converted[None] = default_material()
    return converted


def help_with_materials(path):
    used = look_at_materials(bpy.context.evaluated_depsgraph_get())
    # What is wrong with the objects is told by the one that converts them.
    notes.clear()
    result = {name: found and found.to_json()
              for name, found in convert_share(used, os.path.dirname(path)).items()}
    for job in writing:
        job.result()
    with open(path, "w") as file:
        json.dump({"materials": result,
                   "notes": {text: sorted(names) for text, names in notes.items()}}, file)


def find_signs(material, thing, matrix, decals):
    """Decals for the images that are only at one place, if the object is there."""
    for path, mapping in material.signs:
        to_image = mapping.matrix @ matrix if mapping.kind == "World" else mapping.matrix
        corners = [to_image @ mathutils.Vector(corner) for corner in thing.bound_box]
        low = [min(corner[axis] for corner in corners) for axis in range(3)]
        high = [max(corner[axis] for corner in corners) for axis in range(3)]
        if low[0] >= 1 or low[1] >= 1 or high[0] <= 0 or high[1] <= 0:
            continue
        # One for each object, so that they are thin and do not show on what stands in front.
        middle = mathutils.Matrix.Translation((0.5, 0.5, (low[2] + high[2]) / 2))
        place, turn, scale = (AXES @ matrix @ to_image.inverted_safe() @ middle).decompose()
        depth = (high[2] - low[2]) * abs(scale.z) + 0.04
        decals[path, thing.original.name, tuple(place)] = {
            "transform": transform_of(mathutils.Matrix.LocRotScale(place, turn, None)),
            "decal": {"material": path, "size": rounded((abs(scale.x), abs(scale.y), depth), 4)}}


def bounced_light(scene, places, others):
    """A box of light probes where most things are, because Blender always lets light bounce."""
    # Triangles are where the details are, and a backdrop has few.
    spots, weights = [spot for spot, _ in others], [weight for _, weight in others]
    for part, _, found in places.values():
        middle = mathutils.Vector((part.arrays[0].min(axis=0) + part.arrays[0].max(axis=0)) / 2)
        for _, place in found:
            spots.append(tuple(place @ middle))
            weights.append(math.sqrt(len(part.arrays[3])))
    if not spots:
        return None
    spots, weights = np.array(spots), np.array(weights)
    low, high = np.empty(3), np.empty(3)
    for axis in range(3):
        order = np.argsort(spots[:, axis])
        share = np.cumsum(weights[order]) / weights.sum()
        low[axis] = spots[order[min(np.searchsorted(share, 0.03), len(order) - 1)], axis] - 2
        high[axis] = spots[order[min(np.searchsorted(share, 0.97), len(order) - 1)], axis] + 2
    if scene.camera:
        eye = np.array(AXES @ scene.camera.matrix_world.translation)
        if np.all(np.abs(eye - (low + high) / 2) < (high - low) * 2):
            low, high = np.minimum(low, eye - 1), np.maximum(high, eye + 1)
    size = high - low
    # At most 4096 probes fit.
    spacing = max(1.0, float(np.cbrt(size.prod() / 4000)))
    return {"transform": {"position": rounded((low + high) / 2, 2)},
            "light_probes": {"size": rounded(size, 2), "spacing": round(spacing, 2)}}


def main():
    scene = bpy.context.scene
    used = look_at_materials(bpy.context.evaluated_depsgraph_get())

    # First, because meshes take over where images are, and in a scene of its own.
    converted = convert_materials(used)
    bpy.context.window.scene = scene

    entities = {}
    parts_of, places, decals = {}, collections.OrderedDict(), {}
    for thing, holder, is_copy, matrix in objects_seen(bpy.context.evaluated_depsgraph_get()):
        if thing.type == "LIGHT":
            entities[unique_name("entities", holder.name)] = convert_light(thing, matrix)
            continue
        if any(modifier.type == "ARMATURE" and modifier.object for modifier in holder.modifiers):
            note("bones are left out, and it keeps the pose that it has in the file", holder.name)
        names = materials_of(thing)
        mapped = [converted[name] for name in names]
        # Images can be placed by where something is, and a skewed shape needs a mesh of its own.
        is_own = any(m and m.mapping.kind == "World" for m in mapped) or is_skewed(matrix)
        key = thing.data.as_pointer(), names, tuple(map(tuple, matrix)) if is_own else None
        if key not in parts_of:
            parts_of[key] = read_mesh(thing.data, mapped, matrix, is_skewed(matrix))
        place = AXES @ matrix @ AXES.inverted() if not is_skewed(matrix) else (
            mathutils.Matrix.Identity(4))
        for material, part in parts_of[key]:
            if material.signs:
                find_signs(material, thing, matrix, decals)
            shown = material.path, material.casts_shadows and thing.original.visible_shadow
            group = (part.digest, shown, holder.name if is_copy else None)
            places.setdefault(group, (part, thing.original.name, []))[2].append((holder.name, place))

    files = {}

    def add(name, transform, mesh):
        entity = {"mesh": mesh}
        if transform:
            entity["transform"] = transform
        entities[unique_name("entities", name)] = entity

    for (digest, material, holder), (part, name, found) in places.items():
        if digest not in files:
            path, target = project_file("meshes", unique_name("meshes", name) + ".glb")
            writing.append(writers.submit(write_glb, target, part))
            files[digest] = path
        mesh = {"source": files[digest], "material": material[0]}
        if not material[1]:
            mesh["casts_shadows"] = False
        if holder is None:
            for owner, place in found:
                add(owner, transform_of(place), mesh)
            continue
        for first, copies in split_into_copies([place for _, place in found]):
            transform = transform_of(found[first][1])
            if len(copies) < FEWEST_COPIES:
                base = found[first][1]
                for x, y, z, turn, size in copies:
                    local = (mathutils.Matrix.Translation((x, y, z)) @
                             mathutils.Matrix.Rotation(math.radians(turn), 4, "Y") @
                             mathutils.Matrix.Scale(size, 4))
                    add(name, transform_of(base @ local), mesh)
                continue
            path, target = project_file("copies", unique_name("copies", name) + ".copies.json")
            with open(target, "w") as file:
                json.dump({"copies": [rounded(row, 4) for row in copies]}, file)
            add(name, transform, {**mesh, "copies": path})

    spots = []
    for material in converted.values():
        for owner, rows, path, shown, casts_shadows, middle, triangles in (
                material.surfaces if material else ()):
            place = AXES @ mathutils.Matrix(rows) @ AXES.inverted()
            mesh = {"source": path, "material": shown}
            if not casts_shadows:
                mesh["casts_shadows"] = False
            add(owner, transform_of(place), mesh)
            spots.append((tuple(AXES @ mathutils.Vector(middle)), math.sqrt(triangles)))

    for (_, name, _), decal in decals.items():
        entities[unique_name("entities", f"{name}_decal")] = decal
    if scene.camera:
        place, turn, _ = (AXES @ scene.camera.matrix_world).decompose()
        data, render = scene.camera.data, scene.render
        view = scene.camera.calc_matrix_camera(
            bpy.context.evaluated_depsgraph_get(), x=render.resolution_x, y=render.resolution_y)
        camera = {"fov": round(math.degrees(2 * math.atan(1 / view[1][1])), 3)}
        camera["near"] = round(max(data.clip_start, 0.01), 4)
        camera["far"] = round(max(data.clip_end, 1.0), 2)
        # Blender's pictures are made for one place, and players look at dark and bright ones.
        entities[unique_name("entities", "camera")] = {
            "transform": transform_of(mathutils.Matrix.LocRotScale(place, turn, None)),
            "camera": camera, "auto_exposure": {}}
    entities[unique_name("entities", "world")] = convert_world(scene.world)
    box = bounced_light(scene, places, spots)
    if box:
        entities[unique_name("entities", "bounced_light")] = box

    for job in writing:
        job.result()
    if any("Volume" in node.bl_idname for name in used if name
           for node in nodes_of(bpy.data.materials[name].node_tree)):
        note("fog or smoke is left out, for which Kiln has the component fog", scene.name)
    lines = []
    for text, names in notes.items():
        names = sorted(names)
        more = f", and {len(names) - 4} more" if len(names) > 5 else ""
        lines.append(f"{text}: {', '.join(names[:4] if more else names)}{more}")
    with open(RESULT, "w") as file:
        json.dump({"scene": {"entities": entities}, "notes": lines}, file)


if __name__ == "__main__":
    if bpy.app.version < (4, 2, 0):
        with open(RESULT, "w") as file:
            json.dump({"error": "this needs Blender 4.2 or later, and not " +
                       bpy.app.version_string}, file)
        sys.exit(0)
    name_things()
    if IS_DETAILED:
        show_as_rendered()
    if SHARE:
        help_with_materials(SHARE[0])
    else:
        main()
