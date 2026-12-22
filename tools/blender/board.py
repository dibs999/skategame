"""The skateboard: deck, trucks, bushings, wheels. usage: board.py <workdir> <part: deck|truck|wheel> <size>
Same shape functions as deckHalfWidth/deckCenterY in src/skater_model.cpp."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rider_build import *
NOSE, TAIL, HW, TH, TX = .413, -.402, .106, .0115, .215
def half_width(x):
    x = np.asarray(x, float); t = np.where(x > 0, (x - .230) / (NOSE - .230), (-.225 - x) / (-.225 - TAIL)).clip(0, 1); p = np.where(x > 0, 2.08, 2.0); return HW * np.maximum(0, 1 - t ** p) ** (1 / p)
def kick(x):
    def k(d, a, L=.055): d = np.maximum(d, 0); return np.where(d < L, math.tan(a) * d * d / (2 * L), math.tan(a) * (d - L / 2))
    return k(np.asarray(x) - .250, math.radians(21)) + k(-.245 - np.asarray(x), math.radians(19.5))
def center_y(x, z):
    hw = np.maximum(half_width(x), .012); zn = np.clip(np.abs(z) / hw, 0, 1); fade = 1 - .45 * ss(.24, .395, np.abs(x)); return .0095 * zn ** 2.15 * fade + kick(x)
B = lambda x, y, z: (-z, -x, y + H)          # game -> Blender with the exporter's offset

def mesh(name, V, F, smooth_=True):
    me = bpy.data.meshes.new(name); me.from_pydata([tuple(map(float, v)) for v in V], [], F); me.update(); o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o)
    bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free()
    if smooth_: smooth(o)
    return o

def deck(wd, out, W):
    """UV by hand: grip on top, picture below, edge as a strip between them. Picture is 2:1."""
    N, K = 121, 17; s = np.linspace(-1, 1, N); xs = np.where(s > 0, NOSE * np.sin(s * math.pi / 2) ** .92 if False else NOSE * (1 - (1 - np.clip(s, 0, 1)) ** 1.7), TAIL * (1 - (1 - np.clip(-s, 0, 1)) ** 1.7)); hw = half_width(xs); z = np.linspace(-1, 1, K); z = np.sign(z) * np.abs(z) ** .85
    u = lambda x: .015 + .97 * (x - TAIL) / (NOSE - TAIL); vt = lambda q: .745 + q / HW * .215; vb = lambda q: .255 + q / HW * .215
    V, F, UV = [], [], []
    def quad(a, b, c, d, uv): i = len(V); V.extend([a, b, c, d]); F.append((i, i + 1, i + 2, i + 3)); UV.extend(uv)
    R = .0016
    P = lambda i, k, o: (xs[i], center_y(xs[i], z[k] * hw[i]) + o, z[k] * (hw[i] - R))
    for top in (1, 0):
        o = TH / 2 + (.0007 if top else 0); 
        for i in range(N - 1):
            for k in range(K - 1):
                q = [P(i, k, o if top else -TH / 2), P(i + 1, k, o if top else -TH / 2), P(i + 1, k + 1, o if top else -TH / 2), P(i, k + 1, o if top else -TH / 2)]; f = vt if top else vb; e = [(u(a[0]), f(a[2])) for a in q]
                if top: q = q[::-1]; e = e[::-1]
                quad(*q, e)
    # Edge: rounded, runs once around
    ring = [(xs[i], 1, i) for i in range(N)] + [(xs[i], -1, i) for i in range(N - 1, -1, -1)]; prof = [(-R, TH / 2 + .0007), (-.0004, TH / 2 + .0004), (0, TH / 2 - .0014), (0, -TH / 2 + .0014), (-.0005, -TH / 2 + .0004), (-R, -TH / 2)]
    for a in range(len(ring)):
        b = (a + 1) % len(ring); 
        for j in range(len(prof) - 1):
            def pt(r, j):
                x, sg, i = r; h = max(hw[i] + prof[j][0], 0); return (x + (prof[j][0] + R) * (1 if x > 0 else -1) * float(ss(.012, .0, hw[i])) * .5, center_y(x, HW) * 0 + center_y(x, hw[i]) + prof[j][1], sg * h)
            uu = lambda r: u(r[0]); vv = lambda j: .5 + (.026 - .052 * (TH / 2 - prof[j][1]) / TH)
            quad(pt(ring[a], j), pt(ring[a], j + 1), pt(ring[b], j + 1), pt(ring[b], j), [(uu(ring[a]), vv(j)), (uu(ring[a]), vv(j + 1)), (uu(ring[b]), vv(j + 1)), (uu(ring[b]), vv(j))])
    me = bpy.data.meshes.new('deck'); me.from_pydata([B(*v) for v in V], [], F); me.update(); l = me.uv_layers.new(name='UVMap'); l.data.foreach_set('uv', np.array(UV, np.float32).ravel()); o = bpy.data.objects.new('deck', me); bpy.context.scene.collection.objects.link(o)
    bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5); bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-6); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free(); triangulate(o); smooth(o)
    for e in o.data.edges: pass
    o.data.set_sharp_from_angle(angle=math.radians(48)); 
    # Bolt heads
    hd = []
    for sx in (TX, -TX):
        for dx in (-.0268, .0268):
            for dz in (-.0206, .0206): hd.append((sx + dx, dz))
    export(o, rigid(o, 'pelvis'), f'{out}/deck.npz')
    # ---- picture ----
    hh = W // 2; U, Vv = np.meshgrid((np.arange(W) + .5) / W, (np.arange(hh) + .5) / hh); x = (U - .015) / .97 * (NOSE - TAIL) + TAIL; top = Vv > .53; bot = Vv < .47; z = np.where(top, (Vv - .745) / .215 * HW, (Vv - .255) / .215 * HW); edge = ~(top | bot); P = np.stack([x, z, x * 0], -1).astype(np.float32); tx = (NOSE - TAIL) / .97 / W; h = np.zeros((hh, W), np.float32)
    w_ = half_width(x); rim = ss(.0, .010, w_ - np.abs(z))
    bd = np.min([np.hypot(x - a, z - b) for a, b in hd], axis=0); bi = np.argmin([np.hypot(x - a, z - b) for a, b in hd], axis=0); ba = np.array(hd)[bi]; bx, bz = x - ba[..., 0], z - ba[..., 1]; head = ss(.0046, .0042, bd) * top; cross = np.maximum(ss(.0008, .0005, np.abs(bx)) * ss(.0030, .0027, np.abs(bz)), ss(.0008, .0005, np.abs(bz)) * ss(.0030, .0027, np.abs(bx))) * head
    # grip tape: grit, sparkle, worn where the shoes stand, one razor cut as a mark
    gr = vnoise(P, 2600, 3); g2 = fbm(P, 60, 4, 6); foot = np.exp(-((x - .165) / .055) ** 2) * ss(.115, .04, np.abs(z)) + 1.1 * np.exp(-((x + .315) / .050) ** 2) * ss(.115, .05, np.abs(z)) + .4 * np.exp(-((x + .20) / .08) ** 2); worn = np.clip(foot * (.25 + 1.1 * ss(.35, .7, g2)), 0, 1); cut = np.exp(-((np.abs(x * .96 + z * .28 - .034) - .0045) / .0007) ** 2)
    grip = np.broadcast_to(srgb('1f2022'), P.shape) * (.72 + .6 * gr)[..., None]; grip = mix(grip, srgb('55534f'), worn * .50); grip = mix(grip, srgb('8b8880'), ss(.90, .97, vnoise(P, 3300, 8)) * .55); grip = mix(grip, srgb('a5824f'), cut * .85); grip = mix(grip, srgb('8d8f92'), head); grip = mix(grip, srgb('26272a'), np.clip(cross + ss(.0052, .0047, bd) * (1 - head) * top, 0, 1)); h += top * ((gr - .5) * .00055 * (1 - .5 * worn) * (1 - head) + head * .0004 - cross * .0009 - cut * .0004)
    # underside: lacquered print, scratches along the rail, bare wood on belly and tips
    fib = fbm(P * np.array((.05, 1, 1), np.float32), 900, 3, 11); wood = mix(np.broadcast_to(srgb('d7b382'), P.shape), srgb('b98d58'), ss(.3, .75, fib)); s1 = vnoise(P * np.array((.10, 1, 1), np.float32), 1500, 21); s2 = vnoise(np.stack([x * 40 + z * 900, z * 30 - x * 700, x * 0], -1).astype(np.float32), 1.0, 23); belly = np.exp(-(x / .11) ** 2) + .9 * ss(.31, .395, np.abs(x)); n = fbm(P, 38, 4, 14); sc = np.clip(ss(.84, .97, s1 + .32 * belly * (n + .1)) + .8 * ss(.93, .98, s2 + .06 * belly), 0, 1); bare = ss(.62, .80, belly * (.45 + .8 * n)) * .85
    nut = np.zeros_like(h); base = np.max([ss(.0415, .0405, np.abs(x - sx)) * ss(.0285, .0275, np.abs(z)) for sx in (TX, -TX)], axis=0)
    lay = (Vv - .474) / .052 * 7; li = np.clip(np.floor(lay), 0, 6).astype(int); lf = lay - np.floor(lay)
    def art(i):
        w, q = 2048, 544; im = Image.new('RGB', (w, q)); d = ImageDraw.Draw(im); rgb = lambda a: tuple(int(a[j:j + 2], 16) for j in (0, 2, 4)); f = lambda n, p: ImageFont.truetype(os.path.join(ROOT, 'assets/fonts', n), p)
        if i == 0:
            d.rectangle((0, 0, w, q), rgb('f0b01c'))
            for k in range(-3, 24): X = k * 118; d.polygon([(X, q), (X + 59, q), (X + 59 + 110, q - 110), (X + 110, q - 110)], rgb('17181a')); d.polygon([(X, 110), (X + 59, 110), (X + 59 + 110, 0), (X + 110, 0)], rgb('17181a'))
            d.rectangle((0, 110, w, 122), rgb('17181a')); d.rectangle((0, q - 122, w, q - 110), rgb('17181a')); F_ = f('ui_display.otf', 330); b = d.textbbox((0, 0), 'KANTSTEIN', font=F_); d.text(((w - b[2] - b[0]) / 2, (q - b[3] - b[1]) / 2), 'KANTSTEIN', rgb('17181a'), font=F_)
        elif i == 1:
            d.rectangle((0, 0, w, q), rgb('ece4d2'))
            for r in range(17, 0, -1): R_ = r * 66; d.ellipse((w * .5 - R_, q * .5 - R_, w * .5 + R_, q * .5 + R_), rgb('c23b2a' if r % 2 else 'ece4d2'))
            d.polygon([(w * .5 - 210, q * .5 + 80), (w * .5 - 210, q * .5 - 80), (w * .5 + 235, q * .5 - 15), (w * .5 + 235, q * .5 + 15)], rgb('17181a')); d.rectangle((w * .5 - 262, q * .5 - 150, w * .5 - 210, q * .5 + 150), rgb('17181a'))
            for a, b in ((-120, -60), (20, 70)): 
                t = lambda X: 80 + (15 - 80) * (X + 210) / 445; d.polygon([(w * .5 + a, q * .5 - t(a)), (w * .5 + b, q * .5 - t(b)), (w * .5 + b, q * .5 + t(b)), (w * .5 + a, q * .5 + t(a))], rgb('f0b01c'))
        elif i == 2:
            d.rectangle((0, 0, w, q), rgb('1f5563')); X = np.arange(0, w + 8, 8)
            for r in range(-3, 13):
                yy = r * 56 + 34 * np.sin(X / 210 + r * .55) + 12 * np.sin(X / 71 + r); wd2 = 20 if r % 3 else 34; c = ('ece4d2', '3d8291', 'f0b01c')[r % 3]; d.polygon([(a, b) for a, b in zip(X, yy)] + [(a, b + wd2) for a, b in zip(X[::-1], yy[::-1])], rgb(c))
            d.ellipse((w * .74, 90, w * .74 + 230, 320), rgb('c23b2a'))
        else:
            C = ('4f6b43', 'f0b01c', '17181a', 'ece4d2', 'c23b2a'); t = 136
            for a in range(w // t + 1):
                for b in range(q // t + 1): h0 = (a * 7 + b * 13 + a * b) % 5; x0, y0 = a * t, b * t; d.rectangle((x0, y0, x0 + t, y0 + t), rgb(C[h0])); c2 = C[(h0 + 1 + (a + b) % 3) % 5]; o_ = (a + 2 * b) % 4; d.pieslice((x0 - (t if o_ in (0, 3) else 0), y0 - (t if o_ < 2 else 0), x0 + t + (t if o_ in (1, 2) else 0), y0 + t + (t if o_ > 1 else 0)), 0, 360, rgb(c2)) if False else d.pieslice((x0 - t * (o_ in (0, 3)), y0 - t * (o_ < 2), x0 - t * (o_ in (0, 3)) + 2 * t, y0 - t * (o_ < 2) + 2 * t), {0: 0, 1: 90, 2: 180, 3: 270}[{0: 0, 1: 1, 2: 2, 3: 3}[o_]], {0: 90, 1: 180, 2: 270, 3: 360}[o_], rgb(c2))
        return np.array(im, np.float32)[::-1] / 255
    ply = [('d9b98a', '9c2f27', 'd9b98a', 'c9a676', 'd9b98a', '9c2f27', 'c9a676'), ('d9b98a', '2d6a4a', 'd9b98a', 'd9b98a', 'd9b98a', '2d6a4a', 'c9a676'), ('d9b98a', '2a5f73', 'd9b98a', 'f0b01c', 'd9b98a', '2a5f73', 'c9a676'), ('d9b98a', '26272a', 'd9b98a', 'c9a676', 'd9b98a', '26272a', 'c9a676')]
    for i in range(4):
        a = art(i); ai = a[np.clip(((.5 - z / HW * .5) * a.shape[0]).astype(int), 0, a.shape[0] - 1), np.clip(((1 - (x - TAIL) / (NOSE - TAIL)) * a.shape[1]).astype(int), 0, a.shape[1] - 1)]
        c = mix(ai, wood, np.clip(sc * .85 + bare, 0, 1)); c = c * (1 - .25 * ss(.55, .75, n) * bare)[..., None]; c = mix(c, srgb('1c1c1e'), np.exp(-((np.abs(x) - TX - .0) / .0) ** 2) * 0 if False else 0 * z); L = np.stack([srgb(q) for q in ply[i]])[li]; L = L * (.90 + .2 * fib)[..., None] * (1 - .35 * ss(.16, .0, np.minimum(lf, 1 - lf)))[..., None]; L = mix(L, srgb('6e6254'), ss(.5, .75, n) * .35)
        col = np.where(top[..., None], grip, np.where(bot[..., None], c, L)); save(f'{out}/deck{i}_c.jpg', np.clip(col, 0, 1), 91)
    h += bot * (-.00025 * sc - .0003 * bare); rough = np.where(top, .96 - .25 * head, np.where(bot, .34 + .35 * np.clip(sc + bare, 0, 1) + .08 * n, .62)); metal = head * .85; flat = np.zeros((hh, W, 3), np.float32); flat[...] = (.5, .5, 1)
    ao = np.where(top, .94 - .3 * ss(.0056, .0047, bd) * (1 - head), np.where(bot, 1 - .55 * base, .92)); save(f'{out}/deck_n.jpg', height_to_normal(flat, h, tx), 92); save(f'{out}/deck_o.jpg', np.stack([ao, np.clip(rough, 0, 1), metal], -1), 91)

def cyl(a, b, r, n=32, r2=None):
    a, b = Vector(a), Vector(b); d = (b - a).normalized(); u = d.cross(Vector((0, 0, 1)) if abs(d.z) < .9 else Vector((1, 0, 0))).normalized(); w = d.cross(u); r2 = r if r2 is None else r2
    V = [p + (u * math.cos(2 * math.pi * k / n) + w * math.sin(2 * math.pi * k / n)) * q for p, q in ((a, r), (b, r2)) for k in range(n)]; F = [(k, (k + 1) % n, n + (k + 1) % n, n + k) for k in range(n)] + [tuple(range(n - 1, -1, -1)), tuple(range(n, 2 * n))]; return mesh('cyl', V, F, False)
def gcyl(a, b, r, n=32, r2=None): return cyl(B(*a), B(*b), r, n, r2)
def box(c, s, bev=.001):
    bpy.ops.mesh.primitive_cube_add(size=1, location=B(*c)); o = bpy.context.object; o.scale = (s[2], s[0], s[1]); bpy.context.view_layer.update(); apply_xform(o)
    if bev: m = o.modifiers.new('b', 'BEVEL'); m.width = bev; m.segments = 3; apply_mods(o)
    return o
def weld(objs, voxel, it, name):
    o = join(objs, name); o.data.remesh_voxel_size = voxel; activate(o); bpy.ops.object.voxel_remesh(); m = o.modifiers.new('s', 'SMOOTH'); m.factor = .5; m.iterations = it; apply_mods(o); smooth(o); return o
def nut(c, ax, r, h): return cyl(Vector(B(*c)) - Vector((-ax[2], -ax[0], ax[1])) * h / 2, Vector(B(*c)) + Vector((-ax[2], -ax[0], ax[1])) * h / 2, r, 6)

def truck(wd, out, size):
    """Front truck at the origin of its own frame: deck underside at y = -TH/2, axle at (0,-.049), kingpin towards the middle of the board."""
    top = -TH / 2; A = -.049; kp0, kp1 = (-.0085, top - .006, 0), (-.0215, -.0600, 0); kd = np.array(kp1) - np.array(kp0); kd /= np.linalg.norm(kd); K = lambda t: tuple(np.array(kp0) + kd * t)
    base = weld([box((0, top - .0032, 0), (.080, .0064, .0545), .0015), box((-.002, top - .0085, 0), (.050, .008, .030), .003), gcyl((.0265, top - .004, 0), (.0225, top - .0215, 0), .0108, 32, .0088)], .00055, 5, 'base')
    hanger = weld([gcyl((0, A, -.0560), (0, A, .0560), .0078, 32), gcyl(K(.0215), K(.0305), .0172, 40), gcyl((-.010, -.0385, -.010), (0, A, -.046), .0105, 24, .0068), gcyl((-.010, -.0385, .010), (0, A, .046), .0105, 24, .0068), gcyl((-.004, -.0405, 0), (.0215, -.0275, 0), .0098, 24, .0056), box((-.001, -.0465, 0), (.0125, .0125, .058), .003)], .0006, 7, 'hanger')
    kpin = [gcyl(kp0, K(.0520), .0046, 24), nut(K(.0465), kd, .0092, .0070), gcyl(K(.0408), K(.0425), .0112, 28)]; bolts = [nut((dx, top - .0098, dz), (0, 1, 0), .0052, .0050) for dx in (-.0268, .0268) for dz in (-.0206, .0206)]
    axle = [gcyl((0, A, -.1105), (0, A, .1105), .0040, 20)] + [nut((0, A, s * .1068), (0, 0, 1), .0074, .0062) for s in (-1, 1)] + [gcyl((0, A, s * .0690), (0, A, s * .0702), .0070, 24) for s in (-1, 1)]
    bush = [gcyl(K(.0045), K(.0215), .0128, 36, .0140), gcyl(K(.0305), K(.0408), .0136, 36, .0098)]
    for x in bush: m = x.modifiers.new('b', 'BEVEL'); m.width = .0018; m.segments = 3; m.limit_method = 'ANGLE'; apply_mods(x)
    for x in kpin + bolts + axle: m = x.modifiers.new('b', 'BEVEL'); m.width = .0005; m.segments = 2; m.limit_method = 'ANGLE'; apply_mods(x)
    groups = {'truck_base': [(base, 1700)] + [(x, 400) for x in kpin + bolts], 'truck_hanger': [(hanger, 2600)] + [(x, 400) for x in axle], 'truck_bush': [(x, 500) for x in bush]}; lows, highs, idx = [], [], 0; own = {}
    for g_, L in groups.items():
        for x, t in L:
            c = copy(x, 'l'); decimate(c, t); smooth(c); c.data.set_sharp_from_angle(angle=math.radians(40)); kind = 0 if x in (base, hanger) else (2 if g_ == 'truck_bush' else 1); tag(c, idx * 10 + kind); lows.append(c); highs.append(x); own[idx] = g_; idx += 1
    for x in highs: x.data.set_sharp_from_angle(angle=math.radians(40)); smooth(x) if False else None
    low = join(lows, 'low'); high = join(highs, 'high'); triangulate(low); low.data.set_sharp_from_angle(angle=math.radians(40)); unwrap(low, 60, .008)
    nrm = bake('NORMAL', low, high, size, .0025); ao = bake('AO', low, high, size, .0025, 64)[..., 0]; pt = bake('POINTY', low, high, size, .0025)[..., 0]; T_ = tags(low)
    P, N, M, E = raster(low, size, T_ % 10); k = np.round(E[..., 0]); tx = texel_size(P, M); cast = k == 0; rub = k == 2; n = fbm(P, 90, 4, 3); f = fbm(P, 1400, 3, 5); wearm = ss(.52, .60, pt + .10 * (n - .5)); q = G(P); under = cast * ss(-.0545, -.0570, q[..., 1]) * ss(.058, .050, np.abs(q[..., 2])); gr = ss(.45, .8, vnoise(P * np.array((.06, 1, 1), np.float32), 2600, 7)); h = (f - .5) * .00016 * cast - under * gr * .00025
    col = np.broadcast_to(srgb('8f9296'), P.shape).copy(); col = mix(col, srgb('33363b'), cast * .82); col = mix(col, srgb('b9bcc0'), cast * np.clip(wearm + under * 1.2, 0, 1)); col = mix(col, srgb('4b4e53'), (k == 1) * .35); col = mix(col, srgb('d5502f'), rub * 1.); col = col * (.86 + .28 * n)[..., None]; col = mix(col, srgb('6d6455'), ss(.55, .8, n) * .25 * (1 - under)); metal = np.where(rub, 0, np.where(k == 1, .85, np.clip(.15 + .75 * (wearm + under), 0, .9))); rough = np.where(rub, .55, np.where(k == 1, .38, .52 - .16 * under)) + .15 * (n - .5)
    finish('truck', out, M, np.clip(col, 0, 1), np.clip(rough, .1, 1), np.clip(ao, 0, 1), height_to_normal(nrm, h, tx), size, np.clip(metal, 0, 1)); t0 = np.round(T_[:, 0] // 10).astype(int)
    for g_ in groups:
        c = copy(low, g_); bm = bmesh.new(); bm.from_mesh(c.data); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[v for v in bm.verts if own[t0[v.index]] != g_], context='VERTS'); bm.to_mesh(c.data); bm.free(); export(c, rigid(c, 'pelvis'), f'{out}/{g_}.npz')

def wheel(wd, out, size):
    """53 mm, turned on the lathe; axis = z, outer side +z"""
    R, w = .0265, .0160; prof = [(.0040, .0118), (.0074, .0118), (.0076, .0124), (.0108, .0124), (.0112, .0134), (.0118, .0140), (.0150, .0146), (.0195, .0150), (.0222, .0143), (.0246, .0118), (.0259, .0082), (R, .0040), (R, -.0040), (.0259, -.0082), (.0246, -.0118), (.0222, -.0143), (.0195, -.0150), (.0150, -.0146), (.0118, -.0140), (.0112, -.0134), (.0108, -.0124), (.0076, -.0124), (.0074, -.0118), (.0040, -.0118)]; n = 40
    V = [B(r * math.cos(2 * math.pi * k / n), r * math.sin(2 * math.pi * k / n), z) for r, z in prof for k in range(n)]; F = [(j * n + k, j * n + (k + 1) % n, (j + 1) * n + (k + 1) % n, (j + 1) * n + k) for j in range(len(prof) - 1) for k in range(n)]; o = mesh('wheel', V, F); triangulate(o); o.data.set_sharp_from_angle(angle=math.radians(42)); unwrap(o, 50, .01); export(o, rigid(o, 'pelvis'), f'{out}/wheel.npz'); ao = bake('AO', o, None, size, .001, 48)[..., 0]
    P, N, M, _ = raster(o, size); q = G(P); r = np.hypot(q[..., 0], q[..., 1]); a = np.arctan2(q[..., 1], q[..., 0]); z = q[..., 2]; tx = texel_size(P, M); side = ss(.0245, .0235, r) * ss(.0118, .0124, r); ur = r > .0116; race = ((r < .0076) | (r > .0102)) & ~ur; shield = ~ur & ~race; n1 = fbm(P, 120, 4, 2); n2 = fbm(P, 900, 2, 4); h = np.zeros((size, size), np.float32)
    pad = Image.new('L', (2048, 220), 0); d = ImageDraw.Draw(pad); f_ = ImageFont.truetype(os.path.join(ROOT, 'assets/fonts/ui_display.otf'), 190)
    for i, t in enumerate(('KANTSTEIN', '53 MM  99A')): d.text((40 + i * 1024, 8), t, 255, font=f_)
    ring = np.array(pad, np.float32)[::-1] / 255; uu = np.where(z > 0, -a, a) / (2 * math.pi) % 1; pr = stamp(ring, uu, (r - .0152) / .0062) * side; band = np.exp(-((r - .0226) / .0004) ** 2) * side; tread = ss(.0235, .0255, r); fl = np.clip(tread * ss(.35, .7, n1), 0, 1)
    cols = ['c23b2a', '2d6a4a', '2a5f73', '26272a']
    for i, cc in enumerate(cols):
        c = np.broadcast_to(srgb('ebe4d3'), P.shape) * (.95 + .10 * (n1 - .5))[..., None]; c = mix(c, srgb(cc), np.clip(pr + band, 0, 1) * .92); c = mix(c, srgb('9b9080'), fl * .45 + ss(.6, .85, n1) * .25); c = np.where(race[..., None], srgb('b5b8bc'), c); c = np.where(shield[..., None], srgb(cc) * (.8 + .4 * n2)[..., None], c); save(f'{out}/wheel{i}_c.jpg', dilate(np.clip(c, 0, 1), M, 10))
    h += (n2 - .5) * .0002 * tread - (vnoise(P, 520, 9) > .82) * tread * .00018; fl0 = np.zeros((size, size, 3), np.float32); fl0[...] = (.5, .5, 1); finish('wheel', out, M, c, np.where(race, .25, np.where(shield, .5, .46 + .25 * fl)), np.clip(ao, 0, 1), height_to_normal(fl0, h, tx), size, np.where(race, .9, 0.)); os.remove(f'{out}/wheel_c.jpg')

if __name__ == '__main__':
    wd, part, size = sys.argv[-3], sys.argv[-2], int(sys.argv[-1]); out = wd + '/out'; os.makedirs(out, exist_ok=True); reset(); t = time.time(); {'deck': deck, 'truck': truck, 'wheel': wheel}[part](wd, out, size); print(part, f'{time.time() - t:.0f} s')
