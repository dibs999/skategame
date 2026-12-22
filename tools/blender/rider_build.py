"""Step 5: light meshes, texture baking and painting for every part of the rider.
usage: rider_build.py <workdir> <part> <texture size>    -> <workdir>/out/<part>.npz and <part>_{c,n,o}.jpg"""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
import bmesh, numpy as np, rig, time
from bake import *
from rider_body import coords, set_coords, weights_array
from rider_cloth import seg
from rider_shoes import tube, spline
from mathutils.kdtree import KDTree
from mathutils.bvhtree import BVHTree
from PIL import Image, ImageDraw, ImageFont
H = rig.PELVIS_H; HD = np.array(rig.GAME['head'][0]); ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
G = lambda P: np.stack([-P[..., 1], P[..., 2] - H, -P[..., 0]], -1)          # Blender -> game

def load(path, names=None):
    with bpy.data.libraries.load(path) as (a, b): want = [n for n in a.objects if names is None or n in names]; b.objects = list(want)
    r = {}
    for n, o in zip(want, b.objects):      # Blender may rename, the file's own name counts
        if o is not None and o.type == 'MESH': bpy.context.scene.collection.objects.link(o); r[n] = o
    return r

def tag(o, v):
    a = o.data.attributes.get('part') or o.data.attributes.new('part', 'FLOAT', 'POINT'); a.data.foreach_set('value', np.full(len(o.data.vertices), v, np.float32)); return o
def tags(o):
    a = np.empty(len(o.data.vertices), np.float32); o.data.attributes['part'].data.foreach_get('value', a); return a.reshape(-1, 1)

def join(objs, name):
    activate(objs[0])
    for x in objs: x.select_set(True)
    bpy.ops.object.join(); o = bpy.context.object; o.name = name; return o

def triangulate(o):
    bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.triangulate(bm, faces=bm.faces); bm.to_mesh(o.data); bm.free()
def tris(o): o.data.calc_loop_triangles(); return len(o.data.loop_triangles)
def decimate(o, target):
    n = tris(o)
    if n > target: m = o.modifiers.new('d', 'DECIMATE'); m.ratio = target / n; m.use_collapse_triangulate = True; apply_mods(o)
def smooth(o):
    for p in o.data.polygons: p.use_smooth = True

def body_weights(co, body, k=10, relax=0, me=None):
    """Weights of the nearest skin, then relaxed over the garment"""
    W0 = weights_array(body); bc = coords(body.data); step = max(1, len(bc) // 40000); idx = np.arange(0, len(bc), step); t = KDTree(len(idx))
    for i, j in enumerate(idx): t.insert(bc[j], int(j))
    t.balance(); W = np.zeros((len(co), 22), np.float32)
    for i, c in enumerate(co):
        for _, j, d in t.find_n(c, k): W[i] += W0[j] / (d + .004)
    W /= W.sum(1, keepdims=True)
    if relax:
        e = np.empty(len(me.edges) * 2, np.int32); me.edges.foreach_get('vertices', e); e = e.reshape(-1, 2); deg = np.bincount(e.ravel(), minlength=len(co))[:, None].clip(1)
        for _ in range(relax):
            a = np.zeros_like(W); np.add.at(a, e[:, 0], W[e[:, 1]]); np.add.at(a, e[:, 1], W[e[:, 0]]); W = .5 * W + .5 * a / deg
    return W

def export(o, W, path):
    """Unique (vertex, uv, normal) corners with tangents, in the game's bind space"""
    me = o.data; me.calc_tangents(); vi, li, co, uv, nr = tri_data(o); nl = len(me.loops)
    tg = np.empty(nl * 3, np.float32); me.loops.foreach_get('tangent', tg); tg = tg.reshape(-1, 3); sg = np.empty(nl, np.float32); me.loops.foreach_get('bitangent_sign', sg)
    lv = np.empty(nl, np.int32); me.loops.foreach_get('vertex_index', lv)
    key = np.concatenate([lv[:, None], np.round(uv * 8192), np.round(nr * 60), sg[:, None]], 1).astype(np.int64); _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    inv = inv.ravel(); v = lv[first]; rot = lambda a: np.stack([-a[:, 1], a[:, 2], -a[:, 0]], 1)
    w = W[v]; b = np.argsort(-w, 1)[:, :4]; ww = np.take_along_axis(w, b, 1); ww /= ww.sum(1, keepdims=True)
    np.savez(path, pos=G(co[v]).astype(np.float32), nrm=rot(nr[first]), uv=uv[first], tan=np.concatenate([rot(tg[first]), sg[first, None]], 1), bone=b.astype(np.uint8), weight=ww.astype(np.float32), idx=inv[li].astype(np.uint32))
    print(os.path.basename(path), len(v), 'verts', len(li), 'tris')

def rigid(o, bone):
    W = np.zeros((len(o.data.vertices), 22), np.float32); W[:, rig.ID[bone]] = 1; return W

def line(d, w): return np.exp(-(d / w) ** 2)
def stitch(d, s, pitch=.0042, w=.0007, dash=.62):
    """thread along a line: d = distance to it, s = length along it"""
    return line(d, w) * (np.abs((s / pitch) % 1 - .5) < dash / 2)
def finish(name, out, M, col, rough, ao, nrm, size, metal=None, q=91):
    d = lambda x: dilate(x, M, 10); orm = np.stack([ao, rough, np.zeros_like(ao) if metal is None else metal], -1)
    save(f'{out}/{name}_c.jpg', d(col), q); save(f'{out}/{name}_n.jpg', d(nrm), q); save(f'{out}/{name}_o.jpg', d(orm), q)

def text_mask(txt, font, px):
    f = ImageFont.truetype(os.path.join(ROOT, 'assets/fonts', font), px); b = f.getbbox(txt); im = Image.new('L', (b[2] - b[0] + 8, b[3] - b[1] + 8), 0); ImageDraw.Draw(im).text((4 - b[0], 4 - b[1]), txt, 255, font=f); return np.array(im, np.float32)[::-1] / 255
def stamp(mask, u, v):
    h, w = mask.shape; x = u * w - .5; y = v * h - .5; ok = (x >= 0) & (y >= 0) & (x < w - 1) & (y < h - 1); X = np.clip(x, 0, w - 2); Y = np.clip(y, 0, h - 2); i, j = X.astype(int), Y.astype(int); a, b = X - i, Y - j
    return ok * ((mask[j, i] * (1 - a) + mask[j, i + 1] * a) * (1 - b) + (mask[j + 1, i] * (1 - a) + mask[j + 1, i + 1] * a) * b)

def srgb(h): return np.array([int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)], np.float32)

# ------------------------------------------------------------------ hoodie
def hoodie(wd, out, size):
    o = load(wd + '/body.blend', ['body']); body = o['body']; hd = load(wd + '/hoodie.blend')['hoodie']; ho = load(wd + '/hood.blend')['hood']; je = load(wd + '/jeans.blend')['jeans']
    # Keep the hem outside the trousers
    for x in (hd,):
        m = x.modifiers.new('w', 'SHRINKWRAP'); m.target = je; m.wrap_method = 'NEAREST_SURFACEPOINT'; m.wrap_mode = 'OUTSIDE'; m.offset = .006; m2 = x.modifiers.new('c', 'CORRECTIVE_SMOOTH') if False else None; apply_mods(x)
        m = x.modifiers.new('w', 'SHRINKWRAP'); m.target = body; m.wrap_method = 'NEAREST_SURFACEPOINT'; m.wrap_mode = 'OUTSIDE'; m.offset = .005; apply_mods(x)
    T = BVHTree.FromObject(hd, bpy.context.evaluated_depsgraph_get()); cords = []
    for s in (-1, 1):
        P = []
        for i in range(12):
            t = i / 11; x = s * (.030 + .010 * t + .004 * math.sin(t * 5 + s)); z = H + .462 - .175 * t; h = T.ray_cast(Vector((x, -.6, z)), Vector((0, 1, 0)))
            P.append(Vector((x, (h[0].y if h[0] else -.13) - .0034, z)))
        P[0].y += .012; c = tube('cord', spline(P, 2), .0026, 7); cords.append(c); e = P[-1]; cords.append(tube('tip', [e + Vector((0, 0, .004)), e, e - Vector((0, 0, .012)), e - Vector((0, 0, .020))], .0036, 8))
    for c in cords: tag(c, 2)
    # T-shirt that shows in the neckline
    tee = copy(body, 'tee'); bm = bmesh.new(); bm.from_mesh(tee.data); bmesh.ops.delete(bm, geom=[v for v in bm.verts if not (H + .33 < v.co.z < H + .53 and abs(v.co.x) < .14)], context='VERTS')
    n0 = Vector((0, -.50, 1)).normalized(); c0 = Vector((0, .02, H + .505)); bmesh.ops.bisect_plane(bm, geom=bm.faces[:] + bm.edges[:] + bm.verts[:], plane_co=c0, plane_no=n0, clear_outer=True); bm.to_mesh(tee.data); bm.free()
    m = tee.modifiers.new('d', 'DISPLACE'); m.strength = .0035; m.mid_level = 0; m = tee.modifiers.new('s', 'SMOOTH'); m.iterations = 4; apply_mods(tee); bm = bmesh.new(); bm.from_mesh(tee.data)
    ring = sorted([v.co.copy() for v in bm.verts if v.is_boundary and abs((v.co - c0).dot(n0)) < .003], key=lambda p: math.atan2(p.x, -(p.y - .0))); bm.free(); ring = ring[::max(1, len(ring) // 44)]
    collar = tube('collar', ring + [ring[0], ring[1]], .0062, 8, .55, [Vector((p.x, p.y - .0, .02)).normalized() for p in ring + [ring[0], ring[1]]]); tag(tee, 3); tag(collar, 3); tee_h = [copy(tee, 'th'), copy(collar, 'ch')]; decimate(tee, 900)
    for x, t in ((hd, .0032), (ho, .0030)):
        m = x.modifiers.new('s', 'SOLIDIFY'); m.thickness = t; m.offset = -1; m.use_rim = True; apply_mods(x); smooth(x)
    lo = copy(hd, 'lo'); decimate(lo, 9800); lh = copy(ho, 'lh'); decimate(lh, 3400); tag(lo, 0); tag(lh, 1); tag(hd, 0); tag(ho, 1)
    high = join([hd, ho] + [copy(c, 'c') for c in cords] + tee_h, 'high'); low = join([lo, lh, tee, collar] + cords, 'low'); triangulate(low); smooth(low); smooth(high)
    unwrap(low, 62, .003)
    co = coords(low.data); W = body_weights(co, body, 10, 6, low.data); gp = G(co); part = tags(low); I = part[:, 0]
    back = (I == 1) * ss(.03, -.05, gp[:, 0]) * .8; cord = (I == 2) * ss(.46, .40, gp[:, 1])
    for s in 'lr': t = W[:, rig.ID['thigh_' + s]].copy(); W[:, rig.ID['thigh_' + s]] = t * .30; W[:, rig.ID['pelvis']] += t * .70   # the hem swings with the hips
    W *= (1 - back - cord)[:, None]; W[:, rig.ID['hood']] += back; W[:, rig.ID['string']] += cord
    export(low, W, f'{out}/hoodie.npz')
    nrm = bake('NORMAL', low, high, size, .010, hide=('body', 'jeans')); ao = bake('AO', low, high, size, .010, 40)[..., 0]; pt = bake('POINTY', low, high, size, .010)[..., 0]
    P, N, M, E = raster(low, size, part); g = G(P); x, y, z = g[..., 0], g[..., 1], g[..., 2]; tx = texel_size(P, M); isb = E[..., 0] < .5; k = np.round(E[..., 0]); cordm = k == 2; teem = k == 3
    # Along the arm
    h = np.zeros((size, size), np.float32); cuff = np.zeros_like(h); hem = ss(-.066, -.070, y) * isb * (np.abs(z) < .30); d_arm = np.full_like(h, 9); th = np.zeros_like(h)
    for s in 'lr':
        a, b = np.array(rig.GAME['farm_' + s][0]), np.array(rig.GAME['farm_' + s][1]); ax = (b - a) / np.linalg.norm(b - a); q = P - a; t = q @ ax; L = np.linalg.norm(b - a); r = q - t[..., None] * ax; side = (P[..., 0] > 0) == (s == 'l'); near = side & (np.abs(P[..., 0]) > .30)
        u = np.cross(ax, (0, 1, 0)); u /= np.linalg.norm(u); v = np.cross(ax, u); an = np.arctan2(r @ u, r @ v); cuff = np.maximum(cuff, ss(L - .050, L - .047, t) * near); d_arm = np.where(near, t - (L - .048), d_arm); th = np.where(near, an, th)
    ang = np.arctan2(z, x); ribs = np.where(near_any := (cuff > .5), np.sin(th * 26), np.sin(ang * 118)); rib = np.maximum(cuff, hem)
    h += rib * ribs * .00055; h -= .0011 * line(d_arm, .0016) * isb + .0011 * line(y + .068, .0016) * isb * (np.abs(z) < .30)
    # Kangaroo pocket
    fr = isb & (N[..., 1] < -.25) & (np.abs(z) < .17); az = np.abs(z); top = .100; bot = -.060
    edge = np.where(y > .012, .080 + (top - y) * .62, .140); inside = np.minimum(np.minimum(edge - az, top - y), y - bot); pk = fr * ss(-.0006, .0010, inside); h += pk * .0020
    st = fr * (stitch(inside - .004, y + z, .0032, .0006) + .9 * stitch(inside - .009, y + z, .0032, .0006)) * (inside > 0)
    # Seams: shoulders, sides, hood
    sho = np.zeros_like(h)
    for s in 'lr':
        c = np.array(rig.GAME['uarm_' + s][0]); ax = np.array(rig.GAME['uarm_' + s][1]) - c; ax /= np.linalg.norm(ax); d = (P - c) @ ax - .012 + .05 * (P[..., 2] - c[2]) * 0; side = (P[..., 0] > 0) == (s == 'l'); sho = np.maximum(sho, line(d, .0013) * side * isb * (np.abs(P[..., 0]) > .13) * (y > .20))
    seam = np.maximum(sho, line(x + .004, .0012) * isb * (np.abs(z) < .25) * (y < .28) * (np.abs(N[..., 0]) > .6)); hc = k == 1; seam = np.maximum(seam, line(z, .0012) * hc); h -= seam * .0009
    fz = fbm(P, 900, 3, 3); fl = fbm(P, 260, 3, 9); h += (fz - .5) * .00055 + (fl - .5) * .00045; h += cordm * np.sin((y * 1.0 + ang * .004) * 3200) * .0004
    ridge = np.clip((pt - .5) * 5, -1, 1)
    big = fbm(P, 9, 3, 5); shade = (1 + .13 * ridge + .10 * (big - .5) + .16 * (fz - .5) + .10 * (fl - .5)) * (1 - .30 * seam - .22 * rib * (ribs < -.3) - .18 * line(d_arm, .0020) * isb)
    nrm = height_to_normal(nrm, h, tx); ao2 = np.clip(ao, 0, 1) ** 1.15
    logo = text_mask('KANTSTEIN', 'ui_display.otf', 180); lw = .205; lh_ = lw * logo.shape[0] / logo.shape[1]; lm = stamp(logo, -(z) / lw + .5, (y - .235) / lh_) * (isb & (N[..., 1] < 0)); crack = ss(.30, .42, fbm(P, 420, 3, 31)); lm = lm * (.25 + .75 * crack)
    # Big print on the back, that is the side the camera sees
    bk = isb & (N[..., 1] > .15); bw = .285; bh = bw * logo.shape[0] / logo.shape[1]; by = .185; lm = np.maximum(lm, stamp(logo, z / bw + .5, (y - by) / bh) * bk * (.25 + .75 * crack)); town = text_mask('VARNHAVEN  SKATE  CLUB', 'ui_display.otf', 120); tw_ = .19; lm = np.maximum(lm, stamp(town, z / tw_ + .5, (y - by + .046) / (tw_ * town.shape[0] / town.shape[1])) * bk * (.25 + .75 * crack)); bar_b = ((np.abs(z) < bw / 2) & ((np.abs(y - by + .016) < .0075) | (np.abs(y - by - bh - .013) < .0075)) & bk) * (.25 + .75 * crack)
    bar = ((np.abs(z) < lw / 2) & (np.abs(y - .218) < .0055) & isb & (N[..., 1] < 0)) * (.25 + .75 * crack); hz = (((z + y * 1.0) / np.where(bk, .024, .016)) % 1 < .5); bar = np.maximum(bar, bar_b)
    # Four colourways: body, rib/hood lining accents, print
    ways = [('565b63', '484c53', 'efe9da', 'f2b21d'), ('3f4a36', '353f2e', 'e6dcc0', 'c9a94a'), ('9a9da1', '85888c', '25282c', 'c8402c'), ('7c2b26', '672420', 'ead9b8', 'e9b13a')]
    rough = np.clip(.90 - .05 * ridge - .10 * lm, 0, 1)
    for i, (c, rb, pr, acc) in enumerate(ways):
        cc = mix(np.broadcast_to(srgb(c), P.shape), srgb(rb), rib * .9); cc = cc * shade[..., None]; cc = mix(cc, srgb(c) * 1.75 + .05, np.clip(st, 0, 1) * .55); cc = mix(cc, srgb(pr), lm * .92); cc = mix(cc, np.where(hz[..., None], srgb(acc), srgb('17181a')), bar * .92); cc = mix(cc, srgb(pr) * .92, cordm * 1.0); cc = np.where(teem[..., None], srgb('dedad0' if i != 2 else '2a2c30') * (.92 + .16 * fl)[..., None], cc)
        save(f'{out}/hoodie{i}_c.jpg', dilate(np.clip(cc, 0, 1), M, 10))
    finish('hoodie', out, M, np.clip(cc, 0, 1), rough, ao2, nrm, size); os.remove(f'{out}/hoodie_c.jpg')

# ------------------------------------------------------------------ jeans
def jeans(wd, out, size):
    body = load(wd + '/body.blend', ['body'])['body']; je = load(wd + '/jeans.blend')['jeans']; hd = load(wd + '/hoodie.blend')['hoodie']
    m = je.modifiers.new('w', 'SHRINKWRAP'); m.target = body; m.wrap_method = 'NEAREST_SURFACEPOINT'; m.wrap_mode = 'OUTSIDE'; m.offset = .004; apply_mods(je)
    bm = bmesh.new(); bm.from_mesh(je.data); bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z > H - .035], context='VERTS'); bm.to_mesh(je.data); bm.free()
    m = je.modifiers.new('s', 'SOLIDIFY'); m.thickness = .0028; m.offset = -1; m.use_rim = True; apply_mods(je); smooth(je)
    low = copy(je, 'low'); decimate(low, 9600); triangulate(low); smooth(low); unwrap(low, 62, .003)
    co = coords(low.data); W = body_weights(co, body, 10, 8, low.data)
    f = ss(.14, .06, co[:, 2]); up = .70 * ss(H - .24, H - .10, co[:, 2])
    for s in 'lr': t = W[:, rig.ID['thigh_' + s]].copy(); W[:, rig.ID['thigh_' + s]] = t * (1 - up); W[:, rig.ID['pelvis']] += t * up   # moves with the hem above it
    for s in 'lr':  # the hem stays with the shin, the shoe moves inside
        W[:, rig.ID['shin_' + s]] += W[:, rig.ID['foot_' + s]] * f * .8; W[:, rig.ID['foot_' + s]] *= 1 - .8 * f
    export(low, W, f'{out}/jeans.npz')
    nrm = bake('NORMAL', low, je, size, .010, hide=('body', 'hoodie')); ao = bake('AO', low, je, size, .010, 40)[..., 0]; pt = bake('POINTY', low, je, size, .010)[..., 0]
    P, N, M, _ = raster(low, size); g = G(P); x, y, z = g[..., 0], g[..., 1], g[..., 2]; tx = texel_size(P, M); az = np.abs(z); h = np.zeros((size, size), np.float32)
    # Leg cylinder coordinates
    kn = np.array(rig.GAME['shin_r'][0]); an = np.array(rig.GAME['shin_r'][1]); hip = np.array(rig.GAME['thigh_r'][0]); t1 = np.clip((hip[2] - P[..., 2]) / (hip[2] - kn[2]), 0, 1); t2 = np.clip((kn[2] - P[..., 2]) / (kn[2] - an[2]), 0, 1.1)
    cz = np.abs(hip[0] + (kn[0] - hip[0]) * t1 + (an[0] - kn[0]) * t2); th = np.arctan2(az - cz, x); s_out = np.abs(th - math.pi / 2) * .085; s_in = np.abs(th + math.pi / 2) * .085; leg = ss(-.10, -.14, y)
    wob = .0015 * np.sin(P[..., 2] * 60); so = line(s_out + wob, .0016); si = line(s_in, .0016) * leg
    h -= .0010 * (so + si); puck = np.sin(P[..., 2] * 520 + 2 * vnoise(P, 60, 4)); h += .00045 * puck * (line(s_out - .005, .004) + line(s_in - .005, .004) * leg)
    thr = stitch(s_out - .0035, P[..., 2]) + stitch(s_out - .0085, P[..., 2]) * .9 + (stitch(s_in - .0035, P[..., 2]) + stitch(s_in - .0085, P[..., 2])) * leg
    bott = np.full_like(h, P[..., 2][M].min()); hemd = P[..., 2] - .075 + .0; he = ss(.118, .112, P[..., 2]); hem_l = line(P[..., 2] - .116, .0013); h -= .0009 * hem_l * (N[..., 2] < .8); h += he * .0006; thr = thr + stitch(P[..., 2] - .119, th * .09)
    # Back pockets and front pocket openings
    bk = N[..., 1] > .15; pu = az - .083; pv = y + .125; w = .066 - .012 * ss(.03, -.07, pv); ins = np.minimum(np.minimum(w - np.abs(pu), .062 - pv), np.minimum(pv + .078, pv + .092 - np.abs(pu) * .42)); pk = bk * ss(-.0008, .0010, ins); h += pk * .0017
    thr = thr + bk * (stitch(ins - .003, pu + pv) + stitch(ins - .0078, pu + pv) + .8 * stitch(np.abs(np.abs(pv + .012 + .010 * np.cos(pu * 70)) - .003), pu)) * (ins > 0)
    fp = (N[..., 1] < .2) * ss(.035, .055, az); fd = np.hypot((az - .185) / 1.0, (y + .035) / 1.15) - .072; h -= fp * .0012 * line(fd, .0015); thr = thr + fp * (stitch(fd - .004, th * .1) + stitch(fd - .009, th * .1)) * (y > -.12)
    fly = line(z - .001, .0014) * (N[..., 1] < 0) * (y > -.115); h -= .001 * fly; thr = thr + (N[..., 1] < 0) * (y > -.11) * (stitch(z + .030 - .10 * np.clip(-y - .08, 0, 1), y) + stitch(z + .036 - .10 * np.clip(-y - .08, 0, 1), y))
    tw = np.sin((th * .085 + P[..., 2] * 1.0) * 2 * math.pi / .0021); h += tw * .00010 + (fbm(P, 1100, 2, 2) - .5) * .0003; h += np.clip(thr, 0, 1) * .0006
    ridge = np.clip((pt - .5) * 6, -1, 1); slub = fbm(P * np.array((1, 1, .06), np.float32), 900, 2, 8)
    thigh = line(np.arctan2(az - cz, x) - .10, .75) * ss(-.12, -.22, y) * ss(-.52, -.36, y); knee = line(np.arctan2(az - cz, x), .8) * line(y + .455, .085); seat = bk * line(y + .13, .08) * line(az - .085, .06); calf = line(np.abs(th) - math.pi, .8) * ss(-.55, -.7, y) * .35
    wh = 0
    for i, (yy, sl) in enumerate(((-.075, .42), (-.105, .30), (-.135, .16), (-.165, .02))): wh = wh + line(y - yy - sl * (az - .10) - .006 * np.sin(z * 60 + i), .0075) * ss(.03, .07, az) * ss(.185, .13, az) * (N[..., 1] < -.1)
    fade = np.clip(.62 * thigh + .55 * knee + .45 * seat + calf + .34 * wh, 0, 1) * (.75 + .5 * (fbm(P, 22, 3, 7) - .5) * 2 * .5); wear = np.clip(ridge, 0, 1) ** 1.2
    edge = np.clip(he * .5 + pk * line(ins, .003) + so * .5, 0, 1) * ss(.35, .65, fbm(P, 330, 2, 12))
    ways = [('26344f', '8ea3bd', 'c98a3c'), ('5b5140', 'a89c82', 'cbb98f'), ('1d1f23', '5a5d63', '3c3e44'), ('5d7596', 'c3d0dc', 'd29a52')]
    for i, (c, f, t) in enumerate(ways):
        k = np.clip(fade * .72 + wear * .34 + edge * .55 + .10 * (slub - .5) + .16 * (fbm(P, 700, 2, 21) - .5), 0, 1); cc = mix(np.broadcast_to(srgb(c), P.shape), srgb(f), k); cc = cc * (1 + .16 * (slub - .5) + .10 * np.minimum(ridge, 0) + .035 * tw)[..., None]; cc = cc * (1 - .35 * np.clip(so + si + hem_l * .6 + fly, 0, 1))[..., None]
        cc = mix(cc, srgb(t), np.clip(thr, 0, 1) * .85); dirt = ss(.16, .06, P[..., 2]) * (.3 + .7 * fbm(P, 60, 3, 40)); cc = mix(cc, srgb('6b6152'), dirt * .30); save(f'{out}/jeans{i}_c.jpg', dilate(np.clip(cc, 0, 1), M, 10))
    finish('jeans', out, M, np.clip(cc, 0, 1), np.clip(.84 + .06 * fade, 0, 1), np.clip(ao, 0, 1) ** 1.1, height_to_normal(nrm, h, tx), size); os.remove(f'{out}/jeans_c.jpg')

# ------------------------------------------------------------------ shoes
def shoe(wd, out, size):
    p = load(wd + '/shoes.blend'); up, so, tg, la = (p['shoe_' + n] for n in ('upper', 'sole', 'tongue', 'lace')); order = [up, so, tg, la]
    lows = []
    for i, (x, t) in enumerate(zip(order, (4200, 900, 420, 2000))): c = copy(x, 'l' + x.name); decimate(c, t); smooth(c); lows.append(tag(c, i))
    high = join([copy(x, 'h' + x.name) for x in order], 'high'); low = join(lows, 'low'); triangulate(low)
    for x in order: bpy.data.objects.remove(x)
    unwrap(low, 60, .006); ids = tags(low)
    nrm = bake('NORMAL', low, high, size, .004); ao = bake('AO', low, high, size, .004, 48)[..., 0]
    P, N, M, E = raster(low, size, ids); tx = texel_size(P, M); k = np.round(E[..., 0]); fwd = -P[..., 1]; x = P[..., 0]; z = P[..., 2]; h = np.zeros((size, size), np.float32); U = k == 0; SO = k == 1
    # Panels of the upper: toe cap, eyelet strip, heel counter, side bars
    cx = .002; toe = fwd - .083 + 2.2 * (x - cx) ** 2 * 4; ey = np.abs(np.abs(x - cx) - (.0245 + .055 * np.clip(.09 - fwd, 0, .12))); eyin = (np.abs(x - cx) < (.0245 + .055 * np.clip(.09 - fwd, 0, .12))) & (fwd < .088) & (N[..., 2] > .1) & (fwd > -.02); heel = -(fwd + .052 - .35 * (z - .03))
    sd = np.abs(N[..., 0]) > .35; s1 = fwd + .012 - .62 * (z - .03); bars = np.zeros_like(h)
    bars = ss(.0125, .0117, np.abs(s1 - .012)); notch = ss(.0022, .0014, np.abs(z - .052 - .30 * (fwd - .02))); bars = bars * (1 - notch)
    bars = bars * U * sd * ss(.030, .033, z) * ss(.082, .078, z) * (fwd < .055) * (fwd > -.055)
    cap = ss(-.0006, .0006, toe) * U; hc = ss(-.0006, .0006, heel) * U; h += .0012 * cap + .0011 * hc + .0011 * eyin * U + .0008 * bars
    thr = U * (stitch(toe - .003, x, .003, .0005) + stitch(toe - .006, x, .003, .0005) + stitch(heel - .003, z, .003, .0005) + stitch(ey - .0025, fwd, .003, .0005) * (fwd < .088) * (N[..., 2] > .1) * (fwd > -.02)); h -= .0004 * np.clip(thr, 0, 1)
    pore = 0
    for i in range(5): pore = np.maximum(pore, line(np.hypot(fwd - .100 - .006 * i, np.abs(x - cx) - (.004 + .0035 * (i % 2))), .0009))
    h -= .0010 * pore * U
    sue = fbm(P, 1500, 3, 2); nap = fbm(P, 45, 3, 6); h += (sue - .5) * .0005 * U + (k == 2) * (fbm(P, 1800, 2, 5) - .5) * .0004 + (k == 3) * np.sin((fwd + x) * 4200) * .0002
    side = SO & (np.abs(N[..., 2]) < .6); bot = SO & (N[..., 2] < -.6); fox = side * (line(z - .0195 * (1 + .2 * ss(.09, .13, fwd)), .0006) + line(z - .0040, .0006)); tb = side * ss(.095, .102, fwd) * (np.sin(np.arctan2(x, fwd - .05) * 90) > 0) * ss(.006, .008, z) * ss(.018, .016, z); h -= .0007 * fox; h += .0007 * tb
    waf = np.maximum(np.abs((x / .009 + (np.floor(fwd / .009) % 2) * .5) % 1 - .5), np.abs((fwd / .009) % 1 - .5)); h += bot * ss(.42, .34, waf) * .0016
    scuff = ss(.55, .72, fbm(P * np.array((1, 1, 3), np.float32), 38, 4, 17)); ways = [('26272c', '34363c', 'ece7da', 'b98c57'), ('5a5a3c', '484830', 'e9e1cc', 'a8773f'), ('2b3a55', '22304a', 'e7e4dc', 'c9c4b6'), ('7a2a25', '5f201c', 'ece4d2', 'a8773f')]
    for i, (a, b, w, gum) in enumerate(ways):
        c = np.broadcast_to(srgb(a), P.shape).copy(); c = mix(c, srgb(b), np.clip(cap + hc + eyin, 0, 1) * U); c = c * (1 + .42 * (nap - .5) * U + .18 * (sue - .5))[..., None]; c = mix(c, srgb(w), bars * .95); c = mix(c, srgb(a) * 1.9 + .06, np.clip(thr, 0, 1) * .8); c = mix(c, srgb(w) * .97, (k == 3) * 1.); c = mix(c, srgb(b) * 1.05, (k == 2) * 1.)
        c = mix(c, srgb(w), side * 1.); c = mix(c, srgb(gum), bot * 1.); c = mix(c, srgb('8a8272'), np.clip(side * (scuff * .55 + .35 * ss(.008, .001, z)) + U * scuff * ss(.060, .115, fwd) * .35 + bot * scuff * .5, 0, 1)); c = c * (1 - .45 * np.clip(fox + pore * U, 0, 1))[..., None]; save(f'{out}/shoe{i}_c.jpg', dilate(np.clip(c, 0, 1), M, 10))
    finish('shoe', out, M, np.clip(c, 0, 1), np.clip(np.where(SO, .55 + .25 * scuff, .88), 0, 1), np.clip(ao, 0, 1), height_to_normal(nrm, h, tx), size); os.remove(f'{out}/shoe_c.jpg')
    # Right shoe as built, left one mirrored (same texture)
    c = np.array(rig.GAME['foot_r'][0]); off = np.array((c[0], c[1] - .032, 0)); set_coords(low.data, coords(low.data) + off); export(low, rigid(low, 'foot_r'), f'{out}/shoe_r.npz')
    co = coords(low.data); co[:, 0] *= -1; set_coords(low.data, co); bm = bmesh.new(); bm.from_mesh(low.data); bmesh.ops.reverse_faces(bm, faces=bm.faces); bm.to_mesh(low.data); bm.free(); export(low, rigid(low, 'foot_l'), f'{out}/shoe_l.npz')

# ------------------------------------------------------------------ headwear
def headwear(wd, out, size, kind):
    p = load(wd + '/hat.blend'); names = ('cap_crown', 'cap_visor', 'cap_button') if kind == 'cap' else ('beanie', 'beanie_cuff'); order = [p[n] for n in names]
    for n, x in p.items():
        if n not in names: bpy.data.objects.remove(x)
    lows = []
    for i, (x, t) in enumerate(zip(order, (3000, 1500, 60) if kind == 'cap' else (3200, 1500))): c = copy(x, 'l'); decimate(c, t); smooth(c); lows.append(tag(c, i))
    high = join([copy(x, 'h') for x in order], 'high'); low = join(lows, 'low'); triangulate(low)
    for x in order: bpy.data.objects.remove(x)
    unwrap(low, 66, .006); ids = tags(low)
    export(low, rigid(low, 'head'), f'{out}/{kind}.npz'); nrm = bake('NORMAL', low, high, size, .004); ao = bake('AO', low, high, size, .004, 40)[..., 0]
    P, N, M, E = raster(low, size, ids); tx = texel_size(P, M); k = np.round(E[..., 0]); q = P - HD; a = np.arctan2(q[..., 0], -q[..., 1]); h = np.zeros((size, size), np.float32); r = np.hypot(q[..., 0], q[..., 1])
    if kind == 'cap':
        C = k == 0; pan = np.abs(((a / (math.pi / 3) + .5) % 1) - .5) * (math.pi / 3) * r; pan = np.where(C, pan, 9); h -= .0010 * line(pan, .0010); thr = C * (stitch(pan - .0028, q[..., 2], .003, .0005) + stitch(pan - .0056, q[..., 2], .003, .0005)); eyl = 0
        for i in range(6): aa = (i + .5) * math.pi / 3; eyl = np.maximum(eyl, line(np.hypot((np.abs((a - aa + math.pi) % (2 * math.pi) - math.pi)) * r, q[..., 2] - .128) - .0034, .0011) * C)
        h += .0009 * eyl; V = k == 1; vis = np.hypot(q[..., 0] / .080, (q[..., 1] - .004) / .106) - 1; 
        for i in range(7): thr = thr + V * line((vis - .08 - .085 * i) * .1, .0005) * .8
        weave = np.sin(P[..., 0] * 5200) * np.sin(P[..., 2] * 5200) + np.sin(P[..., 1] * 5200) * .5; h += weave * .00008 + (fbm(P, 1300, 2, 3) - .5) * .0003 - .0003 * np.clip(thr, 0, 1)
        logo = text_mask('KS', 'ui_display.otf', 200); lw = .044; lm = stamp(logo, (q[..., 0]) / lw + .5, (q[..., 2] - .096) / (lw * logo.shape[0] / logo.shape[1])) * C * (q[..., 1] < 0); h += lm * .0016 + lm * np.sin((q[..., 0] + q[..., 2]) * 5000) * .0002
        ways = [('2f333b', 'a8382e', 'ece5d4'), ('4a4a35', '4a4a35', 'dccfa6'), ('2a3a57', 'd8872c', 'f0ead9'), ('d6cfbd', '6b2a26', '6b2a26')]
        for i, (c, v, lg) in enumerate(ways):
            cc = mix(np.broadcast_to(srgb(c), P.shape), srgb(v), ((k == 1) & (N[..., 2] > -.2)) * 1. + (k == 2)); cc = cc * (1 + .22 * (fbm(P, 30, 3, 4) - .5) + .16 * (fbm(P, 900, 2, 6) - .5))[..., None]; cc = mix(cc, srgb(c) * 1.6 + .07, np.clip(thr, 0, 1) * .7); cc = mix(cc, srgb(lg), lm); save(f'{out}/cap{i}_c.jpg', dilate(np.clip(cc, 0, 1), M, 10))
    else:
        n = 92; rb = np.sin(a * n); v = np.abs(((q[..., 2] * 260 + (rb > 0) * .5) % 1) - .5) * 2; h += rb * .0011 - v * .0005; top = ss(.17, .20, q[..., 2]); h *= 1 - .6 * top
        ways = [('a33a26',), ('c98f2e',), ('30343a',), ('4f5d43',)]
        for i, (c,) in enumerate(ways): cc = np.broadcast_to(srgb(c), P.shape) * (1 + .30 * (fbm(P, 700, 3, 6) - .5) + .10 * rb - .10 * v + .10 * (fbm(P, 20, 2, 1) - .5))[..., None]; save(f'{out}/beanie{i}_c.jpg', dilate(np.clip(cc, 0, 1), M, 10))
    finish(kind, out, M, np.clip(cc, 0, 1), np.full_like(h, .88), np.clip(ao, 0, 1), height_to_normal(nrm, h, tx), size); os.remove(f'{out}/{kind}_c.jpg')

if __name__ == '__main__':
    wd, part, size = sys.argv[-3], sys.argv[-2], int(sys.argv[-1]); out = wd + '/out'; os.makedirs(out, exist_ok=True); reset(); t = time.time()
    if part in ('cap', 'beanie'): headwear(wd, out, size, part)
    elif part == 'skin': import rider_skin; rider_skin.skin(wd, out, size)
    else: {'hoodie': hoodie, 'jeans': jeans, 'shoe': shoe}[part](wd, out, size)
    print(part, f'{time.time() - t:.0f} s')
