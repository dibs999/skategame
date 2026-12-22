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

def ss(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def relax_hands(co, W):
    """The base mesh spreads its fingers flat: bend them the way a hanging hand does, each a little more towards the little finger, and lay the thumb alongside."""
    out = co.copy()
    for s, sg in (('l', 1.), ('r', -1.)):
        m = W[:, rig.ID['hand_' + s]] > .35; a, b = (np.array(v) for v in rig.GAME['hand_' + s]); ax = (b - a) / np.linalg.norm(b - a); n = np.array((-.7 * sg, .13, -.7)); n -= ax * (n @ ax); n /= np.linalg.norm(n); w = np.cross(ax, n) * -sg; w = w * np.sign(w[1]); q = co[m] - a; t, y, z = q @ ax, q @ w, q @ n
        # thumb first: base, direction, distance beside it
        d1 = (t - .035) * .744 - (y + .055) * .668; d2 = (t - .035) * .668 + (y + .055) * .744; th = ss(-.004, .034, d1) * (1 - ss(.013, .027, d2)); f = .62 * th; dy = y + .055; y2 = -.055 + dy * np.cos(f); z2 = z - dy * np.sin(f); g = .26 * th; t2 = .035 + (t - .035) * np.cos(g) - (y2 + .055) * np.sin(g); y2 = -.055 + (y2 + .055) * np.cos(g) + (t - .035) * np.sin(g)
        # fingers: knuckle, tip, bend and how far the tip moves in
        K = np.array([(.086, -.060, .164, -.069, .75, .012), (.090, -.034, .180, -.036, .95, .002), (.086, -.008, .171, -.005, 1.12, -.008), (.076, .016, .145, .037, 1.25, -.020)]); u = (t[:, None] - K[:, 0]) / (K[:, 2] - K[:, 0]); line = K[:, 1] + (K[:, 3] - K[:, 1]) * np.clip(u, 0, 1); dist = np.abs(y[:, None] - line); near = np.argmin(dist, 1); soft_ = np.exp(-(dist / .013) ** 2) + 1e-9; soft_ /= soft_.sum(1, keepdims=True); hard = np.eye(4)[near]; h = ss(.100, .112, t)[:, None]; P = soft_ * (1 - h) + hard * h
        bend = P @ K[:, 4] * .86; L = P @ (K[:, 2] - K[:, 0]); t0 = P @ K[:, 0]; inn = P @ K[:, 5]; cx, cz, fw = np.zeros(len(t)), np.zeros(len(t)), np.zeros(len(t)); steps = 48; e = np.clip(t - (t0 - .012), 0, None)
        ang = lambda p: bend * (.42 * ss(-.012, .014, p) + .62 * ss(.40 * L - .011, .40 * L + .011, p) + .34 * ss(.70 * L - .009, .70 * L + .009, p))
        for i in range(steps): A_ = ang(-.012 + e * (i + .5) / steps); cx += np.cos(A_) * e / steps; cz += np.sin(A_) * e / steps
        fw = ang(-.012 + e); zc = z + .008; tf = np.where(e > 0, t0 - .012 + cx - zc * np.sin(fw), t); zf = np.where(e > 0, -.008 + cz + zc * np.cos(fw), z); yf = y + inn * np.clip((t - t0) / L, 0, 1); fing = 1 - np.clip(th * 4, 0, 1)
        T, Y, Z = tf * fing + t2 * (1 - fing), yf * fing + y2 * (1 - fing), zf * fing + z2 * (1 - fing); out[m] = a + np.outer(T, ax) + np.outer(Y, w) + np.outer(Z, n)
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
    set_coords(body.data, relax_hands(repose(coords(body.data), W, src, rig.GAME, t), W))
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
