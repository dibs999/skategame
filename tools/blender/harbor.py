"""Harbour and promenade: boats, a coaster, containers, fork lift, bollard, kiosk, beach things.
usage: harbor.py <workdir> <name|preview:name> <size>     names: see MAKE
x = along (bow at +x), y = up from the waterline or the ground, z = right (metres)."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board import *
PAINT, SECOND, WHITE, STEEL, RUBBER, WOOD, GLASS, CLOTH, BARE, TOP = range(10)
def P_(o, t, n, lo=None): return (o, t, n, lo)
def pipe(pts, r, n=8):
    if len(pts) == 2 and pts[0][0] == pts[1][0] and pts[0][2] == pts[1][2]: return gcyl(pts[0], pts[1], r, n)
    return tube('t', [Vector(B(*p)) for p in pts], r, n)
def lathe(prof, c=(0, 0, 0), n=28, axis='y'):
    V = []
    for r_, h_ in prof:
        for k in range(n): a = 2 * math.pi * k / n; q = (r_ * math.cos(a), h_, r_ * math.sin(a)); q = q if axis == 'y' else (q[0], q[2], q[1]) if axis == 'z' else (q[1], q[0], q[2]); V.append(B(q[0] + c[0], q[1] + c[1], q[2] + c[2]))
    F = [(j * n + k, j * n + (k + 1) % n, (j + 1) * n + (k + 1) % n, (j + 1) * n + k) for j in range(len(prof) - 1) for k in range(n)] + [tuple(range(n)), tuple(range((len(prof) - 1) * n, len(prof) * n))]; return mesh('l', V, F)
def hull(x0, x1, beam, sheer, keel, full=.5, nx=48, nu=14, rake=0., flare=0.):
    """Loft from stern to bow. beam, sheer, keel: functions of t in 0..1; full: small = boxy sections"""
    V, F = [], []
    for i in range(nx + 1):
        t = i / nx; b, s, k = beam(t), sheer(t), keel(t)
        for sg in (1, -1):
            for j in range(nu + 1):
                u = j / nu; y = k + (s - k) * u ** (1 + 1.2 * full); z = b * (np.sin(u ** full * math.pi / 2) if full < 1 else u) * (1 + flare * t ** 3 * (u - .7)); V.append(B(x0 + (x1 - x0) * t + rake * t ** 6 * (u - .5), y, sg * z))
    m = nu + 1; at = lambda i, sg, j: i * 2 * m + sg * m + j
    for i in range(nx):
        for sg in (0, 1):
            for j in range(nu): F.append((at(i, sg, j), at(i + 1, sg, j), at(i + 1, sg, j + 1), at(i, sg, j + 1)))
    F.append(tuple(at(0, 0, j) for j in range(m)) + tuple(at(0, 1, j) for j in range(m - 1, 0, -1))); return mesh('hull', V, F)
def planking(x0, x1, beam, level, inset, nx=40, t1=.985):
    V, F = [], []
    for i in range(nx + 1):
        t = t1 * i / nx; b = max(beam(t) - inset, .01)
        for z in (-b, 0, b): V.append(B(x0 + (x1 - x0) * t, level(t) + (.03 if z == 0 else 0), z))
    for i in range(nx): F += [(i * 3, i * 3 + 1, i * 3 + 4, i * 3 + 3), (i * 3 + 1, i * 3 + 2, i * 3 + 5, i * 3 + 4)]
    o = mesh('deck', V, F); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .04; m.offset = 0; apply_mods(o); return o
def taper(o, fx=0., fz=0., rake=0.):
    """Pulls the upper edge of a box in and leans it back"""
    q = coords(o.data); y = q[:, 2]; k = (y - y.min()) / max(np.ptp(y), 1e-6); cx, cz = q[:, 1].mean(), q[:, 0].mean(); q[:, 1] = cx + (q[:, 1] - cx) * (1 - fx * k) + rake * k; q[:, 0] = cz + (q[:, 0] - cz) * (1 - fz * k); set_coords(o.data, q); return o

def yacht():
    r = np.random.default_rng(3); beam = lambda t: 1.72 * np.interp(t, [0, .2, .45, .7, .88, .97, 1], [.62, .88, 1, .82, .42, .12, .012]); sheer = lambda t: 1.02 + .34 * t ** 2; keel = lambda t: -.42 * math.sin(math.pi * min(1, .12 + t * .92)) - .05
    L = [P_(hull(-5.2, 5.4, beam, sheer, keel, .62, rake=.5), WHITE, 700), P_(planking(-5.2, 5.35, beam, lambda t: sheer(t) - .06, .03), WOOD, 160)]
    L += [P_(taper(box((.9, 1.42, 0), (4.3, .62, 2.05), .10), .16, .22, -.10), WHITE, 160), P_(taper(box((2.55, 1.30, 0), (1.5, .30, 1.35), .08), .3, .25, -.1), WHITE, 90)]
    for s in (-1, 1): L += [P_(taper(box((.75, 1.49, s * .965), (2.7, .20, .05), .02), .06, 0, -.03), GLASS, 40), P_(box((-3.0, 1.22, s * .98), (2.9, .30, .16), .04), WHITE, 60), P_(box((-3.1, 1.14, s * .74), (2.5, .05, .42), .01), WOOD + 10 * (s + 2), 24)]
    L += [P_(box((-1.33, 1.42, 0), (.05, .52, .62), .01), WOOD + 10, 16), P_(box((-3.0, .955, 0), (3.0, .02, 1.0), .004), WOOD + 40, 12), P_(box((1.9, 1.77, 0), (.62, .05, .62), .015), GLASS, 24), P_(box((-4.35, 1.35, 0), (.18, .55, .22), .03), WHITE, 40), P_(lathe([(.34, -.012), (.36, 0), (.34, .012)], (-4.22, 1.62, 0), 28, 'x'), BARE, 90)]
    L += [P_(pipe([(.85, 1.7, 0), (.85, 7, 0), (.83, 13.3, 0)], .070, 10), BARE, 60), P_(pipe([(.80, 2.62, 0), (-3.6, 2.52, 0)], .055, 10), BARE, 40)]
    n = 26; Pt = []; sail = [(.05, 0)] + [(.13 + .055 * (1 - k / n) + .022 * r.uniform(), k / n) for k in range(n + 1)] + [(.04, 1.0)]
    o = lathe([(a, b * 4.2) for a, b in sail], (0, 0, 0), 14, 'x'); q = coords(o.data); q[:, 1] += 3.5 * 1.0; q[:, 2] += 2.80 - H * 0 - .10 * 0 - q[:, 2] * .0; set_coords(o.data, q); L.append(P_(o, CLOTH, 260))
    L += [P_(pipe([(5.15, 1.38, 0), (.92, 12.9, 0)], .040, 7), CLOTH, 30), P_(pipe([(-5.1, 1.1, 0), (.80, 13.2, 0)], .009, 4), STEEL, 10)]
    for s in (-1, 1): L += [P_(pipe([(.6, 1.15, s * 1.62), (.85, 7.2, s * .95), (.85, 13.0, 0)], .009, 4), STEEL, 20), P_(pipe([(.85, 7.2, 0), (.80, 7.2, s * .95)], .028, 6), BARE, 14)]
    for s in (-1, 1):
        top = []
        for t in np.linspace(.05, .95, 9): b = beam(t) - .07; x = -5.2 + 10.6 * t; L.append(P_(pipe([(x, sheer(t) - .05, s * b), (x, sheer(t) + .58, s * b)], .013, 5), BARE, 12)); top.append((x, sheer(t) + .58, s * b))
        L += [P_(pipe(top, .009, 4), BARE, 60), P_(pipe([(a, b - .28, c) for a, b, c in top], .006, 3), BARE, 40)]
        for x in (-2.6, 0., 2.2): t = (x + 5.2) / 10.6; L.append(P_(lathe([(.02, .30), (.10, .24), (.115, 0), (.10, -.24), (.02, -.30)], (x, .52, s * (beam(t) + .06)), 12), CLOTH + 20, 60))
    L.append(P_(pipe([(4.6, sheer(.93) + .58, -.62), (5.45, 1.98, -.16), (5.45, 1.98, .16), (4.6, sheer(.93) + .58, .62)], .016, 6), BARE, 60)); return L, dict(second='1f3a5c', cloth='27466e', wood=('b08a5c', '86643e'), glass='14191d')
def cruiser():
    beam = lambda t: 1.30 * np.interp(t, [0, .35, .65, .85, .96, 1], [.94, 1, .90, .56, .20, .02]); sheer = lambda t: .82 + .42 * t ** 1.6; keel = lambda t: -.30 + .24 * t ** 4
    L = [P_(hull(-3.7, 3.9, beam, sheer, keel, .50, rake=.6, flare=.35), WHITE, 620), P_(planking(-3.7, 3.85, beam, lambda t: sheer(t) - .05, .03), WHITE + 10, 110), P_(taper(box((1.0, 1.32, 0), (2.9, .52, 1.75), .10), .22, .20, -.10), WHITE, 140), P_(taper(box((-.02, 1.74, 0), (1.1, .46, 1.55), .03), .50, .18, -.36), GLASS, 60), P_(box((-1.7, .86, 0), (2.7, .03, 1.7), .005), WOOD, 12)]
    for s in (-1, 1): L += [P_(box((-1.5, 1.02, s * .92), (2.5, .36, .14), .04), WHITE, 50), P_(box((-1.15, 1.08, s * .42), (.52, .42, .50), .07), CLOTH, 70), P_(taper(box((1.3, 1.34, s * .81), (1.4, .17, .05), .02), .08, 0, -.04), GLASS, 30), P_(pipe([(-2.3, 1.1, s * 1.0), (-2.25, 2.0, s * .92), (-2.0, 2.25, s * .75), (-2.0, 2.25, 0)], .035, 8), BARE, 70), P_(taper(box((-4.02, .72, s * .42), (.44, .72, .36), .08), .2, .2, .06), RUBBER, 90), P_(box((-4.0, .10, s * .42), (.16, .8, .10), .03), RUBBER, 30)]
    L += [P_(box((-2.9, 1.05, 0), (.62, .40, 1.7), .08), CLOTH, 70), P_(pipe([(2.4, 1.08, -.95), (3.75, 1.70, -.12), (3.75, 1.70, .12), (2.4, 1.08, .95)], .016, 6), BARE, 50)]; return L, dict(second='a5362c', cloth='d8d2c4', wood=('b08a5c', '86643e'), glass='151b20')
def tug():
    beam = lambda t: 2.75 * np.interp(t, [0, .12, .4, .75, .9, 1], [.70, .92, 1, .90, .58, .05]); sheer = lambda t: 1.35 + 1.25 * t ** 2.2; keel = lambda t: -.8 + .3 * t ** 5
    L = [P_(hull(-8.2, 8.4, beam, sheer, keel, .42, rake=.4, flare=.25), PAINT, 700), P_(planking(-8.2, 8.3, beam, lambda t: sheer(t) - .62, .08), TOP, 120)]
    L += [P_(box((1.3, 2.20, 0), (6.4, 1.9, 3.3), .06), WHITE, 90), P_(taper(box((2.3, 4.15, 0), (3.2, 2.1, 2.9), .08), .10, .08), WHITE, 90), P_(box((2.2, 5.27, 0), (3.9, .12, 3.4), .04), SECOND, 50), P_(box((1.2, 3.18, 0), (6.8, .08, 3.6), .02), SECOND, 40)]
    for x in np.linspace(1.2, 3.3, 3): L += [P_(box((x, 4.45, s * 1.40), (.62, .72, .10), .02), GLASS, 24) for s in (-1, 1)]
    for z in (-.92, 0, .92): L.append(P_(box((3.80, 4.45, z), (.14, .72, .78), .02), GLASS, 24))
    for x in (-.8, .5, 1.8, 3.1): L += [P_(lathe([(.17, -.02), (.17, .03)], (x, 2.35, s * 1.65), 18, 'z'), GLASS, 40) for s in (-1, 1)]
    L += [P_(taper(box((-1.0, 4.1, 0), (1.3, 2.0, 1.2), .12), .12, .12, -.1), SECOND, 80), P_(lathe([(.18, 5.0), (.18, 5.5), (.15, 5.5), (.15, 5.1)], (-1.1, 0, 0), 14), RUBBER, 60), P_(pipe([(2.0, 5.3, 0), (2.0, 8.6, 0)], .06, 8), STEEL, 30), P_(pipe([(2.0, 7.3, -.9), (2.0, 7.3, .9)], .035, 6), STEEL, 20), P_(box((2.0, 6.6, 0), (.25, .12, 1.5), .03), WHITE, 30)]
    L += [P_(lathe([(.42, -.7), (.42, -.6), (.2, -.6), (.2, .6), (.42, .6), (.42, .7)], (-4.2, 1.5, 0), 20, 'z'), STEEL, 120), P_(box((-4.2, 1.05, 0), (1.3, .5, 1.9), .04), STEEL, 40), P_(pipe([(-6.5, .9, -1.4), (-6.5, 1.9, -1.4), (-6.5, 1.9, 1.4), (-6.5, .9, 1.4)], .09, 10), PAINT, 60)]
    for s in (-1, 1):
        for x in np.linspace(-6.4, 5.6, 8): t = (x + 8.2) / 16.6; L.append(P_(lathe([(.18, -.13), (.36, -.13), (.42, 0), (.36, .13), (.18, .13)], (x, sheer(t) - .72, s * (beam(t) + .10)), 18, 'z'), RUBBER, 90))
        L.append(P_(pipe([(x, sheer((x + 8.2) / 16.6) + .06, s * (beam((x + 8.2) / 16.6) + .01)) for x in np.linspace(-8, 8.1, 24)], .09, 8), RUBBER, 170))
    return L, dict(paint='1f2f35', second='c8571f', top='6d3a2e', steel='4b4f50', glass='151b20')
def ship():
    """Coaster, 92 m: hull with forecastle, hatches and two deck cranes. The house is a model of its own"""
    beam = lambda t: 7.0 * np.interp(t, [0, .06, .16, .78, .88, .95, 1], [.80, .93, 1, 1, .78, .42, .03]); sheer = lambda t: 5.2 + 2.6 * float(ss(.80, .90, t)) + .5 * float(ss(.16, .10, t)); keel = lambda t: -1.4 + .2 * t ** 8
    L = [P_(hull(-46, 46, beam, sheer, keel, .20, nx=90, nu=16, rake=5., flare=.55), PAINT, 1500), P_(planking(-46, 45.5, beam, lambda t: sheer(t) - 1.0, .12, 70), TOP, 260)]
    for x in (-18, 0, 18): L += [P_(box((x, 5.0, 0), (15.0, 1.5, 10.6), .05), SECOND, 50), P_(box((x, 5.85, 0), (15.3, .22, 11.0), .05), SECOND + 10, 50)]
    for x in (-9, 9):
        L += [P_(lathe([(1.0, 4.2), (1.0, 11.0), (1.25, 11.0), (1.25, 11.4)], (x, 0, -5.0), 20), WHITE, 90), P_(box((x, 12.4, -5.0), (2.3, 2.2, 2.1), .10), WHITE, 50), P_(taper(box((x + 6.6, 12.35, -5.0), (12.4, .7, .8), .05), 0, 0), WHITE, 40), P_(box((x + 1.25, 12.6, -5.0), (.1, 1.0, 1.2), .02), GLASS, 16), P_(pipe([(x, 15.0, -5.0), (x + 12.5, 12.8, -5.0)], .05, 5), STEEL, 14), P_(box((x - .4, 14.2, -5.0), (.3, 1.7, .5), .04), WHITE, 20)]
    L += [P_(pipe([(38, 6.8, 0), (38, 14.5, 0)], .22, 10), WHITE, 40), P_(pipe([(38, 12.5, -1.6), (38, 12.5, 1.6)], .10, 8), WHITE, 24)]
    for s in (-1, 1): L += [P_(lathe([(.45, -.6), (.45, .6)], (41, 7.3, s * 1.6), 16, 'z'), STEEL, 50), P_(box((40.6, 5.6, s * 3.55), (1.5, 1.7, .5), .15), STEEL, 50)]
    return L, dict(paint='22384f', second='7a3428', top='6a3a30', steel='3c4042', glass='151b20')
def house():
    """Bridge, cabins and funnel of the coaster, stands on its deck at y = 0"""
    L = [P_(box((0, 2.6, 0), (9.6, 5.2, 12.4), .08), WHITE, 60), P_(box((.4, 6.6, 0), (8.2, 2.8, 11.2), .08), WHITE, 60), P_(box((.8, 9.3, 0), (7.0, 2.7, 10.4), .08), WHITE, 60), P_(taper(box((1.4, 12.0, 0), (5.6, 2.7, 9.6), .08), -.06, -.02), WHITE, 60)]
    for y, d, w in ((5.25, 10.4, 13.6), (8.02, 9.2, 12.8), (10.70, 8.0, 14.2), (13.42, 6.4, 10.6)): L.append(P_(box((.4, y, 0), (d, .14, w), .03), WHITE + 10, 40))
    for y, x1, w in ((1.9, 4.85, 5), (3.9, 4.85, 5), (6.7, 4.55, 5), (9.3, 4.35, 4)):
        for k in range(w): z = (k - (w - 1) / 2) * 2.1; L.append(P_(box((x1, y, z), (.10, .80, .95), .04), GLASS, 18))
        for k in range(3): L += [P_(box((-2.6 + k * 2.7, y, s * {1.9: 6.22, 3.9: 6.22, 6.7: 5.62, 9.3: 5.22}[y]), (.95, .80, .10), .04), GLASS, 18) for s in (-1, 1)]
    for k in range(9): L.append(P_(box((4.30, 12.35, (k - 4) * 1.02), (.12, 1.15, .90), .03), GLASS, 18))
    for s in (-1, 1): L += [P_(box((1.4 + (k - 1) * 1.6, 12.35, s * 4.88), (1.4, 1.15, .12), .03), GLASS, 18) for k in range(3)]
    L += [P_(taper(box((-3.6, 11.4, 0), (3.0, 5.2, 4.2), .3), .12, .12, -.3), SECOND, 90)] + [P_(gcyl((-3.9, 13.8, z), (-4.1, 15.2, z), .28, 14), RUBBER, 40) for z in (-.8, .8)] + [P_(pipe([(1.0, 13.4, 0), (1.0, 19.5, 0)], .16, 8), WHITE, 24), P_(pipe([(1.0, 17.0, -2.2), (1.0, 17.0, 2.2)], .08, 6), WHITE, 20), P_(box((1.4, 15.6, 0), (.4, .25, 3.2), .05), WHITE, 24), P_(lathe([(.05, 14.4), (.7, 14.6), (.7, 15.2), (.05, 15.8)], (-.6, 0, 3.0), 16), WHITE, 60)]
    for s in (-1, 1):
        L += [P_(lathe([(.1, -3.3), (.85, -2.4), (1.05, 0), (.85, 2.4), (.1, 3.3)], (-1.2, 6.5, s * 7.0), 14, 'x'), CLOTH, 110), P_(pipe([(-3.4, 5.4, s * 6.2), (-3.4, 8.3, s * 6.4), (-3.4, 8.3, s * 7.2)], .10, 6), WHITE, 30), P_(pipe([(1.0, 5.4, s * 6.2), (1.0, 8.3, s * 6.4), (1.0, 8.3, s * 7.2)], .10, 6), WHITE, 30)]
        for y, x0, x1, z in ((5.32, -4.7, 5.5, 6.75), (8.1, -4.1, 4.9, 6.35), (10.78, -3.5, 4.3, 7.05)):
            for h_ in (.55, 1.05): L.append(P_(pipe([(x0, y + h_, s * z), (x1, y + h_, s * z), (x1, y + h_, 0)], .035, 4), WHITE, 20))
            L += [P_(pipe([(x, y, s * z), (x, y + 1.05, s * z)], .03, 4), WHITE, 8) for x in np.linspace(x0, x1, 7)]
    return L, dict(second='c8571f', cloth='d8641e', glass='171e24')
def container(kind=0):
    """12.0 x 2.6 x 2.5 m, corrugated; paint is grey, the game tints it"""
    L = []; xs = np.arange(-5.86, 5.861, .035); prof = lambda x: .018 * np.clip(np.abs(((x / .28) % 1) - .5) * 4 - 1, -.7, .7) / .7
    for s in (-1, 1):
        V = [B(x, y, s * (1.205 + prof(x))) for x in xs for y in (.14, 2.46)]; F = [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(len(xs) - 1)]; o = mesh('side', V, F, False); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .01; apply_mods(o); L.append(P_(o, PAINT, 0, box((0, 1.3, s * 1.205), (11.72, 2.32, .02), 0)))
    V = [B(x, 2.555 + prof(x) * .5, z) for x in xs for z in (-1.17, 1.17)]; F = [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(len(xs) - 1)]; o = mesh('roof', V, F, False); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .01; apply_mods(o); L.append(P_(o, PAINT, 0, box((0, 2.555, 0), (11.72, .02, 2.34), 0)))
    zs = np.arange(-1.12, 1.121, .03); V = [B(-5.90 + prof(z), y, z) for z in zs for y in (.14, 2.46)]; F = [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(len(zs) - 1)]; o = mesh('end', V, F, False); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .01; apply_mods(o); L.append(P_(o, PAINT, 0, box((-5.90, 1.3, 0), (.02, 2.32, 2.24), 0)))
    for s in (-1, 1):
        L.append(P_(box((5.90, 1.31, s * .575), (.05, 2.26, 1.12), .012), PAINT, 24))
        for y in (.07, 2.53): L.append(P_(box((0, y, s * 1.19), (11.8, .13, .11), .012), PAINT, 20))
        for x in (-5.93, 5.93): L.append(P_(box((x, 1.3, s * 1.17), (.13, 2.36, .15), .012), PAINT, 20))
        for z in (.30, .84): L += [P_(gcyl((5.95, .16, s * z), (5.95, 2.44, s * z), .022, 8), BARE, 18), P_(box((5.96, 1.02, s * (z - .10)), (.03, .05, .26), .006), BARE, 12)] + [P_(box((5.945, y, s * z), (.04, .09, .11), .006), STEEL, 12) for y in (.28, 2.32)]
    for x in (-5.93, 5.93): L += [P_(box((x, y, 0), (.12, .14, 2.3), .012), PAINT, 20) for y in (.07, 2.53)] + [P_(box((x, y, s * 1.16), (.17, .118, .18), .012), STEEL, 24) for y in (.059, 2.541) for s in (-1, 1)]
    return L, dict(paint='9c9c99', steel='8f8f8c', name=('NORDKAI', 'FLUTLINE')[kind], code=('NKVU 318 204 7', 'FLTU 552 019 3')[kind])
def container_b(): return container(1)
def forklift():
    L = [P_(taper(box((-.75, .72, 0), (1.35, .78, 1.12), .10), .14, .05, .06), PAINT, 160), P_(box((.10, .52, 0), (.95, .34, 1.10), .04), PAINT, 60), P_(box((.42, .92, 0), (.22, .70, 1.0), .05), PAINT, 50), P_(box((-1.30, .62, 0), (.34, .80, 1.10), .12), STEEL, 110), P_(box((-.42, 1.16, 0), (.52, .14, .52), .05), RUBBER, 60), P_(taper(box((-.72, 1.46, 0), (.14, .52, .50), .05), 0, .1, -.06), RUBBER, 60)]
    for s in (-1, 1):
        L += [P_(pipe([(.42, 1.2, s * .48), (.22, 2.16, s * .48), (-1.05, 2.16, s * .48), (-1.18, 1.1, s * .48)], .032, 8), RUBBER, 80), P_(box((.86, 1.22, s * .32), (.10, 2.30, .09), .01), STEEL, 24), P_(box((.93, 1.22, s * .25), (.07, 2.28, .07), .01), STEEL, 20), P_(box((1.60, .07, s * .26), (1.12, .045, .12), .012), BARE, 24), P_(box((1.03, .32, s * .26), (.05, .55, .12), .01), BARE, 20)]
        for x, r_ in ((.50, .33), (-1.02, .26)): L += [P_(lathe([(r_ * .55, -.13), (r_ * .93, -.13), (r_, -.09), (r_, .09), (r_ * .93, .13), (r_ * .55, .13)], (x, r_, s * .50), 24, 'z'), RUBBER, 150), P_(lathe([(.04, .05), (r_ * .55, .05), (r_ * .55, -.05), (.04, -.05)], (x, r_, s * .57), 16, 'z'), WHITE, 60)]
        L.append(P_(lathe([(.02, .06), (.07, .05), (.07, -.02)], (.52, 1.42, s * .42), 12, 'x'), WHITE, 40))
    L += [P_(pipe([(x, 2.16, -.48), (x, 2.16, .48)], .020, 6), RUBBER, 14) for x in np.linspace(-.95, .15, 6)] + [P_(box((1.02, y, 0), (.05, .07, .80), .01), STEEL, 20) for y in (.45, .85, 1.25)] + [P_(gcyl((.88, .3, 0), (.88, 2.2, 0), .035, 10), BARE, 30), P_(lathe([(.16, -.010), (.175, 0), (.16, .010)], (.20, 1.36, 0), 20, 'x'), RUBBER, 60)]; return L, dict(paint='d69a1c', steel='2c2f31')
def poller():
    return [P_(lathe([(.30, 0), (.30, .05), (.20, .07), (.165, .16), (.155, .34), (.175, .42), (.24, .47), (.25, .53), (.20, .58), (.05, .60)]), PAINT, 420), P_(lathe([(.03, -.40), (.075, -.38), (.085, -.20), (.10, 0), (.085, .20), (.075, .38), (.03, .40)], (0, .50, 0), 14, 'z'), PAINT, 130)] + [P_(lathe([(.03, .05), (.03, .075)], (.245 * math.cos(a), 0, .245 * math.sin(a)), 6), STEEL, 16) for a in np.arange(.4, 6.6, math.pi / 3)], dict(paint='2b3033', steel='6f7173', head='c79a24')
def lounger():
    r = np.random.default_rng(9); L = []
    for i in range(12): L.append(P_(box((-.28 + i * .095, .335, 0), (.080, .022, .60), .004), WOOD + 10 * i, 20))
    for i in range(7): d = i * .095; L.append(P_(box((-.40 - d * .80, .36 + d * .60, 0), (.066, .055, .60), .004), WOOD + 10 * (12 + i), 20))
    for s in (-1, 1):
        L += [P_(box((.16, .295, s * .27), (1.30, .06, .045), .006), WOOD + 200, 20), P_(pipe([(-.36, .33, s * .27), (-.95, .77, s * .27)], .022, 6), WOOD + 210, 20)]
        for x in (-.40, .72): L.append(P_(box((x, .14, s * .27), (.06, .28, .05), .006), WOOD + 220, 16))
    L.append(P_(box((.05, .372, 0), (1.25, .05, .54), .022), CLOTH, 60)); o = box((-.665, .600, 0), (.76, .05, .54), .022); q = coords(o.data); c = q.mean(0); a = .643; y, z = q[:, 1] - c[1], q[:, 2] - c[2]; q[:, 1] = c[1] + y * math.cos(a) - z * math.sin(a); q[:, 2] = c[2] + y * math.sin(a) + z * math.cos(a); set_coords(o.data, q); L.append(P_(o, CLOTH, 60)); return L, dict(cloth='dcd6c8', wood=('b48c5e', '8a6843'))
def surfboard():
    n = 40; V, F = [], []
    for i in range(n + 1):
        t = i / n; w = .27 * math.sin(math.pi * t) ** .55 * (1 - .22 * (t - .45)) + .004; th = .032 * math.sin(math.pi * t) ** .5 + .003; x = .13 * (2 * t - 1) ** 2 * (1 if t > .5 else .4)
        for k in range(12): a = 2 * math.pi * k / 12; V.append(B(x + th * math.sin(a), .02 + 1.98 * t, w * math.cos(a)))
    F = [(j * 12 + k, j * 12 + (k + 1) % 12, (j + 1) * 12 + (k + 1) % 12, (j + 1) * 12 + k) for j in range(n) for k in range(12)] + [tuple(range(12)), tuple(range(n * 12, n * 12 + 12))]; return [P_(mesh('b', V, F), WHITE, 300)] + [P_(box((-.09, .24, z), (.10, .15, .008), .003), RUBBER, 16) for z in (-.09, 0, .09)], dict()
def buoy():
    L = [P_(lathe([(.2, -.5), (.95, -.3), (1.05, 0), (1.05, .35), (.9, .45), (.1, .5)]), PAINT, 300), P_(lathe([(.02, 2.76), (.13, 2.76), (.16, 2.95), (.10, 3.10), (.02, 3.12)]), GLASS, 70), P_(lathe([(.34, 2.70), (.34, 2.78), (.05, 2.80)]), PAINT, 50)]
    for k in range(4): a = math.pi / 4 + k * math.pi / 2; b = a + math.pi / 2; p = lambda a, y: ((.72 - .16 * (y - .45)) * math.cos(a), y, (.72 - .16 * (y - .45)) * math.sin(a)); L += [P_(pipe([p(a, .45), p(a, 2.72)], .035, 6), PAINT, 20), P_(pipe([p(a, .5), p(b, 1.6)], .02, 5), PAINT, 12), P_(pipe([p(b, 1.6), p(a, 2.7)], .02, 5), PAINT, 12), P_(pipe([p(a, 1.6), p(b, 1.6)], .02, 5), PAINT, 12)]
    return L, dict(paint='b5382b', glass='d8c07a')
def kiosk():
    """3.4 x 2.4 m with a hatch at +z, awning and a board on the roof"""
    r = np.random.default_rng(5); L = [P_(box((0, .06, 0), (3.5, .12, 2.5), .02), STEEL, 30), P_(box((0, .60, -.02), (3.3, .98, 2.26), .02), PAINT, 40), P_(box((0, 2.72, 0), (3.7, .14, 2.7), .03), WHITE, 40), P_(box((0, 1.72, -1.10), (3.3, 1.86, .10), .01), PAINT, 30)]
    for s in (-1, 1): L += [P_(box((s * 1.60, 1.72, -.02), (.10, 1.86, 2.26), .01), PAINT, 30), P_(box((s * 1.60, 1.72, 1.09), (.14, 1.90, .14), .02), WHITE, 24)]
    for i in range(16): L.append(P_(box((-1.545 + i * .206, .60, 1.125), (.185, .92, .03), .005), WOOD + 10 * i, 16))
    L += [P_(box((0, 1.12, 1.20), (3.5, .06, .52), .015), WOOD + 200, 24), P_(box((0, 1.80, -.98), (2.9, .04, .24), .005), WOOD + 210, 16), P_(box((0, 2.20, -.98), (2.9, .04, .24), .005), WOOD + 220, 16)]
    for y in (1.82, 2.22):
        for k in range(11): h_ = r.uniform(.12, .22); L.append(P_(lathe([(.045, 0), (.05, .02), (.05, h_ * .7), (.022, h_ * .85), (.022, h_)], (-1.3 + k * .26, y, -.96), 8), (GLASS, SECOND, WHITE, CLOTH + 30)[k % 4], 30))
    V = [B(x, 2.58 - .42 * t, 1.10 + 1.25 * t) for x in np.linspace(-1.75, 1.75, 29) for t in (0, 1)] ; F = [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(28)]; o = mesh('aw', V, F); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .02; apply_mods(o); L.append(P_(o, CLOTH, 60)); V = [B(x, y, 2.35) for x in np.linspace(-1.75, 1.75, 57) for y in (2.16, 1.96 - .05 * abs(math.sin(x / .25 * math.pi)))]; F = [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(56)]; o = mesh('fr', V, F); m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = .015; apply_mods(o); L.append(P_(o, CLOTH, 120))
    for s in (-1, 1): L.append(P_(pipe([(s * 1.70, 1.80, 1.14), (s * 1.70, 2.17, 2.30)], .016, 6), BARE, 14))
    L += [P_(box((0, 3.10, .95), (2.6, .62, .10), .02), SECOND, 30)] + [P_(box((x, 2.86, .85), (.06, .30, .06), .005), STEEL, 12) for x in (-1.1, 1.1)] + [P_(box((-.95, 1.36, .75), (.55, .42, .50), .05), BARE, 60), P_(lathe([(.10, 0), (.13, .02), (.10, .30), (.11, .34)], (.75, 1.15, .95), 14), WHITE, 50)]
    return L, dict(paint='2f6d6b', second='1f2a2c', cloth='e3ddd0', stripe='b8432f', steel='54585a', wood=('b48c5e', '8a6843'), glass='3a2a18', sign='KAFFEE + EIS')

MAKE = dict(yacht=yacht, cruiser=cruiser, tug=tug, ship=ship, house=house, container=container, container_b=container_b, forklift=forklift, poller=poller, lounger=lounger, surfboard=surfboard, buoy=buoy, kiosk=kiosk)
BIG = dict(ship=.10, house=.05, tug=.03, yacht=.02, cruiser=.02, container=.05, container_b=.05, kiosk=.02)
def _r(i): return np.abs(np.sin(i * 12.9898 + 4.1) * 43758.5453) % 1
def text(img, m, txt, u, v, col, font='ui_display.otf', px=160): s = stamp(text_mask(txt, font, px), u, v) * m; return mix(img, srgb(col), s)

def make(wd, name, size):
    L, look = MAKE[name](); out = wd + '/out'; lows, highs = [], []; ext = BIG.get(name, .008)
    for o, t, n, lo in L:
        c = lo or copy(o, 'l')
        if n and not lo: decimate(c, n)
        for q in (c, o): smooth(q); q.data.set_sharp_from_angle(angle=math.radians(38))
        lows.append(tag(c, t)); highs.append(o)
    low = join(lows, 'low'); high = join(highs, 'high'); triangulate(low); low.data.set_sharp_from_angle(angle=math.radians(38)); unwrap(low, 60, .004); export(low, rigid(low, 'pelvis'), f'{out}/own_{name}.npz')
    nrm = bake('NORMAL', low, high, size, ext); ao = bake('AO', low, high, size, ext, 32, reach=.25 if name not in BIG else 1.2)[..., 0]; pt = bake('POINTY', low, high, size, ext)[..., 0]
    P, N, M, E = raster(low, size, tags(low)); T = np.round(E[..., 0]); kind = T % 10; idx = np.floor(T / 10); g = G(P); x, y, z = g[..., 0], g[..., 1], g[..., 2]; gn = np.stack([-N[..., 1], N[..., 2], -N[..., 0]], -1); tx = texel_size(P, M, .02 if name not in BIG else .4); scale = np.clip(np.ptp(x[M]) / 6, 1, 8); h = np.zeros((size, size), np.float32)
    n0 = fbm(P, 1.6 / scale, 3, 1); n1 = fbm(P, 6 / scale ** .7, 4, 2); n2 = fbm(P, 55 / scale ** .7, 4, 3); n3 = fbm(P, 500 / scale, 2, 4); edge = ss(.53, .62, pt + .07 * (n2 - .5)); streak = fbm(np.stack([P[..., 0] * 18 / scale ** .5, P[..., 1] * 18 / scale ** .5, P[..., 2] * 1.2], -1).astype(np.float32), 1.0, 4, 6)
    c = np.zeros((size, size, 3), np.float32); rough = np.full((size, size), .6, np.float32); metal = np.zeros((size, size), np.float32); K = [(kind == i) & M for i in range(10)]; full = lambda k: np.broadcast_to(srgb(k), P.shape)
    def put(m, col, r_, me=0.):
        nonlocal c, rough, metal; c = np.where(m[..., None], col, c); rough = np.where(m, r_, rough); metal = np.where(m, me, metal)
    def painted(m, col, rust=1., gloss=.46):
        nonlocal h; col = col * (.92 + .10 * n0 + .08 * n2)[..., None]; ru = np.clip(edge * (.25 + .9 * n2) + ss(.64, .74, n1 * .5 + n2 * .5 + .10 * streak) * .9, 0, 1) * rust; run = ss(.55, .74, streak) * ss(.40, .7, n1) * .42 * rust * (np.abs(gn[..., 1]) < .6); col = mix(col, srgb('5e3b28') * (.7 + .7 * n3)[..., None], np.clip(ru * .85 + run, 0, 1)); h += m * ru * (n3 - .5) * .0010 * scale; put(m, col, gloss + .32 * ru + .08 * n2, 0.)
    ship_ = name in ('ship', 'tug'); sheer_y = y
    if K[PAINT].any():
        col = full(look['paint']).copy()
        if ship_: wl = ss(.55, .60, y) if name == 'ship' else ss(.32, .35, y); col = mix(full('7c2f26'), col, wl); col = mix(col, srgb('d9d6cc'), (ss(.55, .58, y) * ss(.90, .87, y)) if name == 'ship' else ss(.32, .34, y) * ss(.46, .44, y))
        if name == 'poller': col = np.where((y > .42)[..., None], srgb(look['head']), col)
        if name == 'buoy': col = np.where(((y > .95) & (y < 1.6))[..., None], srgb('e6e2d8'), col)
        if name.startswith('container'):
            for s in (-1, 1):
                sd = K[PAINT] & (z * s > 1.1) & (np.abs(gn[..., 2]) > .5); u = (x * s + 3.9) / 5.6; col = text(col, sd, look['name'], u, (y - .72) / 1.15, 'f2f1ec'); col = text(col, sd, look['code'], (x * s - 3.35) / 2.1, (y - 2.02) / .20, 'f2f1ec', 'ui_bold.ttf', 90)
            en = K[PAINT] & (x > 5.7) & (gn[..., 0] > .5); col = text(col, en, look['code'], (-z - .08) / .98, (y - 2.08) / .11, 'f2f1ec', 'ui_bold.ttf', 90)
        painted(K[PAINT], col, dict(kiosk=.2, container=.35, container_b=.45, forklift=.6).get(name, .8))
        if name == 'ship':   # name at the bow, weld seams, dents between the frames
            for s in (-1, 1): sd = K[PAINT] & (z * s > .5) & (np.abs(gn[..., 1]) < .75); c = text(c, sd, 'MS SEEHUND', (x * s - (31.0 if s > 0 else -40.5)) / 9.5, (y - 5.5) / 1.25, 'e4e1d6'); c = text(c, sd, 'NORDKAI', (x * s - (-14 if s > 0 else -14)) / 28, (y - 1.65) / 2.5, 'cfccc2')
            sm = K[PAINT] & (y > .6); fr = np.minimum(np.abs((x + 1.2) % 2.4 - 1.2), 9); h += sm * (np.cos(x * 2 * math.pi / 2.4) * .010 + (n1 - .5) * .03); c = c * (1 - .14 * sm * np.exp(-(fr / .05) ** 2) - .14 * sm * np.exp(-((y - 3.1) / .05) ** 2))[..., None]
    for k, key, ru, gl in ((SECOND, 'second', .7, .5), (TOP, 'top', .8, .7), (STEEL, 'steel', .9, .5)):
        if K[k].any(): painted(K[k], full(look.get(key, '4a4d4f')).copy(), ru, gl)
    if name == 'house': fb = K[SECOND] & (y > 11.6) & (y < 12.8); c = np.where(fb[..., None], srgb('e4e1d6') * (.9 + .1 * n2)[..., None], c)
    if name == 'kiosk': c = text(c, K[SECOND] & (gn[..., 2] > .5) & (y > 2.7), look['sign'], (x + 1.12) / 2.24, (y - 2.93) / .34, 'f0e6cf')
    w = K[WHITE]
    if w.any():
        col = full('e9e7e0').copy()
        if name in ('yacht', 'cruiser'): hl = w & (np.abs(gn[..., 1]) < .8) & (y < 1.3); t_ = (x + (5.2 if name == 'yacht' else 3.7)) / (10.6 if name == 'yacht' else 7.6); sy = (1.02 + .34 * np.clip(t_, 0, 1) ** 2) if name == 'yacht' else (.82 + .42 * np.clip(t_, 0, 1) ** 1.6); outer = hl & (np.abs(z) > (.0 if name == 'yacht' else 0)) & (y < sy - .02); st = outer & (y > sy - .26) & (y < sy - .16); bt = outer & (y < .14); col = np.where((st | bt)[..., None], srgb(look['second']), col)
        if name == 'surfboard': col = mix(col, srgb('4c4c4c'), line(z, .006)); col = np.where(((np.abs(y - 1.42) < .10) | (np.abs(y - 1.26) < .03))[..., None], srgb('8f8f8f'), col)
        painted(w, col, {'ship': .35, 'house': .16, 'tug': .25, 'forklift': .1}.get(name, .03), .28 if name in ('yacht', 'cruiser', 'surfboard') else .42)
    w = K[RUBBER]; put(w, srgb('26272a') * (.8 + .5 * n2)[..., None], .74); h += w * (n3 - .5) * .0006
    w = K[GLASS]; put(w, full(look.get('glass', '151b20')) * (.85 + .3 * n0)[..., None], .08 + .10 * n1)
    w = K[BARE]; put(w, srgb('b9bcbe') * (.80 + .3 * n2)[..., None], .30 + .15 * n2, .9)
    w = K[CLOTH]
    if w.any():
        col = full(look.get('cloth', 'dcd6c8')).copy(); weave = vnoise(P, 900 / scale, 5)
        if 'stripe' in look: col = np.where((((x + 1.75) / .25).astype(int) % 2 == 0)[..., None], srgb(look['stripe']), col)
        if name == 'yacht': col = np.where((idx == 2)[..., None], srgb('e4e2dc'), col)
        put(w, col * (.88 + .16 * n1 + .10 * weave)[..., None], .88); h += w * ((weave - .5) * .0004 + (n1 - .5) * .004)
    w = K[WOOD]
    if w.any():
        across = np.where(name == 'lounger', 1, 0); u = np.where(across & (idx < 19), z, x) if name != 'kiosk' else np.where(idx < 16, y, x); v = np.where(across & (idx < 19), x, z) if name != 'kiosk' else np.where(idx < 16, x, z); q = np.stack([u * 1.5 + idx * 7.3, v * 40 + idx * 3.1, y * (0 if name == 'kiosk' else 30) + idx * 5.7], -1).astype(np.float32); f = fbm(q, 1.0, 4, 11); ring = np.abs(np.sin((f * 9 + q[..., 1] * .35) * 2.2)); fine = fbm(np.stack([u * 9 + idx, q[..., 1] * 7, q[..., 2] * 7], -1).astype(np.float32), 1.0, 3, 12)
        a, b = look['wood']; pl = idx + (np.floor(z / .06) * 1.7 if name in ('yacht', 'cruiser') else 0); ww = mix(full(a), srgb(b), np.clip(.55 * ring * .8 + .5 * (fine - .35), 0, 1)) * (.84 + .30 * _r(pl))[..., None]; ww = mix(ww, srgb('9a9184') * (.75 + .5 * fine)[..., None], np.clip(.25 + .8 * (n1 - .4), 0, .6)); 
        if name in ('yacht', 'cruiser'): ww = ww * (1 - .6 * line((z % .06) - .03, .004))[..., None]
        put(w, ww, .66); h += w * (fine - .5) * .0010
    grime = ss(.45, .75, n1) * .10 + (1 - np.clip(ao, 0, 1)) * .35; c = mix(c, srgb('4a4238'), grime * M * (~K[GLASS])); c = c * (.55 + .45 * np.clip(ao, 0, 1))[..., None]
    finish('own_' + name, out, M, np.clip(c, 0, 1), np.clip(rough, 0, 1), np.clip(ao, 0, 1), height_to_normal(nrm, h, tx), size, np.clip(metal, 0, 1), q=88); print(name, tris(low), 'tris')

def preview(wd, name):
    """Picture of the finished model as it was exported"""
    d = np.load(f'{wd}/out/own_{name}.npz'); q = d['pos']; me = bpy.data.meshes.new('p'); me.from_pydata(np.stack([-q[:, 2], -q[:, 0], q[:, 1]], 1).tolist(), [], d['idx'].reshape(-1, 3).tolist()); me.update(); uv = me.uv_layers.new(name='uv'); vi = np.empty(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', vi); uv.data.foreach_set('uv', d['uv'][vi].ravel()); smooth_ = bpy.data.objects.new('p', me); bpy.context.scene.collection.objects.link(smooth_); smooth(smooth_); smooth_.data.set_sharp_from_angle(angle=math.radians(38)); m = material('p'); set_material(smooth_, m); nt = m.node_tree; bs = nt.nodes['Principled BSDF']
    for suf in 'cn':
        t = nt.nodes.new('ShaderNodeTexImage'); t.image = bpy.data.images.load(f'{wd}/out/own_{name}_{suf}.jpg')
        if suf == 'c': nt.links.new(t.outputs[0], bs.inputs['Base Color'])
        else: t.image.colorspace_settings.name = 'Non-Color'; k = nt.nodes.new('ShaderNodeNormalMap'); nt.links.new(t.outputs[0], k.inputs[1]); nt.links.new(k.outputs[0], bs.inputs['Normal'])
    big = float(np.abs(q).max()); c = (q.max(0) + q.min(0)) / 2; studio(16); sp = np.linalg.norm(q.max(0) - q.min(0)); at = (-c[2], -c[0], c[1]); e = np.array((-1.0, -.85, .45)); e = e / np.linalg.norm(e) * sp * 1.75; shoot(f'{wd}/pv_{name}.jpg', tuple(np.array(at) + e), at, 34, (640, 480))

if __name__ == '__main__':
    wd, n, size = sys.argv[-3:]; reset(); t = time.time()
    if n.startswith('preview:'): preview(wd, n[8:])
    else: make(wd, n, int(size)); print(n, f'{time.time() - t:.0f} s')
