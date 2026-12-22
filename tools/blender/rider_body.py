"""Step 1: base body (Blender Studio Human Base Meshes, CC0) -> game proportions and bind pose, with joint weights."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
import rig, numpy as np

def armature(joints, name='rig'):
    a = bpy.data.armatures.new(name); o = bpy.data.objects.new(name, a); bpy.context.scene.collection.objects.link(o)
    activate(o); bpy.ops.object.mode_set(mode='EDIT')
    for n in rig.BODY_BONES:
        b = a.edit_bones.new(n); b.head, b.tail = joints[n]
    for n, p in rig.PARENT.items(): a.edit_bones[n].parent = a.edit_bones[p]
    bpy.ops.object.mode_set(mode='OBJECT')
    return o

def weights_array(o):
    names = [g.name for g in o.vertex_groups]
    W = np.zeros((len(o.data.vertices), len(rig.NAMES)), np.float32)
    ix = [rig.ID.get(n, -1) for n in names]
    for v in o.data.vertices:
        for e in v.groups:
            if ix[e.group] >= 0: W[v.index, ix[e.group]] = e.weight
    s = W.sum(1, keepdims=True); s[s == 0] = 1
    return W / s

def coords(me):
    a = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', a); return a.reshape(-1, 3)
def set_coords(me, a):
    me.vertices.foreach_set('co', a.astype(np.float32).ravel()); me.update()

def basis(d, hint):
    y = d.normalized(); x = (hint - y * hint.dot(y)).normalized(); return Matrix((x, y, x.cross(y))).transposed()

def repose(co, W, src, dst, thick):
    """Linear blend from the measured joints to the game's bind pose; bones may change length and girth."""
    out = np.zeros_like(co); one = np.ones((len(co), 1), np.float32); h = np.hstack([co, one])
    for n in rig.BODY_BONES:
        a0, a1 = src[n]; b0, b1 = dst[n]
        k = (b1 - b0).length / (a1 - a0).length
        if n in ('head', 'neck', 'foot_l', 'foot_r', 'hand_l', 'hand_r', 'pelvis', 'spine', 'chest', 'clav_l', 'clav_r'): k = 1.0
        hint = Vector((0, -1, 0)) if not n.startswith('foot') else Vector((0, 0, 1))
        A, B = basis(a1 - a0, hint), basis(b1 - b0, hint)
        if n in ('pelvis', 'spine', 'chest', 'neck', 'head'): A = B = Matrix.Identity(3)
        t = thick.get(n.split('_')[0], 1.0)
        D = Matrix.Diagonal((t, k, t)) if not n in ('pelvis', 'spine', 'chest', 'neck', 'head') else Matrix.Diagonal((t, t, 1.0))
        M = B @ D @ A.transposed()
        T = Matrix.Translation(b0) @ M.to_4x4() @ Matrix.Translation(-a0)
        out += W[:, rig.ID[n], None] * (h @ np.array(T, np.float32).T)[:, :3]
    return out

def build(bundle, out, kind='male', thick=None, level=2):
    reset(); n = f'GEO-body_{kind}_realistic'
    o = append(bundle, [n, n + '.eye.L', n + '.eye.R']); body = o[n]
    x0 = body.location.x
    eyes = [o[n + '.eye.L'], o[n + '.eye.R']]
    for e in eyes:
        mw = e.matrix_world.copy(); e.parent = None; e.matrix_world = mw; e.location.x -= x0; bpy.context.view_layer.update(); apply_xform(e)
    body.location = (0, 0, 0); body.animation_data_clear(); bpy.context.view_layer.update()
    src = rig.base(kind); arm = armature(src)
    activate(body, True); arm.select_set(True); bpy.context.view_layer.objects.active = arm
    bpy.ops.object.parent_set(type='ARMATURE_AUTO')
    mod = [m for m in body.modifiers if m.type == 'ARMATURE'][0]; body.modifiers.remove(mod); body.parent = None
    body.modifiers[0].levels = level
    apply_mods(body)
    W = weights_array(body); print('unweighted', int((W.sum(1) < .5).sum()), 'verts', len(W))
    t = {'uarm': .93, 'farm': .93, 'chest': .955, 'spine': .95, 'pelvis': .96, 'thigh': .95, 'shin': .96, 'clav': 1.0}
    t.update(thick or {})
    set_coords(body.data, repose(coords(body.data), W, src, rig.GAME, t))
    for e in eyes:
        We = np.zeros((len(e.data.vertices), 22), np.float32); We[:, rig.ID['head']] = 1
        set_coords(e.data, repose(coords(e.data), We, src, rig.GAME, t))
    for p in body.data.polygons: p.use_smooth = True
    body.name = 'body'; eyes[0].name = 'eye_l'; eyes[1].name = 'eye_r'
    bpy.data.objects.remove(arm)
    bpy.ops.wm.save_as_mainfile(filepath=out)
    return body, eyes

if __name__ == '__main__':
    # level 2 for draping, 0 as the light mesh, 3 as the source of the finest relief
    for lv, n in ((2, 'body'), (0, 'body0'), (3, 'body3')): build(sys.argv[-2], os.path.join(sys.argv[-1], n + '.blend'), level=lv)
