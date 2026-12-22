"""Head, hands, eyes and short hair. Painted by position: all measures are relative to the head joint
(X = sideways, F = forward, Z = up, metres), read off the base mesh."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rider_build import *
EYE = np.array((.0329, .0968, .0437)); EYE_R = .0120

def head_uv(o, zoom=1.55):
    """One clean sheet: the seam runs from the crown down the back of the head, ears stay separate."""
    me = o.data; bm = bmesh.new(); bm.from_mesh(me); L = bm.loops.layers.uv.active; c = np.array(HD)
    for e in bm.edges:
        e.seam = False
        if len(e.link_faces) != 2: continue
        uv = []
        for v in e.verts: uv.append([l[L].uv.copy() for f in e.link_faces for l in f.loops if l.vert is v])
        border = any((u[0] - u[1]).length > 1e-4 for u in uv if len(u) == 2); mid = all(abs(v.co.x) < 1e-3 for v in e.verts)
        front = all(v.co.y < c[1] - .015 for v in e.verts)
        e.seam = border and not (mid and front)
    for f in bm.faces: f.select = True
    bm.to_mesh(me); bm.free(); activate(o); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.select_all(action='SELECT')
    bpy.ops.uv.unwrap(method='ANGLE_BASED', margin=.003); bpy.ops.uv.average_islands_scale(); bpy.ops.object.mode_set(mode='OBJECT')
    vi, li, co, uv, _ = tri_data(o); lv = np.empty(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', lv); hd = co[lv][:, 2] > H + .40; uv = uv.copy(); uv[hd] *= zoom; me.uv_layers.active.data.foreach_set('uv', uv.ravel())
    activate(o); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.select_all(action='SELECT'); bpy.ops.uv.pack_islands(rotate=True, scale=True, margin=.004); bpy.ops.object.mode_set(mode='OBJECT')

def hair_mask(X, F, Z, w=.004):
    """1 on the scalp: temple line, sideburn, round the ear, nape"""
    ax = np.abs(X); fr = np.interp(Z, [.010, .018, .030, .045, .060, .078, .092, .100], [.036, .040, .046, .052, .066, .084, .096, .140])
    m = ss(w, -w, F - fr) * ss(.012 - w, .012 + w, Z); back = ss(-.002 - w, -.002 + w, -F - .0 + .0) * ss(-.022 - w, -.022 + w, Z + .10 * np.clip(ax - .03, 0, 1))
    ear = (ax > .066) * ss(.046, .040, F) * ss(-.012, -.006, F) * ss(.056, .050, Z)
    return np.maximum(m * (F > -.004), back) * (1 - ear)

def close_lips(o):
    c = coords(o.data); q = c - HD; ax = np.abs(q[:, 0]); d = q[:, 2] + .0282 + .012 * ax; m = (ax < .0305) & (-q[:, 1] > .108) & (np.abs(d) < .012)
    c[:, 2] -= m * np.sign(d) * .0019 * np.exp(-(d / .0045) ** 2) * ss(.0305, .024, ax); set_coords(o.data, c)

def skin(wd, out, size):
    lo = load(wd + '/body0.blend', ['body'])['body']; lo.name = 'low'; hi = load(wd + '/body3.blend', ['body'])['body']; hi.name = 'high'; close_lips(lo); close_lips(hi); W = weights_array(lo); co = coords(lo.data); keep = (co[:, 2] > H + .425) & (np.abs(co[:, 0]) < .13)
    for s in 'lr': t, d, L = seg(co, *rig.GAME['farm_' + s]); keep |= (t > L - .080) & (np.abs(co[:, 0]) > .3) & ((co[:, 0] > 0) == (s == 'l'))
    lo.data.attributes.new('vid', 'INT', 'POINT').data.foreach_set('value', np.arange(len(co), dtype=np.int32))
    bm = bmesh.new(); bm.from_mesh(lo.data); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[v for v in bm.verts if not keep[v.index]], context='VERTS'); bm.to_mesh(lo.data); bm.free()
    head_uv(lo); triangulate(lo); smooth(lo); vid = np.empty(len(lo.data.vertices), np.int32); lo.data.attributes['vid'].data.foreach_get('value', vid); W = W[vid]; q0 = coords(lo.data) - HD; k = ss(-.100, -.050, q0[:, 2] + .30 * (-q0[:, 1] - .02)) * (q0[:, 2] > -.18) * (np.abs(q0[:, 0]) < .2); only = np.zeros_like(W); only[:, rig.ID['head']] = 1; W = W * (1 - k[:, None]) + only * k[:, None]   # the face never lags behind the skull
    export(lo, W, f'{out}/skin.npz')
    nrm = bake('NORMAL', lo, hi, size, .004); ao = bake('AO', lo, hi, size, .004, 48)[..., 0]
    P, N, M, _ = raster(lo, size); q = P - HD; X, F, Z = q[..., 0], -q[..., 1], q[..., 2]; ax = np.abs(X); tx = texel_size(P, M); head = P[..., 2] > H + .40; h = np.zeros((size, size), np.float32)
    g = lambda x, f, z, r: np.exp(-(((ax - x) / r) ** 2 + ((F - f) / r) ** 2 + ((Z - z) / r) ** 2)) * head
    n1 = fbm(P, 26, 4, 1); n2 = fbm(P, 140, 3, 2); n3 = fbm(P, 1100, 2, 3)
    c = np.broadcast_to(srgb('c79878'), P.shape).copy(); red = np.clip(.75 * g(.040, .105, .012, .024) + .8 * g(0, .148, .010, .016) + .55 * g(.014, .128, .006, .010) + .6 * ((ax > .074) & (Z < .058) & (F < .05)) * head + .25 * g(0, .13, -.055, .02) + .35 * g(.033, .11, .034, .010), 0, 1)
    c = mix(c, srgb('b9705a'), red * .52); c = mix(c, srgb('d3a987'), .35 * g(0, .115, .085, .035)); c = c * (1 + .16 * (n1 - .5) + .12 * (n2 - .5) + .07 * (n3 - .5))[..., None]
    # Beard shadow, then single short hairs
    bz = np.interp(ax, [0, .02, .035, .05, .065, .08], [-.0045, -.006, -.016, -.010, .004, .012]); beard = ss(.006, -.008, Z - bz) * ss(-.110, -.088, Z) * ss(.030, .050, F + .35 * np.clip(-Z - .02, 0, .1) * 0 + .0) * head; mou = ss(.004, .0, np.abs(Z + .012) - .0065) * ss(.034, .028, ax) * (F > .12) * head
    beard = np.clip(np.maximum(beard, mou * .9), 0, 1); beard = beard * (1 - g(0, .137, -.046, .009) * .0); dens = beard * (.55 + .45 * ss(.35, .6, n2)); c = mix(c, srgb('75645c'), dens * .36); st = ss(.66, .80, vnoise(P, 3600, 5)) * dens; c = mix(c, srgb('4c3b32'), st * .34); h += st * .00003
    # Lips
    zu = -.0205 + .0010 * np.cos(np.clip(ax / .0065, 0, 2) * math.pi) * -1 * (ax < .013) - .30 * np.clip(ax - .010, 0, 1) ** 1.25 * 3.2; zl = -.0375 + 9.0 * ax ** 2; u = np.clip(1 - (ax / .0300) ** 2, 0, 1); lip = ss(-.0011, .0009, zu - Z) * ss(-.0011, .0011, Z - zl) * ss(0, .10, u) * (F > .112) * head
    c = mix(c, srgb('a7604f') * (1 + .25 * (fbm(P * np.array((3.2, 1, 1), np.float32), 420, 2, 8) - .5))[..., None], lip * .80); h -= lip * .00010 * ss(.45, .6, fbm(P * np.array((3.2, 1, .6), np.float32), 520, 2, 8)); lc = np.exp(-((Z + .0282 + .012 * ax) / .0009) ** 2) * (ax < .031) * (F > .112) * head; c = c * (1 - .45 * lc)[..., None]
    # Eyebrows: short strokes that fan outwards
    zc = np.interp(ax, [.010, .018, .028, .038, .047, .055], [.0555, .0580, .0612, .0632, .0618, .0575]); wd_ = np.interp(ax, [.010, .016, .030, .044, .055], [.0030, .0044, .0040, .0028, .0008]); bm_ = ss(1.15, .45, np.abs(Z - zc) / wd_) * ss(.009, .014, ax) * ss(.0565, .050, ax) * (F > .07) * head
    lean = np.interp(ax, [.010, .022, .055], [1.9, .75, .12]); s = Z - ax * lean; strokes = .6 * vnoise(np.stack([s * 3400, ax * 260, X * 0 + 3], -1).astype(np.float32), 1.0, 9) + .4 * vnoise(np.stack([s * 5200, ax * 420, X * 0 + 8], -1).astype(np.float32), 1.0, 19); br = bm_ * ss(.30, .62, strokes + .34 * (bm_ - .55)); c = mix(c, srgb('8a6650'), bm_ * .40); c = mix(c, srgb('33231a'), br * .80); h += br * .00025
    # Lid margins and lashes, socket shade
    e = np.stack([ax - EYE[0], F - EYE[1], Z - EYE[2]], -1); r = np.linalg.norm(e, axis=2); lid = ss(.0146, .0132, r) * (F > EYE[1]) * head; up = Z > EYE[2] + .0005; c = mix(c, srgb('241712'), lid * np.where(up, .80, .34)); c = mix(c, srgb('a0664f'), g(EYE[0], .112, .0435, .012) * .28); c = mix(c, srgb('7a5a52'), g(EYE[0] - .002, .110, .030, .008) * .22)
    # Scalp under the hair
    hm = hair_mask(X, F, Z) * head; hm = hm * ss(.15, .55, hm + .5 * (n2 - .5)); c = mix(c, srgb('33241c'), hm * .80)
    # Hands: red knuckles, pale nails come from the relief
    hand = ~head; kn = 0
    c = np.where(hand[..., None], c * np.array((1.0, .965, .95)) * (1 + .20 * (n1 - .5))[..., None], c); c = mix(c, srgb('b5735c'), hand * ss(.50, .75, n1) * .20)
    c = c * (.80 + .20 * np.clip(ao, 0, 1))[..., None]; pores = fbm(P, 1900, 2, 12); h += (pores - .5) * .00009 * (1 - lip) + (fbm(P, 520, 2, 14) - .5) * .00005; rough = .56 + .10 * (n2 - .5) + .10 * dens + .14 * hm - .20 * lip - .07 * g(0, .14, .012, .02) - .05 * g(0, .12, .08, .03)
    finish('skin', out, M, np.clip(c, 0, 1), np.clip(rough, .2, 1), np.clip(ao, 0, 1), height_to_normal(nrm, h, tx), size, q=93)
    hair(lo, W, out, size); eyes(wd, out)

def hair(lo, W, out, size, n=9, length=.0105):
    """Shells: the same scalp piece pushed outwards n times; the picture's alpha says how long each strand is."""
    P, N, M, _ = raster(lo, size); q = P - HD; X, F, Z = q[..., 0], -q[..., 1], q[..., 2]; hm = hair_mask(X, F, Z, .006) * (P[..., 2] > H + .40)
    a = np.arctan2(X, F + .02); s = vnoise(np.stack([a * 95, Z * 260, a * 0], -1).astype(np.float32), 1.0, 3) ; s2 = vnoise(np.stack([a * 210, Z * 420 + 9, a * 0], -1).astype(np.float32), 1.0, 5); cl = fbm(P, 70, 3, 6)
    strand = np.clip(ss(.28, .62, .55 * s + .45 * s2) * (.55 + .75 * cl), 0, 1); al = strand * ss(.05, .75, hm); c = mix(np.broadcast_to(srgb('2b1d16'), P.shape), srgb('5a4030'), np.clip(.8 * s2 * cl * 1.6, 0, 1)); c = dilate(c * (.75 + .5 * s)[..., None], M, 8)
    rgba = np.concatenate([np.clip(c, 0, 1), al[..., None]], 2); Image.fromarray((np.clip(rgba, 0, 1) * 255 + .5).astype(np.uint8)[::-1], 'RGBA').resize((1024, 1024), Image.LANCZOS).save(f'{out}/hair_c.png')
    co = coords(lo.data); qq = co - HD; m = hair_mask(qq[:, 0], -qq[:, 1], qq[:, 2], .010) * (co[:, 2] > H + .40); m = m * (qq[:, 2] < .060 - .24 * qq[:, 1] + .010); nr = np.empty(len(co) * 3, np.float32); lo.data.vertices.foreach_get('normal', nr); nr = nr.reshape(-1, 3)
    for k in range(1, n + 1):
        o = copy(lo, 'sh'); t = k / n; o.data.attributes['vid'].data.foreach_set('value', np.arange(len(co), dtype=np.int32)); L = length * (1 + .5 * ss(.02, -.02, qq[:, 2])); down = np.zeros_like(nr); down[:, 2] = -1; down[:, 1] = .35; down -= nr * (down * nr).sum(1, keepdims=True)
        set_coords(o.data, co + nr * (L * t * (1 - .30 * t))[:, None] + down * (L * .9 * t * t)[:, None]); bm = bmesh.new(); bm.from_mesh(o.data); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[v for v in bm.verts if m[v.index] < .01], context='VERTS'); bm.to_mesh(o.data); bm.free(); smooth(o)
        export(o, rigid(o, 'head'), f'{out}/hair{k}.npz')

def eyes(wd, out, size=512):
    o = load(wd + '/body.blend', ['eye_r'])['eye_r']; co = coords(o.data); c = (co.min(0) + co.max(0)) / 2; co = c + (co - c) * 1.05; set_coords(o.data, co); l = copy(o, 'l'); cl = co.copy(); cl[:, 0] *= -1; set_coords(l.data, cl); bm = bmesh.new(); bm.from_mesh(l.data); bmesh.ops.reverse_faces(bm, faces=bm.faces); bm.to_mesh(l.data); bm.free(); e = join([o, l], 'eyes'); triangulate(e); smooth(e)
    # Polar picture: centre of the image = straight ahead
    me = e.data; vi, li, co, uv, nr = tri_data(e); lv = np.empty(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', lv); d = co[lv].copy(); d[:, 0] = np.where(d[:, 0] > 0, d[:, 0] + c[0], d[:, 0] - c[0]); d[:, 1] -= c[1]; d[:, 2] -= c[2]; d /= np.linalg.norm(d, axis=1, keepdims=True); an = np.arccos(np.clip(-d[:, 1], -1, 1)) / math.pi; r = np.hypot(d[:, 0], d[:, 2]).clip(1e-6)
    uv = np.stack([.5 + d[:, 0] / r * an * .5, .5 + d[:, 2] / r * an * .5], 1).astype(np.float32); me.uv_layers.active.data.foreach_set('uv', uv.ravel()); export(e, rigid(e, 'head'), f'{out}/eye.npz')
    Y, X = np.mgrid[0:size, 0:size]; u = (X + .5) / size - .5; v = (Y + .5) / size - .5; t = np.hypot(u, v) * 2 * math.pi; a = np.arctan2(v, u); mm = np.sin(t) * 12.0; ray = vnoise(np.stack([a * 14, mm * .8, a * 0], -1).astype(np.float32), 1, 3) * .6 + vnoise(np.stack([a * 34, mm * 1.6, a * 0], -1).astype(np.float32), 1, 4) * .4
    col = np.broadcast_to(srgb('d9d2c8'), (size, size, 3)).copy(); vein = ss(.62, .72, fbm(np.stack([u, v, u * 0], -1).astype(np.float32), 26, 4, 2)) * ss(7, 11, mm); col = mix(col, srgb('c08a7c'), vein * .35 + ss(8, 12, mm) * .18)
    iris = ss(6.05, 5.75, mm) * (t < 1.4); ic = mix(np.broadcast_to(srgb('6f5a34'), col.shape), srgb('3f5146'), ss(3.0, 5.2, mm)); ic = ic * (.55 + .95 * ray)[..., None]; ic = mix(ic, srgb('1b1814'), ss(5.1, 5.9, mm) * .85); col = mix(col, ic, iris); col = mix(col, srgb('050505'), ss(2.35, 2.1, mm) * (t < 1.4))
    col = col * (1 - .55 * ss(.03, .13, v) * (t < 1.6))[..., None] * (1 - .25 * ss(-.05, -.14, v))[..., None]; save(f'{out}/eye_c.jpg', np.clip(col, 0, 1), 93); flat = np.zeros_like(col); flat[...] = (.5, .5, 1); save(f'{out}/eye_n.jpg', flat, 90); orm = np.zeros_like(col); orm[...] = (1, .10, 0); save(f'{out}/eye_o.jpg', orm, 90)
