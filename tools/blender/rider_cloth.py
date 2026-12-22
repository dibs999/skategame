"""Step 2: hoodie and jeans. Patterns are cut from the inflated body, given extra length and draped with cloth simulation."""
import sys, os, time; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
import bmesh, numpy as np, rig
from rider_body import coords, set_coords, weights_array
from mathutils.kdtree import KDTree

def seg(p, a, b):
    """Parameter along and distance to a bone, vectorised."""
    a, b = np.array(a), np.array(b); d = b - a; L = np.linalg.norm(d); d = d / L
    t = (p - a) @ d; q = p - a - np.outer(np.clip(t, 0, L), d)
    return t, np.linalg.norm(q, axis=1), L

def shell(body, keep, inflate, voxel, smooth):
    """Closed, evenly meshed surface around part of the body. keep(co, W) -> bool mask, inflate(co) -> metres"""
    o = copy(body, 'shell'); co = coords(o.data); W = weights_array(o); k = keep(co, W)
    bm = bmesh.new(); bm.from_mesh(o.data); bm.verts.ensure_lookup_table()
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not k[v.index]], context='VERTS')
    bmesh.ops.holes_fill(bm, edges=[e for e in bm.edges if e.is_boundary], sides=0)
    bm.to_mesh(o.data); bm.free()
    for phase in range(3):
        o.data.remesh_voxel_size = voxel if phase == 2 else voxel * 1.5
        activate(o); bpy.ops.object.voxel_remesh()
        m = o.modifiers.new('s', 'SMOOTH'); m.factor = .5; m.iterations = smooth if phase < 2 else 6; apply_mods(o)
        co = coords(o.data); n = np.empty(len(co) * 3, np.float32); o.data.vertices.foreach_get('normal', n); n = n.reshape(-1, 3)
        if phase < 2: set_coords(o.data, co + n * (inflate(co) * .5)[:, None])
    return o

def cut(o, planes):
    """planes: (point, normal, limiter) ; removes the side the normal points to where limiter(co) is true."""
    bm = bmesh.new(); bm.from_mesh(o.data)
    for p, n, lim in planes:
        geom = [f for f in bm.faces if lim(f.calc_center_median())]
        ed = {e for f in geom for e in f.edges}; ve = {v for f in geom for v in f.verts}
        bmesh.ops.bisect_plane(bm, geom=list(geom) + list(ed) + list(ve), plane_co=p, plane_no=n, clear_outer=False)
        dead = [f for f in bm.faces if lim(f.calc_center_median()) and (f.calc_center_median() - Vector(p)).dot(Vector(n)) > 1e-5]
        bmesh.ops.delete(bm, geom=dead, context='FACES')
    # keep the biggest piece only
    bm.verts.ensure_lookup_table(); seen = set(); best = []
    for v in bm.verts:
        if v in seen: continue
        st, comp = [v], []; seen.add(v)
        while st:
            x = st.pop(); comp.append(x)
            for e in x.link_edges:
                y = e.other_vert(x)
                if y not in seen: seen.add(y); st.append(y)
        if len(comp) > len(best): best = comp
    b = set(best); bmesh.ops.delete(bm, geom=[v for v in bm.verts if v not in b], context='VERTS')
    # Calm, round openings
    for _ in range(14):
        new = {}
        for v in bm.verts:
            if v.is_boundary:
                nb = [e.other_vert(v) for e in v.link_edges if e.is_boundary]
                if len(nb) == 2: new[v] = v.co * .5 + (nb[0].co + nb[1].co) * .25
        for v, c in new.items(): v.co = c
    bm.to_mesh(o.data); bm.free()

def pull(o, f):
    co = coords(o.data); set_coords(o.data, f(co))

def collider(o, thick, fric=8):
    m = o.modifiers.new('col', 'COLLISION'); c = o.collision
    c.thickness_outer = thick; c.thickness_inner = 0.02; c.cloth_friction = fric; c.use_culling = True

def drape(o, pin, rest, frames, mass, tension, bend, shear=None, quality=9, dist=0.004, selfc=True, damping=1.0, push=None):
    """pin: weights 0..1, rest: coordinates of the uncompressed pattern"""
    vg = o.vertex_groups.new(name='pin')
    for i, w in enumerate(pin):
        if w > 0: vg.add([i], float(w), 'REPLACE')
    o.shape_key_add(name='Basis'); k = o.shape_key_add(name='rest')
    k.data.foreach_set('co', rest.astype(np.float32).ravel()); k.value = 0
    m = o.modifiers.new('cloth', 'CLOTH'); s = m.settings; c = m.collision_settings
    s.quality = quality; s.mass = mass; s.time_scale = 1.0; s.air_damping = damping
    s.tension_stiffness = s.compression_stiffness = tension; s.shear_stiffness = shear or tension * .5; s.bending_stiffness = bend
    s.tension_damping = s.compression_damping = 8; s.shear_damping = 5; s.bending_damping = .8
    s.vertex_group_mass = 'pin'; s.pin_stiffness = 1.0; s.rest_shape_key = k
    c.collision_quality = 4; c.distance_min = dist; c.use_self_collision = selfc; c.self_distance_min = 0.004; c.self_friction = 5
    m.point_cache.frame_start = 1; m.point_cache.frame_end = frames
    sc = bpy.context.scene; sc.frame_start = 1; sc.frame_end = frames; sc.gravity = (0, 0, -9.81); t = time.time()
    for f in range(1, frames + 1):
        if push: sc.gravity = push if f < 26 else (0, 0, -9.81)
        sc.frame_set(f)
    dg = bpy.context.evaluated_depsgraph_get(); ev = o.evaluated_get(dg); a = np.empty(len(o.data.vertices) * 3, np.float32); ev.data.vertices.foreach_get('co', a)
    o.modifiers.remove(m); o.shape_key_clear(); set_coords(o.data, a.reshape(-1, 3)); o.vertex_groups.clear()
    print(f'{o.name}: {len(o.data.vertices)} verts, {frames} frames, {time.time()-t:.0f} s')

def bump(x, c, w): return np.exp(-((x - c) / w) ** 2)
def ss(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)

H = rig.PELVIS_H

def hoodie(body, voxel=.0145, frames=64):
    A = rig.GAME; ID = rig.ID
    def keep(co, W):
        k = (co[:, 2] > H - .26) & (W[:, ID['head']] < .5) & (co[:, 2] < H + .56)
        for s in 'lr':
            t, _, L = seg(co, A['farm_' + s][0], A['farm_' + s][1]); arm = W[:, ID['farm_' + s]] + W[:, ID['hand_' + s]] > .4
            k &= ~(arm & (t > L + .05))
        return k
    def infl(co):
        x = np.full(len(co), .027) + .022 * np.exp(-((co[:, 2] - H - .10) / .13) ** 2) * (np.abs(co[:, 0]) < .24)
        for s in 'lr':
            t, d, L = seg(co, A['uarm_' + s][0], A['uarm_' + s][1]); t2, d2, L2 = seg(co, A['farm_' + s][0], A['farm_' + s][1])
            x = np.where((d < .10) & (np.abs(co[:, 0]) > .24), .030, x); x = np.where((d2 < .10) & (t2 > 0), .034, x)
        x += .012 * ss(H + .22, H + .02, co[:, 2]) * (np.abs(co[:, 0]) < .24)
        return x
    o = shell(body, keep, infl, voxel, 14); o.name = 'hoodie'
    hem = H - .125; pl = [((0, 0, hem), (0, 0, -1), lambda c: True),
                          ((0, .035, H + .520), Vector((0, -.46, 1)).normalized(), lambda c: abs(c.x) < .20 and c.z > H + .38)]
    for s in 'lr':
        a, b = A['farm_' + s]; d = (b - a).normalized(); sg = 1 if s == 'l' else -1
        pl.append((b + d * .012, d, (lambda sg: lambda c: c.x * sg > .42)(sg)))
    cut(o, pl)
    co = coords(o.data); n = len(co)
    # Waistband and cuffs sit tight, everything between them billows
    pin = np.zeros(n)
    def shape(p):
        p = p.copy(); torso = np.abs(p[:, 0]) < .27
        k = ss(hem + .075, hem + .045, p[:, 2]) * torso
        r = np.hypot(p[:, 0] / .192, (p[:, 1] + .002) / .148); tgt = np.clip(1.0 / np.maximum(r, .01), .7, 1.3)
        q = 1 + (tgt - 1) * k; p[:, 0] *= q; p[:, 1] = -.002 + (p[:, 1] + .002) * q
        # Collar: closes in around the neck
        nn = np.array(Vector((0, -.46, 1)).normalized()); hn = (p - np.array((0, .035, H + .520))) @ nn
        q = p[:, :2] - np.array((0, .010)); r = np.hypot(q[:, 0] / .092, q[:, 1] / .098)
        k = ss(-.075, -.004, hn) * (np.abs(p[:, 0]) < .23) * (p[:, 2] > H + .36); f = 1 + (np.clip(1.0 / np.maximum(r, .2), .4, 1.2) - 1) * k
        p[:, 0] = q[:, 0] * f; p[:, 1] = .010 + q[:, 1] * f
        for s in 'lr':
            a, b = A['farm_' + s]; t, d, L = seg(p, a, b); m = (np.abs(p[:, 0]) > .30) & (p[:, 0] * (1 if s == 'l' else -1) > 0)
            ax = np.array(a) + np.outer(t, np.array((b - a).normalized())); rad = p - ax; rr = np.linalg.norm(rad, axis=1)
            k = ss(L - .062, L - .040, t) * m; want = .0335 / np.maximum(rr, .005); f = 1 + (np.clip(want, .4, 1.3) - 1) * k
            p[m] = (ax + rad * f[:, None])[m]
        return p
    neck_n = np.array(Vector((0, -.46, 1)).normalized()); hn = (co - np.array((0, .035, H + .520))) @ neck_n   # measured before the collar closes in
    set_coords(o.data, shape(co)); co = coords(o.data)
    pin = np.maximum(pin, ss(hem + .062, hem + .048, co[:, 2]) * (np.abs(co[:, 0]) < .27))
    pin = np.maximum(pin, ss(-.030, -.010, hn) * (np.abs(co[:, 0]) < .16) * (co[:, 2] > H + .40))
    rest = co.copy()
    rest[:, 2] = np.where(np.abs(co[:, 0]) < .25, (co[:, 2] - H - .40) * 1.12 + H + .40, rest[:, 2])
    rest[:, 0] *= np.where(np.abs(co[:, 0]) < .25, 1.05, 1.0)
    for s in 'lr':
        a, b = A['farm_' + s]; u = A['uarm_' + s][0]; t, d, L = seg(co, a, b); tt, dd, LL = seg(co, u, a)
        sg = 1 if s == 'l' else -1; m = (co[:, 0] * sg > .22); ax = np.array((b - a).normalized())
        along = (co - np.array(u)) @ ax; ext = np.where(m, np.clip(along - .04, 0, None) * .33, 0)
        pin = np.maximum(pin, ss(L - .046, L - .030, t) * (co[:, 0] * sg > .30))
        rest += np.outer(ext, ax)
    drape(o, pin, rest, frames, mass=.35, tension=15, bend=.7)
    return o

def jeans(body, voxel=.0145, frames=60):
    A = rig.GAME; ID = rig.ID
    def keep(co, W): return (co[:, 2] < H + .09) & (co[:, 2] > .035) & (np.abs(co[:, 0]) < .30) & (W[:, [ID['farm_l'], ID['farm_r'], ID['hand_l'], ID['hand_r']]].sum(1) < .3)
    def infl(co):
        z = co[:, 2]
        return .010 + .012 * ss(H - .10, H - .25, z) + .016 * ss(.60, .30, z) + .006 * ss(.25, .10, z)
    o = shell(body, keep, infl, voxel, 10); o.name = 'jeans'
    cut(o, [((0, 0, H + .045), (0, 0, 1), lambda c: True), ((0, 0, .070), (0, 0, -1), lambda c: True)])
    def shape(p):
        p = p.copy()
        for s, sg in (('l', 1), ('r', -1)):
            m = (p[:, 0] * sg > 0); a = np.array(A['shin_' + s][0]); b = np.array(A['shin_' + s][1])
            t = np.clip((a[2] - p[:, 2]) / (a[2] - b[2]), -.5, 1.2); ax = a + np.outer(t, b - a); ax[:, 1] += -.012 * ss(.5, 1, t)
            r = p[:, :2] - ax[:, :2]; rr = np.linalg.norm(r, axis=1); want = .086 + .010 * ss(.55, 1.05, t); k = ss(-.05, .30, t)
            f = 1 + (np.clip(want / np.maximum(rr, .01), .6, 2.4) - 1) * k * .85; e = r * f[:, None]; e[:, 1] *= 1 + .12 * ss(.7, 1.05, t)
            p[m, :2] = (ax[:, :2] + e)[m]
            p[m, 0] = np.where(p[m, 0] * sg < .006, .006 * sg, p[m, 0])
        return p
    set_coords(o.data, shape(coords(o.data))); co = coords(o.data)
    pin = ss(H - .005, H + .015, co[:, 2]); rest = co.copy()
    z0 = H - .16; rest[:, 2] = np.where(co[:, 2] < z0, z0 + (co[:, 2] - z0) * 1.15, co[:, 2])
    rest[:, 2] = np.where(co[:, 2] < .42, rest[:, 2] - (.42 - co[:, 2]) * .16, rest[:, 2])
    drape(o, pin, rest, frames, mass=.6, tension=26, bend=2.0, dist=.004)
    return o

def hood(body, voxel=.013, frames=70):
    """Cut upright around the head, then gravity throws it back."""
    ID = rig.ID
    def keep(co, W): return (co[:, 2] > H + .44) & (np.abs(co[:, 0]) < .13)
    o = shell(body, keep, lambda co: .036 + .040 * ss(H + .60, H + .75, co[:, 2]), voxel, 22); o.name = 'hood'
    cut(o, [((0, .012, H + .492), Vector((0, .40, -1)).normalized(), lambda c: True), ((0, -.098, H + .50), Vector((0, -1, .34)).normalized(), lambda c: True)])
    co = coords(o.data); n = np.array(Vector((0, -.40, 1)).normalized()); h = (co - np.array((0, .012, H + .492))) @ n
    c = np.array((0, .012)); q = co[:, :2] - c; r = np.hypot(q[:, 0] / .090, q[:, 1] / .096); k = ss(.06, .0, h)
    co[:, :2] = c + q * (1 + (np.clip(1 / np.maximum(r, .2), .5, 1.3) - 1) * k)[:, None]; set_coords(o.data, co)
    pin = ss(.020, .008, h); rest = co.copy()
    bpy.context.scene.gravity = (0, 0, -9.81)
    drape(o, pin, rest, frames, mass=.4, tension=15, bend=1.6, dist=.005, push=(0, 14, -7))
    return o

def shoe_proxy():
    out = []
    for s in 'lr':
        c = rig.GAME['foot_' + s][0]
        bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=16, location=(c.x, c.y - .032, .036)); o = bpy.context.object
        o.scale = (.046, .145, .044); bpy.context.view_layer.update(); apply_xform(o); o.name = 'shoe_' + s
        co = coords(o.data); co[:, 2] += .022 * ss(c.y - .06, c.y + .03, co[:, 1]) * (co[:, 2] > .04); set_coords(o.data, co); out.append(o)
    return out

if __name__ == '__main__':
    src, dst, what = sys.argv[-3:]
    bpy.ops.wm.open_mainfile(filepath=src); body = bpy.data.objects['body']
    low = copy(body, 'collide'); m = low.modifiers.new('d', 'DECIMATE'); m.ratio = .05; apply_mods(low); tmp = [low]
    if what == 'jeans':
        bm = bmesh.new(); bm.from_mesh(low.data); bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < .075], context='VERTS'); bm.to_mesh(low.data); bm.free()
        tmp += shoe_proxy()
    if what == 'hood': # collides with the finished hoodie, the head must not hold it
        co = coords(low.data); co[:, 2] = np.minimum(co[:, 2], H + .54); set_coords(low.data, co)
        with bpy.data.libraries.load(os.path.join(os.path.dirname(dst), 'hoodie.blend')) as (a, b): b.objects = ['hoodie']
        x = b.objects[0]; bpy.context.scene.collection.objects.link(x); m = x.modifiers.new('d', 'DECIMATE'); m.ratio = .06; apply_mods(x); x.name = 'under'; tmp.append(x)
    for c in tmp: collider(c, .004)
    o = {'jeans': jeans, 'hoodie': hoodie, 'hood': hood}[what](body)
    # Smooth subdivision turns the coarse drape into round folds
    m = o.modifiers.new('s', 'SMOOTH'); m.factor = .4; m.iterations = 2
    m = o.modifiers.new('u', 'SUBSURF'); m.levels = 2; apply_mods(o)
    for p in o.data.polygons: p.use_smooth = True
    for x in list(bpy.data.objects):
        if x is not o: bpy.data.objects.remove(x)
    bpy.ops.wm.save_as_mainfile(filepath=dst)
