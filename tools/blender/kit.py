"""Shared helpers for the asset scripts (run with Blender's Python module, see README.md here)."""
import bpy, math, sys, os
from mathutils import Vector, Matrix

def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)

def append(path, names):
    with bpy.data.libraries.load(path, link=False) as (src, dst):
        dst.objects = [n for n in src.objects if n in names]
    out = {}
    for o in dst.objects:
        if o is not None:
            bpy.context.scene.collection.objects.link(o)
            out[o.name.split('.00')[0]] = o
    return out

def activate(o, only=True):
    bpy.context.view_layer.update()
    if only:
        for x in bpy.context.view_layer.objects:
            if x is not None: x.select_set(False)
    o.select_set(True)
    bpy.context.view_layer.objects.active = o

def apply_mods(o):
    """Replace the mesh by its evaluated version."""
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
    o.modifiers.clear()
    o.data = me
    return o

def apply_xform(o):
    o.data.transform(o.matrix_world)
    o.matrix_world = Matrix()

def copy(o, name):
    c = o.copy(); c.data = o.data.copy(); c.name = name
    bpy.context.scene.collection.objects.link(c)
    return c

def material(name, color=(0.8, 0.8, 0.8), rough=0.6, metal=0.0):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes.get('Principled BSDF')
    if b is None:
        m.node_tree.nodes.clear()
        b = m.node_tree.nodes.new('ShaderNodeBsdfPrincipled')
        out = m.node_tree.nodes.new('ShaderNodeOutputMaterial')
        m.node_tree.links.new(b.outputs[0], out.inputs[0])
    b.inputs['Base Color'].default_value = (*color, 1)
    b.inputs['Roughness'].default_value = rough
    b.inputs['Metallic'].default_value = metal
    return m

def set_material(o, m):
    o.data.materials.clear(); o.data.materials.append(m)

def studio(samples=24):
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    sc.cycles.device = 'CPU'
    sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.cycles.max_bounces = 3
    sc.view_settings.view_transform = 'AgX'
    w = sc.world or bpy.data.worlds.new('w'); sc.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes.get('Background')
    if bg is None:
        bg = w.node_tree.nodes.new('ShaderNodeBackground'); out = w.node_tree.nodes.new('ShaderNodeOutputWorld')
        w.node_tree.links.new(bg.outputs[0], out.inputs[0])
    bg.inputs[0].default_value = (0.62, 0.70, 0.80, 1); bg.inputs[1].default_value = 0.65
    if 'sun' not in bpy.data.objects:
        l = bpy.data.lights.new('sun', 'SUN'); l.energy = 3.4; l.angle = 0.05; l.color = (1.0, 0.94, 0.86)
        o = bpy.data.objects.new('sun', l); sc.collection.objects.link(o)
        o.rotation_euler = (math.radians(48), 0, math.radians(38))

def shoot(path, eye, at, fov=30, size=(480, 640)):
    sc = bpy.context.scene
    cam = bpy.data.objects.get('cam')
    if cam is None:
        cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam)
    cam.data.angle = math.radians(fov); cam.data.clip_start = 0.01
    cam.location = eye
    cam.rotation_euler = (Vector(at) - Vector(eye)).to_track_quat('-Z', 'Y').to_euler()
    sc.camera = cam
    sc.render.resolution_x, sc.render.resolution_y = size
    sc.render.image_settings.file_format = 'JPEG'
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)

def sheet(paths, out, cols):
    from PIL import Image
    im = [Image.open(p) for p in paths]; w, h = im[0].size; r = (len(im) + cols - 1) // cols
    o = Image.new('RGB', (w * cols, h * r))
    for i, m in enumerate(im): o.paste(m, (i % cols * w, i // cols * h))
    o.save(out, quality=90)
