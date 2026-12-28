# Makes small .blend files with one of everything that `kiln import` has to get right:
#   blender -b --factory-startup --python scene.py -- <folder>
import math
import os
import sys

import bpy

folder = sys.argv[sys.argv.index("--") + 1]
for thing in list(bpy.data.objects):
    bpy.data.objects.remove(thing)
scene = bpy.context.scene


def image(name, color, size=8):
    result = bpy.data.images.new(name, size, size)
    result.pixels[:] = list(color) * (size * size)
    # One corner is dark, to tell which way up it is and that it is not one color.
    result.pixels[0:4] = (0, 0, 0, 1)
    result.filepath_raw = os.path.join(folder, name + ".png")
    result.file_format = "PNG"
    result.save()
    return result


def material(name):
    result = bpy.data.materials.new(name)
    result.use_nodes = True
    tree = result.node_tree
    return result, tree, next(n for n in tree.nodes if n.type == "BSDF_PRINCIPLED")


def textured(tree, picture, scale):
    node = tree.nodes.new("ShaderNodeTexImage")
    node.image = picture
    mapping = tree.nodes.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (scale, scale, scale)
    place = tree.nodes.new("ShaderNodeTexCoord")
    tree.links.new(place.outputs["UV"], mapping.inputs["Vector"])
    tree.links.new(mapping.outputs["Vector"], node.inputs["Vector"])
    return node


# An image that can be copied as it is, twice across the mesh.
wood, tree, surface = material("Wood")
picture = image("planks", (0.5, 0.25, 0.125, 1))
tree.links.new(textured(tree, picture, 2).outputs["Color"], surface.inputs["Base Color"])
surface.inputs["Roughness"].default_value = 0.7
surface.inputs["Metallic"].default_value = 0

# One that has to be baked, because its colors are the other way around.
paint, tree, surface = material("Paint")
change = tree.nodes.new("ShaderNodeInvert")
tree.links.new(textured(tree, picture, 1).outputs["Color"], change.inputs["Color"])
tree.links.new(change.outputs["Color"], surface.inputs["Base Color"])
surface.inputs["Metallic"].default_value = 1

# A sign at one place of a wall, which an empty marks.
wall_paint, tree, surface = material("Wall")
marker = bpy.data.objects.new("marker", None)
marker.location, marker.rotation_euler = (1, 4, 2), (math.radians(90), 0, 0)
scene.collection.objects.link(marker)
stone = textured(tree, image("stone", (0.5, 0.5, 0.5, 1)), 1)
sign = tree.nodes.new("ShaderNodeTexImage")
sign.image, sign.extension = image("sign", (1, 0, 0, 1)), "CLIP"
place = tree.nodes.new("ShaderNodeTexCoord")
place.object = marker
tree.links.new(place.outputs["Object"], sign.inputs["Vector"])
mix = tree.nodes.new("ShaderNodeMix")
mix.data_type = "RGBA"
tree.links.new(sign.outputs["Alpha"], mix.inputs["Factor"])
colors = [socket for socket in mix.inputs if socket.type == "RGBA"]
tree.links.new(stone.outputs["Color"], colors[0])
tree.links.new(sign.outputs["Color"], colors[1])
tree.links.new(next(s for s in mix.outputs if s.type == "RGBA"), surface.inputs["Base Color"])

bpy.context.view_layer.update()
# Blender's Y is away from the viewer, and its Z is up.
bpy.ops.mesh.primitive_cube_add(size=1, location=(1, 2, 3), rotation=(0, 0, math.radians(30)))
crate = bpy.context.object
crate.name, crate.scale = "Crate", (1, 2, 3)
crate.data.materials.append(wood)
crate.data.materials.append(paint)
crate.data.polygons[0].material_index = 1

bpy.ops.mesh.primitive_plane_add(size=6, location=(0, 4, 2), rotation=(math.radians(90), 0, 0))
bpy.context.object.name = "Wall"
bpy.context.object.data.materials.append(wall_paint)

# A stone at each of the four corners of a square.
bpy.ops.mesh.primitive_plane_add(size=4, location=(0, 0, 0))
ring = bpy.context.object
ring.name, ring.instance_type, ring.show_instancer_for_render = "Ring", "VERTS", False
ring.show_instancer_for_viewport = False
bpy.ops.mesh.primitive_ico_sphere_add(radius=0.2)
pebble = bpy.context.object
pebble.name, pebble.parent = "Pebble", ring

bpy.ops.object.light_add(type="POINT", location=(0, 0, 5))
bpy.context.object.name = "Lamp"
bpy.context.object.data.energy = 400 * math.pi
bpy.ops.object.camera_add(location=(0, -10, 2), rotation=(math.radians(90), 0, 0))
scene.camera = bpy.context.object

# A sky that is turned.
clouds = bpy.data.images.new("clouds", 8, 4, float_buffer=True)
clouds.filepath_raw, clouds.file_format = os.path.join(folder, "clouds.hdr"), "HDR"
clouds.save()
world = scene.world = bpy.data.worlds.new("World")
world.use_nodes = True
tree = world.node_tree
sky = tree.nodes.new("ShaderNodeTexEnvironment")
sky.image = bpy.data.images.load(clouds.filepath_raw)
mapping = tree.nodes.new("ShaderNodeMapping")
mapping.inputs["Rotation"].default_value = (0, 0, math.radians(30))
place = tree.nodes.new("ShaderNodeTexCoord")
tree.links.new(place.outputs["Generated"], mapping.inputs["Vector"])
tree.links.new(mapping.outputs["Vector"], sky.inputs["Vector"])
background = next(n for n in tree.nodes if n.type == "BACKGROUND")
tree.links.new(sky.outputs["Color"], background.inputs["Color"])
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(folder, "room.blend"))

# Two panels with the same material. How red it is was painted on each, and green follows its own
# coordinates. One is mirrored.
for thing in list(bpy.data.objects):
    bpy.data.objects.remove(thing)
plaster, tree, surface = material("Plaster")
red = tree.nodes.new("ShaderNodeVertexColor")
red.layer_name = "Paint"
place = tree.nodes.new("ShaderNodeTexCoord")
split = tree.nodes.new("ShaderNodeSeparateXYZ")
tree.links.new(place.outputs["Object"], split.inputs["Vector"])
green = tree.nodes.new("ShaderNodeMath")
green.inputs[1].default_value = 0.5
tree.links.new(split.outputs["X"], green.inputs[0])
split = tree.nodes.new("ShaderNodeSeparateColor")
tree.links.new(red.outputs["Color"], split.inputs[0])
join = tree.nodes.new("ShaderNodeCombineColor")
tree.links.new(split.outputs[0], join.inputs[0])
tree.links.new(green.outputs[0], join.inputs[1])
tree.links.new(join.outputs[0], surface.inputs["Base Color"])
for name, x, width, color in (("Left", -2, 2, 1), ("Right", 2, -1, 0.25)):
    bpy.ops.mesh.primitive_plane_add(size=1, location=(x, 0, 0))
    panel = bpy.context.object
    panel.name, panel.scale = name, (width, 1, 1)
    layer = panel.data.color_attributes.new(name="Paint", type="FLOAT_COLOR", domain="POINT")
    for corner in layer.data:
        corner.color = (color, 0, 0, 1)
    panel.data.materials.append(plaster)
    # Simpler in Blender's window than in its pictures.
    cuts = panel.modifiers.new("Cuts", "SUBSURF")
    cuts.subdivision_type, cuts.levels, cuts.render_levels = "SIMPLE", 0, 1
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(folder, "panels.blend"))
