"""Own street furniture in the exact sizes the game collides with. usage: street.py <workdir> <bench|bin|dumpster|pallet|cone|bollard> <size>
x = along, y = up, z = right (metres)."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board import *
WOOD, PAINT, STEEL, RUBBER, BAND = 0, 1, 2, 3, 4
def P_(o, t, tris_): return (o, t, tris_)
def plank(c, s, rng, bev=.004, **k):
    o = box(c, s, bev); q = coords(o.data); a = rng.uniform(-1, 1, 3); q[:, 2] += a[0] * .0016 * np.sin(q[:, 1] * 2.1 + a[1] * 3); set_coords(o.data, q); return o
def tube_(pts, r, n=12): return tube('t', [Vector(B(*p)) for p in pts], r, n)

def bench():
    r = np.random.default_rng(2); L = []; h, d = .44, .52
    for i in range(5): L.append(P_(plank((0, h + .004, -.187 + i * .0935), (2.0, .042, .084), r), WOOD + 10 * i, 60))
    for i in range(3): y = .155 + i * .105; L.append(P_(plank((0, h + y, -.245 - y * .23), (2.0, .086, .032), r), WOOD + 10 * (5 + i), 60))
    for x in (-.82, 0, .82):
        f = [tube_([(x, 0, .20), (x, .05, .205), (x, h - .05, .19), (x, h - .020, .15), (x, h - .020, -.21), (x, h + .10, -.245), (x, h + .44, -.325)], .019, 12), tube_([(x, 0, -.225), (x, .06, -.225), (x, h - .06, -.20), (x, h - .022, -.16)], .019, 12), box((x, .008, 0), (.075, .016, .52), .003)]
        if x: f.append(tube_([(x, h - .01, .235), (x, h + .15, .235), (x, h + .195, .20), (x, h + .20, -.05), (x, h + .195, -.27)], .015, 12))
        for q in f: L.append(P_(q, STEEL, 170))
    L += [P_(box((0, h + .016, .241), (2.008, .016, .040), .003), BAND, 40), P_(box((0, h - .006, .2585), (2.008, .044, .008), .002), BAND, 40)]
    return L, dict(steel='2b2e31', wood=('a8703f', '7c4c28'))
def bin_():
    r = np.random.default_rng(4); L = [P_(box((0, .05, 0), (.64, .10, .64), .008), STEEL, 80), P_(box((0, .43, 0), (.56, .66, .56), .012), STEEL, 90)]
    for s in range(5):
        o = -.224 + s * .112
        for k, sg in enumerate((-1, 1)): L += [P_(plank((o, .43, sg * .299), (.098, .62, .026), r), WOOD + 10 * (s * 4 + k), 44), P_(plank((sg * .299, .43, o), (.026, .62, .098), r), WOOD + 10 * (s * 4 + 2 + k), 44)]
    for sx in (-1, 1):
        for sz in (-1, 1): L.append(P_(box((sx * .272, .87, sz * .272), (.05, .24, .05), .006), STEEL, 40))
    L += [P_(box((0, 1.0, 0), (.66, .055, .66), .014), STEEL, 90), P_(gcyl((0, .74, 0), (0, .775, 0), .235, 32), BAND, 120), P_(gcyl((0, .70, 0), (0, .779, 0), .205, 32), RUBBER, 120)]
    return L, dict(steel='34393a', wood=('9a6638', '6f4424'))
def dumpster():
    L = [P_(box((0, .70, 0), (2.06, 1.12, 1.20), .02), PAINT, 120), P_(box((0, 1.265, 0), (2.18, .075, 1.32), .012), PAINT, 90)]
    for i in range(-2, 3):
        for s in (-1, 1): L.append(P_(box((i * .46, .68, s * .612), (.085, .98, .045), .010), PAINT, 50))
    for s in (-1, 1):
        L += [P_(box((s * 1.045, .70, 0), (.07, .17, 1.02), .010), PAINT, 50), P_(tube_([(s * 1.10, .72, -.34), (s * 1.16, .72, -.30), (s * 1.16, .72, .30), (s * 1.10, .72, .34)], .018, 10), STEEL, 90)]
        for t in (-1, 1): L += [P_(gcyl((s * .84 - .025, .075, t * .47), (s * .84 + .025, .075, t * .47), .073, 24), RUBBER, 80), P_(box((s * .84, .125, t * .47), (.11, .035, .10), .004), STEEL, 40)]
        q = box((s * .53, 1.345, .0), (1.04, .045, 1.30), .016); c = coords(q.data); c[:, 2] += -.055 * (c[:, 0] / .65) * -1 + (.10 * np.clip((c[:, 0] + .6) / 1.2, 0, 1) if s > 0 else 0) + .010 * np.cos(c[:, 1] * 6); set_coords(q.data, c); L.append(P_(q, RUBBER, 70))
    return L, dict(paint='3f5c46', steel='4a4d4f')
def pallet():
    r = np.random.default_rng(7); L = []
    for i in range(7): L.append(P_(plank((0, .134, -.36 + i * .12), (1.2, .020, .095), r, .003), WOOD + 10 * i, 44))
    for i, x in enumerate((-.55, 0, .55)):
        L.append(P_(plank((x, .113, 0), (.10, .020, .80), r, .003), WOOD + 10 * (8 + i), 44))
        for j, z in enumerate((-.35, 0, .35)): L.append(P_(plank((x, .062, z), (.10, .080, .095), r, .003), WOOD + 10 * (12 + i * 3 + j), 44))
    for i, z in enumerate((-.35, 0, .35)): L.append(P_(plank((0, .011, z), (1.2, .020, .095), r, .003), WOOD + 10 * (22 + i), 44))
    return L, dict(wood=('b99a70', '8f6f49'))
def cone():
    n = 40; prof = [(.022, .70), (.030, .70), (.034, .69), (.126, .045), (.136, .040)]; V = [B(r_ * math.cos(2 * math.pi * k / n), y, r_ * math.sin(2 * math.pi * k / n)) for r_, y in prof for k in range(n)]; F = [(j * n + k, j * n + (k + 1) % n, (j + 1) * n + (k + 1) % n, (j + 1) * n + k) for j in range(4) for k in range(n)] + [tuple(range(n))]
    return [P_(mesh('c', V, F), PAINT, 320), P_(box((0, .020, 0), (.38, .040, .38), .012), PAINT, 110)], dict(paint='d8531f', bands=[(.30, .40), (.47, .56)])
def bollard():
    n = 28; prof = [(.0, .92), (.05, .915), (.082, .895), (.095, .86), (.095, .80), (.088, .79), (.088, .70), (.095, .69), (.095, .055), (.128, .045), (.128, 0)]; V = [B(r_ * math.cos(2 * math.pi * k / n), y, r_ * math.sin(2 * math.pi * k / n)) for r_, y in prof for k in range(n)]; F = [(j * n + k, j * n + (k + 1) % n, (j + 1) * n + (k + 1) % n, (j + 1) * n + k) for j in range(len(prof) - 1) for k in range(n)]
    return [P_(mesh('b', V, F), PAINT, 700)], dict(paint='2e3436', bands=[(.70, .79)])

def bollard_y(): L, k = bollard(); return L, dict(k, paint='c79a24')

def make(wd, name, size):
    L, look = {'bench': bench, 'bin': bin_, 'dumpster': dumpster, 'pallet': pallet, 'cone': cone, 'bollard': bollard, 'bollard_y': bollard_y}[name](); out = wd + '/out'; lows, highs = [], []
    for o, t, n in L: c = copy(o, 'l'); decimate(c, n); smooth(c); c.data.set_sharp_from_angle(angle=math.radians(38)); o.data.set_sharp_from_angle(angle=math.radians(38)); smooth(o); lows.append(tag(c, t)); highs.append(o)
    low = join(lows, 'low'); high = join(highs, 'high'); triangulate(low); low.data.set_sharp_from_angle(angle=math.radians(38)); unwrap(low, 60, .006); export(low, rigid(low, 'pelvis'), f'{out}/own_{name}.npz'); ref = high if len(highs) else None
    nrm = bake('NORMAL', low, high, size, .006); ao = bake('AO', low, high, size, .006, 48)[..., 0]; pt = bake('POINTY', low, high, size, .006)[..., 0]
    P, N, M, E = raster(low, size, tags(low)); T = np.round(E[..., 0]); kind = T % 10; idx = np.floor(T / 10); g = G(P); x, y, z = g[..., 0], g[..., 1], g[..., 2]; tx = texel_size(P, M); h = np.zeros((size, size), np.float32); n1 = fbm(P, 6, 4, 2); n2 = fbm(P, 55, 4, 3); n3 = fbm(P, 700, 2, 4); edge = ss(.53, .62, pt + .07 * (n2 - .5)); streak = fbm(np.stack([P[..., 0] * 30, P[..., 1] * 30, P[..., 2] * 2.2], -1).astype(np.float32), 1.0, 4, 6)
    c = np.zeros((size, size, 3), np.float32); rough = np.full((size, size), .6, np.float32); metal = np.zeros((size, size), np.float32)
    wo, pa, st, ru, ba = ((kind == i) & M for i in range(5))
    if wo.any():
        # Grain runs along the longest side of each board; every board has its own piece of wood
        span = np.where(np.abs(z) * 0 + (name == 'bin') * wo, 1, 0); u = np.where(span, y, np.where((name == 'pallet') & (np.isin(idx, (8, 9, 10))), z, x)); q = np.stack([u * 1.5 + idx * 7.3, y * (40 if name != 'bin' else 0) + x * (40 if name == 'bin' else 0) + idx * 3.1, z * 40 + idx * 5.7], -1).astype(np.float32); f = fbm(q, 1.0, 4, 11); ring = np.abs(np.sin((f * 9 + q[..., 2] * .35 + q[..., 1] * .35) * 2.2)); fine = fbm(np.stack([u * 9 + idx, q[..., 1] * 7, q[..., 2] * 7], -1).astype(np.float32), 1.0, 3, 12)
        a, b = look['wood']; tone = .86 + .28 * _r(idx); w = mix(np.broadcast_to(srgb(a), P.shape), srgb(b), np.clip(.65 * ring * .8 + .5 * (fine - .35), 0, 1)) * tone[..., None]; gray = np.clip(.30 + .8 * (n1 - .4), 0, .75) * (.9 if name == 'pallet' else .55); w = mix(w, srgb('8d867a') * (.75 + .5 * fine)[..., None], gray); crack = ss(.76, .84, fine + .16 * ring); w = w * (1 - .55 * crack)[..., None]; c = np.where(wo[..., None], w, c); h += wo * ((fine - .5) * .0011 - crack * .0010 - ring * .0003); rough = np.where(wo, .74, rough)
    for m, key, base in ((pa, 'paint', None), (st, 'steel', None)):
        if not m.any(): continue
        col = np.broadcast_to(srgb(look[key]), P.shape) * (.90 + .20 * n2)[..., None]; col = mix(col, srgb('ffffff') * .5 + srgb(look[key]) * .5, .10 * ss(.5, .8, n1))
        for lo_, hi_ in look.get('bands', []): col = np.where((m & (y > lo_) & (y < hi_))[..., None], srgb('e9e6dc') * (.92 + .1 * n2)[..., None], col)
        scr = ss(.78, .90, vnoise(np.stack([x * 14, y * 420, z * 14], -1).astype(np.float32), 1.0, 8) + .16 * (n2 - .3)); plastic = name == 'cone'; rust = np.clip(edge * (.35 + .9 * n2) + ss(.62, .74, n1 * .5 + n2 * .5 + .10 * streak) * .9, 0, 1) * (0 if plastic else 1); run = ss(.56, .74, streak) * ss(.35, .7, n1) * .45 * (0 if plastic else 1)
        col = mix(col, srgb('57392a') * (.7 + .7 * n3)[..., None], np.clip(rust * .9 + run, 0, 1)); col = mix(col, srgb('9da0a1') if not plastic else srgb('f0b494'), np.clip(edge * (1 - n2) * .8 + scr * .45, 0, 1) * (1 - rust)); col = mix(col, srgb('57503f'), ss(.30, .02, y) * .45 * (.4 + n2)); c = np.where(m[..., None], col, c); rough = np.where(m, .50 + .30 * rust + .1 * n2, rough); metal = np.where(m & ~np.bool_(plastic), np.clip(edge * .5 * (1 - rust), 0, 1), metal); h += m * (rust * (n3 - .5) * .0008 - scr * .0002 + (n3 - .5) * .00012)
    c = np.where(ru[..., None], srgb('26272a') * (.8 + .5 * n2)[..., None], c); c = mix(c, srgb('6f6a5e'), ru * ss(.5, .8, n1) * .35); rough = np.where(ru, .72, rough); h += ru * (n3 - .5) * .0004
    br = ss(.55, .85, vnoise(np.stack([x * 5, y * 900, z * 900], -1).astype(np.float32), 1.0, 9)); c = np.where(ba[..., None], srgb('b4b6b8') * (.78 + .3 * br)[..., None], c); rough = np.where(ba, .30 + .15 * br, rough); metal = np.where(ba, .95, metal)
    c = c * (.55 + .45 * np.clip(ao, 0, 1))[..., None]; finish('own_' + name, out, M, np.clip(c, 0, 1), np.clip(rough, 0, 1), np.clip(ao, 0, 1), height_to_normal(nrm, h, tx), size, np.clip(metal, 0, 1), q=88)
def _r(i): return np.abs(np.sin(i * 12.9898 + 4.1) * 43758.5453) % 1

if __name__ == '__main__':
    wd, n, size = sys.argv[-3:]; reset(); t = time.time(); make(wd, n, int(size)); print(n, f'{time.time() - t:.0f} s')
