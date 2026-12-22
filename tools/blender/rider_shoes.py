"""Step 3: skate shoes grown from the shape of the foot. Built once, mirrored for the other side."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
import bmesh, numpy as np, rig
from rider_body import coords, set_coords
from rider_cloth import ss, cut
from mathutils.bvhtree import BVHTree

def tube(name, pts, r, n=8, flat=1.0, up=None, closed=False):
    """Round or flattened cord along points; `up` gives the surface normal per point for flat laces."""
    v, f = [], []; m = len(pts)
    for i, p in enumerate(pts):
        a, b = pts[max(i - 1, 0)], pts[min(i + 1, m - 1)]; t = (b - a).normalized()
        u = (up[i] if up else Vector((0, 0, 1))); u = (u - t * u.dot(t)).normalized(); s = t.cross(u)
        for k in range(n):
            a = 2 * math.pi * k / n; v.append(p + s * (math.cos(a) * r) + u * (math.sin(a) * r * flat))
    for i in range(m - 1):
        for k in range(n): f.append((i * n + k, i * n + (k + 1) % n, (i + 1) * n + (k + 1) % n, (i + 1) * n + k))
    f.append(tuple(range(n - 1, -1, -1))); f.append(tuple((m - 1) * n + k for k in range(n)))
    me = bpy.data.meshes.new(name); me.from_pydata([tuple(x) for x in v], [], f); me.update()
    bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o)
    for p in me.polygons: p.use_smooth = True
    return o

def spline(P, sub=8):
    P = [Vector(p) for p in P]; o = []
    for i in range(len(P) - 1):
        a, b, c, d = P[max(i - 1, 0)], P[i], P[i + 1], P[min(i + 2, len(P) - 1)]
        for k in range(sub):
            t = k / sub; o.append(.5 * ((2 * b) + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3))
    return o + [P[-1]]

def build(body):
    """Right shoe in foot space: origin under the ankle bone's shoe centre, -y forward, sole at z = 0."""
    C = rig.GAME['foot_r'][0]; org = Vector((C.x, C.y - .032, 0))
    o = copy(body, 'upper'); co = coords(o.data)
    bm = bmesh.new(); bm.from_mesh(o.data); bm.verts.ensure_lookup_table()
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z > .19 or v.co.x > 0], context='VERTS')
    bmesh.ops.holes_fill(bm, edges=[e for e in bm.edges if e.is_boundary], sides=0); bm.to_mesh(o.data); bm.free()
    for i, (vx, it) in enumerate([(.007, 26), (.006, 12), (.004, 5)]):
        o.data.remesh_voxel_size = vx; activate(o); bpy.ops.object.voxel_remesh()
        m = o.modifiers.new('s', 'SMOOTH'); m.factor = .5; m.iterations = it; apply_mods(o)
        co = coords(o.data); n = np.empty(len(co) * 3, np.float32); o.data.vertices.foreach_get('normal', n); n = n.reshape(-1, 3)
        if i < 2: set_coords(o.data, co + n * (.0062 if i == 0 else .0036))
    co = coords(o.data) - np.array(org)
    co[:, 1] = co[:, 1] * 1.03 - .004
    fwd = -co[:, 1]
    co[:, 2] += .021 * (1 - ss(.02, .115, co[:, 2]))                                                     # stands on the sole
    co[:, 2] += .012 * ss(.075, .125, fwd) * ss(.02, .05, co[:, 2])                                      # roomy toe box
    r = np.hypot(co[:, 0], (co[:, 1] - .045) * .8); k = ss(.055, .085, co[:, 2]) * ss(.02, -.02, fwd)      # padded collar stands off
    co[:, 0] *= 1 + .12 * k
    set_coords(o.data, co)
    cut(o, [((0, .030, .096), Vector((0, .30, 1)).normalized(), lambda c: True), ((0, 0, .013), (0, 0, -1), lambda c: True)])
    # Collar: thick padded roll at the opening
    bm = bmesh.new(); bm.from_mesh(o.data); start = max((v for v in bm.verts if v.is_boundary), key=lambda v: v.co.z); loop = [start]; prev = None
    while True:
        nx = [e.other_vert(loop[-1]) for e in loop[-1].link_edges if e.is_boundary]; nx = [v for v in nx if v is not prev]
        if not nx or nx[0] is start: break
        prev = loop[-1]; loop.append(nx[0])
    P = np.array([v.co[:] for v in loop]); bm.free()
    for _ in range(12): P = (np.roll(P, 1, 0) + 2 * P + np.roll(P, -1, 0)) / 4
    P = P[::max(1, len(P) // 56)]; ctr = P.mean(0); roll = [Vector(ctr + (p - ctr) * np.array((.94, .955, 1)) + np.array((0, 0, -.0012))) for p in P]
    m = o.modifiers.new('sol', 'SOLIDIFY'); m.thickness = .004; m.offset = -1; apply_mods(o)
    pad = tube('pad', roll + [roll[0], roll[1]], .0060, 12, .92); activate(o); pad.select_set(True); bpy.ops.object.join(); o = bpy.context.object; o.name = 'shoe_upper'
    # Sole: outline of the upper, a touch wider, with the raised toe bumper
    co = coords(o.data); low = co[co[:, 2] < .034]; c = np.array([(low[:, 0].min() + low[:, 0].max()) / 2, (low[:, 1].min() + low[:, 1].max()) / 2])
    N = 96; ang = np.arange(N) / N * 2 * math.pi; d = np.stack([np.cos(ang), np.sin(ang)], 1); q = low[:, :2] - c
    # radius per direction from narrow wedges, smoothed around
    a = np.arctan2(q[:, 1], q[:, 0]) % (2 * math.pi); R = np.zeros(N); rr = np.hypot(q[:, 0], q[:, 1])
    for i in range(N):
        dd = np.abs((a - ang[i] + math.pi) % (2 * math.pi) - math.pi); w = dd < .07; R[i] = rr[w].max() if w.any() else 0
    for _ in range(4): R = (np.roll(R, 1) + 2 * R + np.roll(R, -1)) / 4
    out = c + d * (R + .0030)[:, None]; nx = np.roll(out, -1, 0) - np.roll(out, 1, 0); nx = np.stack([nx[:, 1], -nx[:, 0]], 1); nx /= np.linalg.norm(nx, axis=1, keepdims=True)
    toe = ss(.085, .130, -out[:, 1]); heel = ss(-.115, -.140, -out[:, 1])
    prof = [(-.0050, .0012), (-.0010, .0002), (.0004, .0030), (.0010, .0120), (.0010, .0230), (.0002, .0262), (-.0020, .0275), (-.0075, .0276)]
    V, F = [], []
    for off, z in prof:
        for i in range(N):
            p = out[i] + nx[i] * off; h = z * .92 * (1 + .34 * toe[i] + .10 * heel[i]) + .0035 * ss(.095, .150, -out[i][1]) * (1 - z / .03)
            V.append((p[0], p[1], h))
    L = len(prof)
    for l in range(L - 1):
        for i in range(N): F.append((l * N + i, l * N + (i + 1) % N, (l + 1) * N + (i + 1) % N, (l + 1) * N + i))
    F.append(tuple(range(N - 1, -1, -1))); F.append(tuple((L - 1) * N + i for i in range(N)))
    me = bpy.data.meshes.new('sole'); me.from_pydata(V, [], F); me.update(); sole = bpy.data.objects.new('shoe_sole', me); bpy.context.scene.collection.objects.link(sole)
    for p in me.polygons: p.use_smooth = len(p.vertices) == 4
    # Tongue and laces follow the instep
    T = BVHTree.FromObject(o, bpy.context.evaluated_depsgraph_get())
    mid = lambda y: (lambda s: (s[:, 0].min() + s[:, 0].max()) / 2 if len(s) else 0)(co[np.abs(co[:, 1] + y) < .006])
    def top(x, y):
        h = T.ray_cast(Vector((x, y, .3)), Vector((0, 0, -1))); return h[0], h[1]
    parts = []
    row = np.linspace(.080, .008, 6); eye = []
    for i, f in enumerate(row):
        cx = mid(f); hw = .0170 + .0045 * i / 5; e = []
        for sg in (-1, 1):
            p, n = top(cx + sg * hw, -f); e.append((p, n))
        eye.append(e)
    def lace(a, b, na, nb, lift):
        P, U = [], []
        for k in range(11):
            t = k / 10; p = a.lerp(b, t); n = na.lerp(nb, t).normalized(); h, hn = top(p.x, p.y); z = max(p.z, h.z) if h else p.z
            P.append(Vector((p.x, p.y, z)) + n * (.0010 + lift * math.sin(math.pi * t))); U.append(n)
        return tube('lace', P, .0036, 8, .42, U)
    for i in range(6):
        (a, na), (b, nb) = eye[i]
        if i == 0: parts.append(lace(a, b, na, nb, .0025))
        if i < 5:
            (c0, nc), (d0, ndd) = eye[i + 1]; parts.append(lace(a, d0, na, ndd, .0030)); parts.append(lace(b, c0, nb, nc, .0048))
    (a, na), (b, nb) = eye[5]; m0 = (a + b) / 2 + Vector((0, 0, .008))
    for sg, e in ((-1, a), (1, b)): # bow and loose ends
        parts.append(tube('lace', spline([e + Vector((0, 0, .002)), m0 + Vector((sg * -.002, 0, 0)), m0 + Vector((sg * .016, -.004, .004)), m0 + Vector((sg * .034, .006, -.010)), m0 + Vector((sg * .030, .014, -.013)), m0 + Vector((sg * .010, .004, -.001)), m0]), .0030, 7, .5))
        parts.append(tube('lace', spline([m0, m0 + Vector((sg * .010, -.014, .001)), m0 + Vector((sg * .027, -.030, -.012)), m0 + Vector((sg * .033, -.040, -.024))]), .0028, 7, .5))
    for x in parts: x.select_set(False)
    activate(parts[0])
    for x in parts: x.select_set(True)
    bpy.ops.object.join(); lace_o = bpy.context.object; lace_o.name = 'shoe_lace'
    # Tongue: padded flap out of the opening
    cx = mid(.0); P = [(cx + .001, -.052, .064), (cx, -.030, .078), (cx, -.006, .096), (cx, .010, .116), (cx, .016, .132)]
    V, F = [], []; S2 = spline(P, 5); nn = len(S2); K = 14
    for i, p in enumerate(S2):
        t = i / (nn - 1); w = .021 + .009 * t - .010 * ss(.86, 1, t); a = S2[max(i - 1, 0)]; b = S2[min(i + 1, nn - 1)]; tg = (b - a).normalized(); up = Vector((1, 0, 0)).cross(tg)
        if up.z < 0 and up.y > 0: up = -up
        th = .0052 * (1 - .55 * ss(.9, 1, t))
        for k in range(K):
            g = 2 * math.pi * k / K; cc, sn = math.cos(g), math.sin(g); V.append(p + Vector((1, 0, 0)) * (abs(cc) ** .6 * math.copysign(1, cc) * w) + up * (sn * th - .30 * w * cc * cc * .45))
    for i in range(nn - 1):
        for k in range(K): F.append((i * K + k, i * K + (k + 1) % K, (i + 1) * K + (k + 1) % K, (i + 1) * K + k))
    F.append(tuple(range(K - 1, -1, -1))); F.append(tuple((nn - 1) * K + k for k in range(K)))
    me = bpy.data.meshes.new('t'); me.from_pydata([tuple(v) for v in V], [], F); me.update(); tg = bpy.data.objects.new('shoe_tongue', me); bpy.context.scene.collection.objects.link(tg)
    for p in me.polygons: p.use_smooth = True
    for x in (tg, lace_o, sole):
        bm = bmesh.new(); bm.from_mesh(x.data); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(x.data); bm.free()
    return [o, sole, tg, lace_o]

if __name__ == '__main__':
    src, dst = sys.argv[-2:]; bpy.ops.wm.open_mainfile(filepath=src); parts = build(bpy.data.objects['body'])
    for x in list(bpy.data.objects):
        if x not in parts: bpy.data.objects.remove(x)
    for p in parts: print(p.name, len(p.data.vertices), [round(v, 3) for v in p.dimensions])
    bpy.ops.wm.save_as_mainfile(filepath=dst)
