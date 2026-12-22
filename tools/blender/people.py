"""Passers-by: five people on the male and female base mesh, one picture each, three levels of detail.
usage: people.py <bundle.blend> <workdir> <m1|m2|m3|f1|f2|bodies> <texture size>
Clothes and skin are painted almost white, the game tints them per person."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rider_build import *
import rider_body, rider_cloth
from rider_cloth import shell, cut, drape, collider, shoe_proxy
from rider_skin import hair_mask
A = rig.GAME; ID = rig.ID

def bodies(bundle, wd):
    """Female joints: carried over from the male ones through the shared topology."""
    reset(); o = append(bundle, ['GEO-body_male_realistic', 'GEO-body_female_realistic']); m, f = o['GEO-body_male_realistic'], o['GEO-body_female_realistic']
    a, b = coords(m.data), coords(f.data); J = {}
    for n, (p, q) in rig.base().items():
        r = []
        for v in (p, q):
            d = np.linalg.norm(a - np.array(v), axis=1); i = np.argsort(d)[:80]; w = 1 / (d[i] + .01); r.append(Vector(np.array(v) + ((b[i] - a[i]) * w[:, None]).sum(0) / w.sum()))
        J[n] = tuple(r)
    for n, par in rig.PARENT.items():
        if n not in ('clav_l', 'clav_r', 'thigh_l', 'thigh_r'): J[n] = (J[par][1], J[n][1])
    keep = rig.base; rig.base = lambda kind='male': J if kind == 'female' else keep()
    for kind, lv, nm in (('male', 0, 'pm0'), ('male', 1, 'pm'), ('female', 0, 'pf0'), ('female', 1, 'pf')):
        rider_body.build(bundle, f'{wd}/{nm}.blend', kind, thick={'uarm': .95, 'farm': .95, 'chest': .96, 'spine': .97, 'pelvis': 1.0, 'thigh': .98, 'shin': .98} if kind == 'female' else None, level=lv)

def top(body, name, hem, sleeve, infl, cling=.0, neck=(.520, -.46), frames=40, voxel=.019, flare=0., tight_hem=False):
    """Any upper garment: hem height, sleeve end (0..1.02 along the arm), how loose it hangs"""
    def keep(co, W):
        k = (co[:, 2] > hem - .10) & (W[:, ID['head']] < .5) & (co[:, 2] < H + .56)
        for s in 'lr': t, _, L = seg(co, *A['farm_' + s]); k &= ~((W[:, ID['farm_' + s]] + W[:, ID['hand_' + s]] > .4) & (t > L + .05))
        return k
    def fat(co):
        x = np.full(len(co), infl) + (.018 - cling) * np.exp(-((co[:, 2] - H - .10) / .13) ** 2) * (np.abs(co[:, 0]) < .24); return x + flare * ss(H + .1, hem, co[:, 2])
    o = shell(body, keep, fat, voxel, 12); o.name = name; pl = [((0, 0, hem), (0, 0, -1), lambda c: abs(c.x) < .34), ((0, .035, H + neck[0]), Vector((0, neck[1], 1)).normalized(), lambda c: abs(c.x) < .20 and c.z > H + .36)]
    for s, sg in (('l', 1), ('r', -1)):
        u, e, w = np.array(A['uarm_' + s][0]), np.array(A['uarm_' + s][1]), np.array(A['farm_' + s][1]); d = (w - u) / np.linalg.norm(w - u); p = u + (w - u) * sleeve; pl.append((tuple(p), Vector(d), (lambda sg, lim: lambda c: c.x * sg > lim)(sg, abs(p[0]) - .16 if sleeve > .5 else .22)))
    cut(o, pl); co = coords(o.data); nn = np.array(Vector((0, neck[1], 1)).normalized()); hn = (co - np.array((0, .035, H + neck[0]))) @ nn; q = co[:, :2] - np.array((0, .010)); r = np.hypot(q[:, 0] / .088, q[:, 1] / .094); k = ss(-.075, -.004, hn) * (np.abs(co[:, 0]) < .23) * (co[:, 2] > H + .34); f = 1 + (np.clip(1 / np.maximum(r, .2), .4, 1.2) - 1) * k; co[:, 0] = q[:, 0] * f; co[:, 1] = .010 + q[:, 1] * f; set_coords(o.data, co)
    pin = ss(-.045, -.012, hn) * (np.abs(co[:, 0]) < .17) * (co[:, 2] > H + .36); rest = co.copy(); body_ = np.abs(co[:, 0]) < .25
    rest[:, 2] = np.where(body_, (co[:, 2] - H - .40) * 1.05 + H + .40, rest[:, 2])
    for s, sg in (('l', 1), ('r', -1)):
        u = np.array(A['uarm_' + s][0]); w = np.array(A['farm_' + s][1]); d = (w - u) / np.linalg.norm(w - u); al = (co - u) @ d; m = co[:, 0] * sg > .22; rest += np.outer(np.where(m, np.clip(al - .04, 0, None) * (.18 if sleeve > .8 else .05), 0), d)
        if sleeve > .8: L = np.linalg.norm(w - u) * sleeve; pin = np.maximum(pin, ss(L - .045, L - .015, al) * (co[:, 0] * sg > .30))
    if tight_hem: pin = np.maximum(pin, ss(hem + .05, hem + .02, co[:, 2]) * body_)
    drape(o, pin, rest, frames, mass=.35, tension=15, bend=1.2, quality=7); return o

def bottom(body, name, hem, infl, wide, frames=40, voxel=.019, extra=1.08):
    """Trousers or shorts. wide: radius the lower leg is let out to, 0 = follows the leg"""
    def keep(co, W): return (co[:, 2] < H + .09) & (co[:, 2] > hem - .05) & (np.abs(co[:, 0]) < .30) & (W[:, [ID['farm_l'], ID['farm_r'], ID['hand_l'], ID['hand_r']]].sum(1) < .3)
    o = shell(body, keep, lambda co: np.full(len(co), infl) + .006 * ss(H - .1, H - .25, co[:, 2]), voxel, 9); o.name = name; cut(o, [((0, 0, H + .045), (0, 0, 1), lambda c: True), ((0, 0, hem), (0, 0, -1), lambda c: True)]); co = coords(o.data)
    if wide:
        for s, sg in (('l', 1), ('r', -1)):
            m = co[:, 0] * sg > 0; a, b = np.array(A['shin_' + s][0]), np.array(A['shin_' + s][1]); hp = np.array(A['thigh_' + s][0]); t = (hp[2] - co[:, 2]) / (hp[2] - b[2]); ax = hp + np.outer(np.clip(t, 0, 1), b - hp); r = co[:, :2] - ax[:, :2]; rr = np.linalg.norm(r, axis=1); k = ss(.25, .6, t); f = 1 + (np.clip(wide / np.maximum(rr, .01), .6, 2.0) - 1) * k * .9; co[m, :2] = (ax[:, :2] + r * f[:, None])[m]; co[m, 0] = np.where(co[m, 0] * sg < .006, .006 * sg, co[m, 0])
        set_coords(o.data, co)
    pin = ss(H - .005, H + .015, co[:, 2]); rest = co.copy(); z0 = H - .16; rest[:, 2] = np.where(co[:, 2] < z0, z0 + (co[:, 2] - z0) * extra, co[:, 2]); drape(o, pin, rest, frames, mass=.5, tension=26, bend=2.0, quality=7); return o

def hair(body, kind, seed=5):
    """Hair grown as flat locks from the crown over the head. short | long | bun"""
    rng = np.random.default_rng(seed); T = BVHTree.FromObject(body, bpy.context.evaluated_depsgraph_get()); co = coords(body.data); q = co - HD; m = hair_mask(q[:, 0], -q[:, 1], q[:, 2], .006) * (co[:, 2] > H + .40); idx = np.where(m > .55)[0]
    crown = np.array((.006, .058, .168)); knot = np.array((0, .100, .105)); count = {'short': 330, 'long': 300, 'bun': 260}[kind]; V, F = [], []; K = 6
    # Even spread of roots
    pick = [idx[rng.integers(len(idx))]]; cand = rng.permutation(idx)[:6000]; d = np.linalg.norm(q[cand] - q[pick[0]], axis=1)
    for _ in range(count - 1): b = int(np.argmax(d * rng.uniform(.8, 1.2, len(d)))); pick.append(cand[b]); d = np.minimum(d, np.linalg.norm(q[cand] - q[cand[b]], axis=1))
    def lock(P, N_, w0, thick):
        n = len(P); base = len(V)
        for i in range(n):
            t = i / (n - 1); a, b = P[max(i - 1, 0)], P[min(i + 1, n - 1)]; g = b - a; g = g / max(np.linalg.norm(g), 1e-6); u = N_[i] - g * (N_[i] @ g); u /= max(np.linalg.norm(u), 1e-6); s_ = np.cross(g, u); w = w0 * (.55 + .45 * min(1, t * 4)) * (1 - .88 * max(0, (t - .45) / .55) ** 1.4); h = thick * w / w0
            for k in range(K): an = 2 * math.pi * k / K; V.append(P[i] + s_ * math.cos(an) * w + u * (math.sin(an) * h + .25 * h))
        for i in range(n - 1):
            for k in range(K): F.append((base + i * K + k, base + i * K + (k + 1) % K, base + (i + 1) * K + (k + 1) % K, base + (i + 1) * K + k))
        F.append(tuple(base + k for k in range(K - 1, -1, -1))); F.append(tuple(base + (n - 1) * K + k for k in range(K)))
    for r in pick:
        p = q[r].copy(); lay = rng.uniform(); side = ss(.09, .04, p[2]); n = 9 if kind == 'short' else 16
        L = {'short': .058 * (1 - .52 * side) * rng.uniform(.8, 1.2), 'long': rng.uniform(.22, .30), 'bun': .24}[kind]; step = L / (n - 1); off = {'short': .0025 + .010 * lay * (1 - .6 * side), 'long': .003 + .012 * lay, 'bun': .002 + .004 * lay}[kind]; jit = rng.normal(0, .16, 3); P, Ns = [], []
        for i in range(n):
            t = i / (n - 1); hit = T.find_nearest(Vector(p + HD)); s0, nn = np.array(hit[0]) - HD, np.array(hit[1]); lift = off * (.35 + .65 * min(1, t * 3.5)) * (1.0 if kind != 'short' else 1 + .5 * ss(.05, .13, p[2]) * math.sin(math.pi * min(1, t * 1.15)))
            dist = (p - s0) @ nn
            if kind == 'long' and p[2] < -.03: lift = min(lift, .010); nn = np.array((nn[0] * .35, max(nn[1], .5), 0)); nn /= np.linalg.norm(nn)
            if kind != 'long' or p[2] > -.01 or dist < lift + .004: p = s0 + nn * max(lift, min(dist, lift + (.012 if kind == 'long' else 0)))
            if kind == 'long' and p[2] < .088:   # tucked past the face, behind the ears
                sg = 1 if p[0] > .012 else -1; fr = -p[1]; k_ = ss(.088, .045, p[2])
                if fr > -.012 and abs(p[0]) < .085: p[0] += (sg * .084 - p[0]) * k_ * .75; p[1] += (.012 + fr) * k_ * .60
            P.append(p + HD); Ns.append(nn); f = p - crown if kind != 'bun' else knot - p; f = f - nn * (f @ nn); f /= max(np.linalg.norm(f), 1e-5)
            if kind == 'short': f = f + np.array((.55 * ss(.03, .09, -p[1]), 0, 0)) + jit * .9
            elif kind == 'long': part = np.sign(p[0] - .012) * ss(.05, .11, p[2]); f = f * .7 + np.array((part * 1.5, .55, 0)) * ss(.02, .12, p[2]) + np.array((0, .22, -1.7)) * ss(.13, .03, p[2]) + jit * .22 * ss(-.05, .05, p[2])
            else: f = f + jit * .12
            f = f - nn * min(0, f @ nn) if kind == 'long' else f - nn * (f @ nn); f /= max(np.linalg.norm(f), 1e-5)
            if kind == 'bun' and np.linalg.norm(knot - p) < .016: break
            p = p + f * step
        if len(P) > 3: lock(P, Ns, {'short': .0085, 'long': .0105, 'bun': .0090}[kind] * rng.uniform(.75, 1.25), .0030)
    if kind == 'bun':
        c = HD + knot + np.array((0, .016, .006))
        for k in range(26):
            a0 = rng.uniform(0, 2 * math.pi); R_ = rng.uniform(.010, .026); tilt = rng.normal(0, .5, 2); P, Ns = [], []
            for i in range(14): a = a0 + i * .34; v = np.array((math.cos(a) * R_, math.sin(a) * tilt[0] * .010 + .012 * math.cos(k), math.sin(a) * R_)); v = v / np.linalg.norm(v) * (.026 + .004 * math.sin(k * 2.1)); P.append(c + v); Ns.append(v / np.linalg.norm(v))
            lock(P, Ns, .0075, .0032)
    me = bpy.data.meshes.new('hair'); me.from_pydata([tuple(map(float, v)) for v in V], [], F); me.update(); bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free(); o = bpy.data.objects.new('hair', me); bpy.context.scene.collection.objects.link(o); u = o.modifiers.new('u', 'SUBSURF'); u.levels = 1; apply_mods(o); smooth(o)
    # A thin skull cap closes the gaps between the locks
    c = copy(body, 'cap_'); co = coords(c.data); n = np.empty(len(co) * 3, np.float32); c.data.vertices.foreach_get('normal', n); n = n.reshape(-1, 3); set_coords(c.data, co + n * (m * .0032)[:, None]); bm = bmesh.new(); bm.from_mesh(c.data); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[v for v in bm.verts if m[v.index] < .5], context='VERTS'); bm.to_mesh(c.data); bm.free(); so = c.modifiers.new('s', 'SOLIDIFY'); so.thickness = .006; so.offset = -1; apply_mods(c); smooth(c); o = join([o, c], 'hair')
    lo = copy(o, 'hair_lo'); lo.data.remesh_voxel_size = .0034; activate(lo); bpy.ops.object.voxel_remesh(); s_ = lo.modifiers.new('s', 'SMOOTH'); s_.iterations = 2; apply_mods(lo); smooth(lo); return lo, o

def beanie_(wd):
    p = load(wd + '/hat.blend', ['beanie', 'beanie_cuff']); o = join([p['beanie'], p['beanie_cuff']], 'beanie'); return o, o

def bag(torso):
    """Shoulder bag on the hip with a strap across the chest"""
    T = BVHTree.FromObject(torso, bpy.context.evaluated_depsgraph_get()); bpy.ops.mesh.primitive_cube_add(size=1, location=(-.235, .03, H + .02)); b = bpy.context.object; b.scale = (.085, .27, .22); b.rotation_euler = (0, .06, 0); bpy.context.view_layer.update(); apply_xform(b); m = b.modifiers.new('b', 'BEVEL'); m.width = .025; m.segments = 4; m = b.modifiers.new('u', 'SUBSURF'); m.levels = 1; apply_mods(b); P, U = [], []
    for i in range(40):
        a = 2 * math.pi * i / 40; c = Vector((.0, .01, H + .28)); d = Vector((math.cos(a) * -.80, 0, math.sin(a) * -.95)) ; p = c + Vector((d.x * .32, (0.0), d.z * .27)); side = -1 if i % 40 < 20 else 1
        o = Vector((-.20 + .30 * (.5 - .5 * math.cos(a)), .6 * (1 if math.sin(a) > 0 else -1), H + .09 + .40 * (.5 - .5 * math.cos(a)))); h = T.ray_cast(o, Vector((0, -1 if o.y > 0 else 1, 0))); q = h[0] if h[0] else Vector((o.x, .0, o.z)); P.append(q + Vector((0, .013 * (1 if o.y > 0 else -1), 0))); U.append(Vector((0, 1 if o.y > 0 else -1, .15)).normalized())
    for _ in range(3): P = [(P[i - 1] + P[i] * 2 + P[(i + 1) % 40]) / 4 for i in range(40)]
    s = tube('strap', P + [P[0]], .017, 8, .16, U + [U[0]]); return join([b, s], 'bag')

WHO = {
    'm1': dict(sex='m', top=dict(hem=H - .125, sleeve=1.0, infl=.026, tight_hem=True), bottom=dict(hem=.075, infl=.012, wide=.088), hair='beanie', bare=False),
    'm2': dict(sex='m', top=dict(hem=H - .10, sleeve=.40, infl=.022, neck=(.515, -.50)), bottom=dict(hem=.46, infl=.016, wide=.105, extra=1.03), hair='short', bare=True),
    'm3': dict(sex='m', top=dict(hem=H - .34, sleeve=1.0, infl=.024, flare=.020, neck=(.530, -.40)), bottom=dict(hem=.075, infl=.008, wide=.076), hair='short', bare=False, coat=True, bag=True),
    'f1': dict(sex='f', top=dict(hem=H - .05, sleeve=.42, infl=.012, cling=.010, neck=(.500, -.62)), bottom=dict(hem=.085, infl=.005, wide=0, extra=1.03), hair='long', bare=True, bag=True),
    'f2': dict(sex='f', top=dict(hem=H - .30, sleeve=1.0, infl=.018, cling=.006, flare=.030, neck=(.525, -.42)), bottom=dict(hem=.085, infl=.005, wide=0, extra=1.03), hair='bun', bare=False, coat=True),
}

def person(wd, who, size, out):
    w = WHO[who]; body = load(f'{wd}/p{w["sex"]}.blend', ['body'])['body']; b0 = load(f'{wd}/p{w["sex"]}0.blend', ['body'])['body']; b0.name = 'low0'; male = load(f'{wd}/pm0.blend', ['body'])['body']; ref = coords(male.data).copy(); bpy.data.objects.remove(male)
    col = copy(body, 'col'); m = col.modifiers.new('d', 'DECIMATE'); m.ratio = .16; apply_mods(col); sh = shoe_proxy(); [collider(c, .004) for c in [col] + sh]
    bt = bottom(body, 'bottom', **w['bottom']); [bpy.data.objects.remove(x) for x in sh]; tp = top(body, 'top', **w['top']); bpy.data.objects.remove(col)
    for x in (bt, tp): s = x.modifiers.new('s', 'SMOOTH'); s.iterations = 2; s = x.modifiers.new('u', 'SUBSURF'); s.levels = 1; apply_mods(x)
    s = tp.modifiers.new('w', 'SHRINKWRAP'); s.target = bt; s.wrap_mode = 'OUTSIDE'; s.offset = .007; apply_mods(tp); s = tp.modifiers.new('w', 'SHRINKWRAP'); s.target = body; s.wrap_mode = 'OUTSIDE'; s.offset = .0055; apply_mods(tp)
    bm = bmesh.new(); bm.from_mesh(bt.data); lim = w['top']['hem'] + (.075 if w.get('coat') else .05); bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z > lim], context='VERTS'); bm.to_mesh(bt.data); bm.free(); co = coords(bt.data); n = np.empty(len(co) * 3, np.float32); bt.data.vertices.foreach_get('normal', n); n = n.reshape(-1, 3); set_coords(bt.data, co - n * (.016 * ss(w['top']['hem'] - .006, w['top']['hem'] + .022, co[:, 2]))[:, None])   # tucked in where the hem covers them
    smooth(bt); smooth(tp)   # single layer: a second one would poke through the light meshes
    hr, hrh = hair(body, w['hair']) if w['hair'] != 'beanie' else beanie_(wd); shoes = load(wd + '/shoes.blend'); sr = join([shoes[n] for n in ('shoe_upper', 'shoe_sole', 'shoe_tongue', 'shoe_lace')], 'shoe'); c = np.array(A['foot_r'][0]); set_coords(sr.data, coords(sr.data) * (.93 if w['sex'] == 'f' else 1) + np.array((c[0], c[1] - .032, 0))); sl = copy(sr, 'shoel'); q = coords(sl.data); q[:, 0] *= -1; set_coords(sl.data, q); bm = bmesh.new(); bm.from_mesh(sl.data); bmesh.ops.reverse_faces(bm, faces=bm.faces); bm.to_mesh(sl.data); bm.free()
    # Skin that stays visible
    co = coords(b0.data); W0 = weights_array(b0); nz = np.array(Vector((0, w['top'].get('neck', (.520, -.46))[1], 1)).normalized()); k = ((co - np.array((0, .035, H + w['top'].get('neck', (.520, -.46))[0]))) @ nz > -.022) & (np.abs(co[:, 0]) < .16); se = w['top']['sleeve']
    for s, sg in (('l', 1), ('r', -1)): u = np.array(A['uarm_' + s][0]); e = np.array(A['farm_' + s][1]); L = np.linalg.norm(e - u); al = (co - u) @ ((e - u) / L); k |= (al > L * se - .10) & (co[:, 0] * sg > .24)
    if w['bottom']['hem'] > .2: k |= (co[:, 2] < w['bottom']['hem'] + .06) & (co[:, 2] > .07) & (np.abs(co[:, 0]) < .3)
    else: k |= (co[:, 2] < .14) & (co[:, 2] > .07) & (np.abs(co[:, 0]) < .3)
    def inset(o):   # what a sleeve or a trouser leg covers steps back from the cloth
        c_ = coords(o.data); n = np.empty(len(c_) * 3, np.float32); o.data.vertices.foreach_get('normal', n); n = n.reshape(-1, 3); a_ = np.zeros(len(c_))
        for s, sg in (('l', 1), ('r', -1)): u = np.array(A['uarm_' + s][0]); e = np.array(A['farm_' + s][1]); L = np.linalg.norm(e - u); al = (c_ - u) @ ((e - u) / L); a_ = np.maximum(a_, ss(L * se - .008, L * se - .030, al) * (c_[:, 0] * sg > .22) * (al > -.05))
        a_ = np.maximum(a_, ss(w['bottom']['hem'] + .006, w['bottom']['hem'] + .026, c_[:, 2]) * (c_[:, 2] < w['bottom']['hem'] + .12) * (np.abs(c_[:, 0]) < .3)); set_coords(o.data, c_ - n * (.010 * a_)[:, None])
    for v, n in ((b0, 'ref'),): 
        for ax in range(3): v.data.attributes.new('ref%d' % ax, 'FLOAT', 'POINT').data.foreach_set('value', ref[:, ax])
    skin_hi = copy(body, 'skin_hi'); inset(skin_hi); inset(b0); bm = bmesh.new(); bm.from_mesh(b0.data); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[v for v in bm.verts if not k[v.index]], context='VERTS'); bm.to_mesh(b0.data); bm.free(); bpy.data.objects.remove(body); import rider_skin; rider_skin.head_uv(b0, 1.0)
    ey = load(f'{wd}/p{w["sex"]}.blend', ['eye_r'])['eye_r']; e2 = copy(ey, 'el'); q = coords(e2.data); q[:, 0] *= -1; set_coords(e2.data, q); bm = bmesh.new(); bm.from_mesh(e2.data); bmesh.ops.reverse_faces(bm, faces=bm.faces); bm.to_mesh(e2.data); bm.free(); ec = coords(ey.data); ec = (ec.min(0) + ec.max(0)) / 2; ey = join([ey, e2], 'eyes'); q = coords(ey.data); cc = np.where(q[:, :1] < 0, ec, ec * np.array((-1, 1, 1))); set_coords(ey.data, cc + (q - cc) * 1.05); smooth(ey)
    extra = [bag(tp)] if w.get('bag') else []; parts = [(b0, skin_hi, 0, 3300 if not w['bare'] else 3900), (hr, hrh, 5 if w['hair'] == 'beanie' else 1, 1500), (tp, tp, 2, 1100), (bt, bt, 3, 800), (sr, sr, 4, 330), (sl, sl, 4, 330)] + [(x, x, 5, 420) for x in extra] + [(ey, ey, 6, 260)]; lows, highs = [], []
    for lo, hi, t, n in parts:
        l = copy(lo, 'l'); 
        for ax in range(3):
            if 'ref%d' % ax not in l.data.attributes: l.data.attributes.new('ref%d' % ax, 'FLOAT', 'POINT')
        decimate(l, n); smooth(l); lows.append(tag(l, t)); h = copy(hi, 'h'); 
        if t == 4: h.data.materials.clear()
        highs.append(h)
    for x in {lo for lo, *_ in parts} | {hi for _, hi, *_ in parts}: bpy.data.objects.remove(x)
    for l in lows[1:]: triangulate(l); unwrap(l, 66, .004); l.data.uv_layers.active.name = 'UVMap'
    lows[0].data.uv_layers.active.name = 'UVMap'
    for l in lows:   # same texel density everywhere before packing
        for x in list(l.data.uv_layers):
            if x.name != 'UVMap': l.data.uv_layers.remove(x)
        vi, li, co_, uv_, _ = tri_data(l); a3 = np.linalg.norm(np.cross(co_[vi[:, 1]] - co_[vi[:, 0]], co_[vi[:, 2]] - co_[vi[:, 0]]), axis=1).sum(); a_, b_, c_ = uv_[li[:, 0]], uv_[li[:, 1]], uv_[li[:, 2]]; a2 = np.abs((b_[:, 0] - a_[:, 0]) * (c_[:, 1] - a_[:, 1]) - (c_[:, 0] - a_[:, 0]) * (b_[:, 1] - a_[:, 1])).sum(); l.data.uv_layers.active.data.foreach_set('uv', (uv_ * math.sqrt(a3 / a2)).astype(np.float32).ravel())
    low = join(lows, 'low'); high = join(highs, 'high'); triangulate(low); smooth(low)
    # Faces need more pixels than coats
    me = low.data; T = tags(low)[:, 0]; lv = np.empty(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', lv); uv = np.empty(len(lv) * 2, np.float32); me.uv_layers.active.data.foreach_get('uv', uv); uv = uv.reshape(-1, 2); z = coords(me)[lv]; hd = (T[lv] == 0) & (z[:, 2] > H + .50); uv[hd] *= 2.0; uv[T[lv] == 1] *= 1.15; me.uv_layers.active.data.foreach_set('uv', uv.ravel()); activate(low); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.select_all(action='SELECT'); bpy.ops.uv.pack_islands(rotate=True, scale=True, margin=.003); bpy.ops.object.mode_set(mode='OBJECT')
    body = load(f'{wd}/p{w["sex"]}.blend', ['body'])['body']
    def weights(o):
        c = coords(o.data); t = tags(o)[:, 0]; W = body_weights(c, body, 8, 0, o.data); C = body_weights(c, body, 10, 5, o.data); W = np.where(((t == 2) | (t == 3))[:, None], C, W); q = c - HD; face = np.where(t == 1, 1., ss(-.100, -.050, q[:, 2] + .30 * (-q[:, 1] - .02)) * (t == 0) * (q[:, 2] > -.18) * (np.abs(q[:, 0]) < .2)); face = np.where(t == 1, ss(-.20, -.06, q[:, 2]) * .85 + .15, face); face = np.where(t == 6, 1., face); on = np.zeros_like(W); on[:, ID['head']] = 1; ch = np.zeros_like(W); ch[:, ID['chest']] = 1; W = np.where((t == 1)[:, None], on * face[:, None] + ch * (1 - face[:, None]), W * (1 - face[:, None]) + on * face[:, None])
        for s, sg in (('l', 1), ('r', -1)): f = (t == 4) & (c[:, 0] * sg > 0); W[f] = 0; W[f, ID['foot_' + s]] = 1
        if w.get('coat'):  # the skirt of a coat hangs from the hips and only gives way to the thighs
            for s in 'lr': k_ = ((t == 2) * ss(H, H - .12, c[:, 2]) + (t == 3) * ss(w['top']['hem'] - .13, w['top']['hem'] + .01, c[:, 2])) * .55; x = W[:, ID['thigh_' + s]].copy(); W[:, ID['thigh_' + s]] -= x * k_; W[:, ID['pelvis']] += x * k_
        hat = (t == 5) & (c[:, 2] > H + .50); W[hat] = 0; W[hat, ID['head']] = 1; b = (t == 5) & ~hat; W[b] = 0; W[b, ID['pelvis']] = 1 - ss(H + .10, H + .30, c[b, 2]); W[b, ID['chest']] = ss(H + .10, H + .30, c[b, 2]); return W / W.sum(1, keepdims=True)
    nrm = bake('NORMAL', low, high, size, .014, hide=('body',)); ao = bake('AO', low, high, size, .014, 32, hide=('body',))[..., 0]; pt = bake('POINTY', low, high, size, .014, hide=('body',))[..., 0]; n_ = len(low.data.vertices); R = np.zeros((n_, 4), np.float32); R[:, 0] = tags(low)[:, 0]
    for ax in range(3): a = np.empty(n_, np.float32); low.data.attributes['ref%d' % ax].data.foreach_get('value', a); R[:, 1 + ax] = a
    P, N, M, E = raster(low, size, R); t = np.round(E[..., 0]); tx = texel_size(P, M); ridge = np.clip((pt - .5) * 5, -1, 1); h = np.zeros((size, size), np.float32); big = fbm(P, 9, 3, 5); fine = fbm(P, 420, 3, 9); q = E[..., 1:] - HD; X, F_, Z = q[..., 0], -q[..., 1], q[..., 2]; ax = np.abs(X); fem = w['sex'] == 'f'
    # skin, relative to a mean tone
    S_ = t == 0; c = np.broadcast_to(srgb('dfdad6'), P.shape).copy(); face = S_ & (Z > -.12) & (ax < .11); g = lambda x, f, z, r: np.exp(-(((ax - x) / r) ** 2 + ((F_ - f) / r) ** 2 + ((Z - z) / r) ** 2)) * face
    red = np.clip(.7 * g(.040, .105, .012, .024) + .7 * g(0, .148, .010, .016) + .5 * ((ax > .074) & (Z < .058) & (F_ < .05)) * face, 0, 1); c = mix(c, srgb('d8a596'), red * .55); c = c * (1 + .14 * (fbm(P, 26, 3, 1) - .5))[..., None]
    if not fem: bz = np.interp(ax, [0, .02, .035, .05, .065, .08], [-.0045, -.006, -.016, -.010, .004, .012]); beard = ss(.006, -.008, Z - bz) * ss(-.110, -.088, Z) * ss(.030, .050, F_) * face; c = mix(c, srgb('9c918b'), beard * {'m1': .25, 'm2': .55, 'm3': .15}[who])
    zu = -.0205 - .30 * np.clip(ax - .010, 0, 1) ** 1.25 * 3.2; zl = -.0375 + 9.0 * ax ** 2; lip = ss(-.0012, .0010, zu - Z) * ss(-.0012, .0012, Z - zl) * (ax < .029) * (F_ > .112) * face; c = mix(c, srgb('c4776a' if fem else 'c49486'), lip * (.9 if fem else .7)); lc = np.exp(-((Z + .0282 + .012 * ax) / .0011) ** 2) * (ax < .030) * (F_ > .112) * face; c = c * (1 - .55 * lc)[..., None]
    zc = np.interp(ax, [.010, .018, .028, .038, .047, .055], [.0555, .0580, .0612, .0632, .0618, .0575]) + (.002 if fem else 0); wd_ = np.interp(ax, [.010, .016, .030, .044, .055], [.0030, .0044, .0040, .0028, .0008]) * (.72 if fem else 1.05); br = ss(1.1, .5, np.abs(Z - zc) / wd_) * ss(.009, .014, ax) * ss(.0565, .050, ax) * (F_ > .07) * face; c = mix(c, srgb('4a3a32'), br * .85)
    e = np.stack([ax - .0329, F_ - .0968, Z - .0437], -1); r = np.linalg.norm(e, axis=2); lid = ss(.0152, .0132, r) * (F_ > .0968) * face; c = mix(c, srgb('2c1d18'), lid * np.where(Z > .0442, .85 if fem else .7, .35)); hm = hair_mask(X, F_, Z) * face; c = mix(c, srgb('5a4b43'), hm * .8)
    # cloth
    TP, BT, SH, HR, BG = t == 2, t == 3, t == 4, t == 1, t == 5; EY = t == 6; cloth = np.broadcast_to(srgb('d9d9d9'), P.shape) * (1 + .15 * ridge + .10 * (big - .5) + .14 * (fine - .5))[..., None]; c = np.where((TP | BG)[..., None], cloth, c); gy = P[..., 2]
    if w.get('coat'):
        fr = (N[..., 1] < -.2) & TP; pl = np.abs(P[..., 0] - .012 - .004 * np.sin(gy * 9)); h -= fr * line(pl, .0016) * .002; c = c * (1 - .55 * fr * line(pl, .0018))[..., None]
        for zz in (.24, .12, .0, -.12): d = np.hypot(P[..., 0] + .012, gy - H - zz); c = mix(c, srgb('3a3634'), fr * ss(.0095, .0085, d)); h += fr * ss(.0095, .0080, d) * .002
        lap = fr * ss(.0, .003, gy - H - .30) * ss(.075, .070, np.abs(P[..., 0])) ; h += lap * .0018; c = c * (1 - .10 * lap)[..., None]
    elif se < .5: c = c * (1 - .18 * TP * line(gy - w['top']['hem'] - .012, .0016))[..., None]
    if who == 'm1': bandm = TP * ss(H - .068, H - .072, gy); rb = np.sin(np.arctan2(P[..., 0], P[..., 1]) * 110); h += bandm * rb * .0006; c = c * (1 - .14 * bandm * (rb < 0))[..., None]
    den = np.broadcast_to(srgb('a9adb3'), P.shape); th = np.exp(-((np.abs(P[..., 0]) - .10) / .05) ** 2) * (N[..., 1] < 0) * ss(H - .12, H - .22, gy) * ss(.40, .55, gy); c = np.where(BT[..., None], mix(den, srgb('f2f2f0'), np.clip(.55 * th + .35 * np.clip(ridge, 0, 1), 0, 1)) * (1 + .12 * (fine - .5) + .10 * np.minimum(ridge, 0))[..., None], c); out_s = np.abs(np.abs(P[..., 0]) - .19) < 0
    sole = SH & (gy < .030); c = np.where(SH[..., None], np.where(sole[..., None], srgb('f0ece2'), srgb('c9c9c9')) * (1 + .3 * (fbm(P, 45, 3, 6) - .5))[..., None], c); st = np.arctan2(X - .006, F_ + .058) if w['hair'] == 'short' else np.arctan2(P[..., 0], -(P[..., 1] - HD[1])); s2 = .6 * vnoise(np.stack([st * 90, gy * 26, st * 0], -1).astype(np.float32), 1, 3) + .4 * vnoise(np.stack([st * 24, gy * 12, st * 0], -1).astype(np.float32), 1, 5); c = np.where(HR[..., None], srgb('e8e2dc') * (.55 + .85 * s2 + .30 * ridge)[..., None], c); h += HR * (s2 - .5) * .0022 + (TP | BT | BG) * (fbm(P, 700, 2, 3) - .5) * .0004
    d3 = P - np.where(P[..., :1] < 0, ec, ec * np.array((-1, 1, 1))); mm = np.hypot(d3[..., 0], d3[..., 2]) * 1000; ec_ = np.where((mm < 2.3)[..., None], srgb('0a0a0a'), np.where((mm < 6.3)[..., None], srgb('5a4632') * (.6 + .6 * vnoise(P, 1800, 4))[..., None], srgb('aea79f'))) * (1 - .62 * ss(-.001, .0065, d3[..., 2]))[..., None]; c = np.where(EY[..., None], ec_, c)
    rough = np.where(EY, .12, rough0) if False else np.where(EY, .12, np.where(S_, .55, np.where(HR, .5, .86))); finish('p_' + who, out, M, np.clip(c, 0, 1), rough, np.clip(np.where(HR, .35 + .65 * ao, ao), 0, 1), height_to_normal(nrm, h, tx), size)
    def level(rat):
        P_ = []
        for r in np.unique(np.round(tags(low)[:, 0])):
            x = copy(low, 'r'); tg = np.round(tags(x)[:, 0]); bm = bmesh.new(); bm.from_mesh(x.data); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[v for v in bm.verts if tg[v.index] != r], context='VERTS'); bm.to_mesh(x.data); bm.free(); n = tris(x); decimate(x, max(12, int(n * rat[int(r)]))); P_.append(x)
        l = join(P_, 'lod'); triangulate(l); smooth(l); return l
    for lv, rat in enumerate((None, (.25, .30, .36, .32, .20, .28, .15), (.055, .075, .12, .11, .06, .08, .05))):
        d = copy(low, 'lod') if rat is None else level(rat); export(d, weights(d), f'{out}/{who}_{lv}.npz'); z_ = dict(np.load(f'{out}/{who}_{lv}.npz')); kd = KDTree(len(d.data.vertices)); cc = coords(d.data); tt = tags(d)[:, 0]; [kd.insert(Vector((-v[1], v[2] - H, -v[0])), i) for i, v in enumerate(cc)]; kd.balance(); z_['region'] = np.array([tt[kd.find(Vector(p))[1]] for p in z_['pos']], np.uint8); np.savez(f'{out}/{who}_{lv}.npz', **z_)

if __name__ == '__main__':
    bundle, wd, who, size = sys.argv[-4:]; out = wd + '/out'; os.makedirs(out, exist_ok=True); t = time.time()
    if who == 'bodies': bodies(bundle, wd)
    else: reset(); person(wd, who, int(size), out)
    print(who, f'{time.time() - t:.0f} s')
