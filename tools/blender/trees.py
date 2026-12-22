"""Trees, palms and shrubs. Branches grow towards points of light in the crown (space colonisation), twigs
carry cards with leaves drawn one by one. Plain numpy, game space (x forward, y up, z right, metres).
usage: trees.py <workdir>   -> out/trees_*.npz, out/leaf_{c,n,o}, out/frond_{c,n,o}, out/farwood_{c,n,o}"""
import sys, os, math, numpy as np
from PIL import Image
G = (math.sqrt(5) - 1) * math.pi
def nrm(a): return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-9)
def ss(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)

# ------------------------------------------------------------------ leaf pictures
class Canvas:
    def __init__(s, w, h): s.w, s.h = w, h; s.c = np.zeros((h, w, 3), np.float32); s.n = np.zeros((h, w, 3), np.float32); s.n[..., 2] = 1; s.a = np.zeros((h, w), np.float32)
    def leaf(s, p, d, L, W, col, shape=.8, veins=7, roll=0., shade=1., cup=.6, serr=0.):
        """p: base in pixels (y up), d: direction in radians from up, L/W: length and half width in pixels"""
        t = np.array([math.sin(d), math.cos(d)]); q = np.array([t[1], -t[0]]); e = p + t * L; lo = np.floor(np.minimum(p, e) - W - 2).astype(int); hi = np.ceil(np.maximum(p, e) + W + 2).astype(int); x0, x1 = max(lo[0], 0), min(hi[0], s.w); y0, y1 = max(lo[1], 0), min(hi[1], s.h)
        if x1 <= x0 or y1 <= y0: return
        yy, xx = np.mgrid[y0:y1, x0:x1]; X = xx + .5 - p[0]; Y = yy + .5 - p[1]; u = (X * t[0] + Y * t[1]) / L; v = (X * q[0] + Y * q[1])
        uc = np.clip(u, 1e-4, 1 - 1e-4); w = W * np.sin(np.pi * uc ** shape) ** .85 * (1 + serr * np.abs(((uc * veins * 2) % 1) - .5)); k = v / np.maximum(w, 1e-3); m = np.clip((w - np.abs(v)) * 1.0 + .5, 0, 1) * (u > 0) * (u < 1)
        if m.max() <= 0: return
        rib = np.exp(-(v / max(W * .06, .7)) ** 2); vein = np.exp(-(((uc * veins - np.abs(k) * 1.1) % 1 - .5) / .13) ** 2) * (np.abs(k) < .92); tone = (.86 + .20 * uc - .10 * np.abs(k)) * shade
        c = np.asarray(col)[None, None] * tone[..., None]; c = c + (rib * .10 + vein * .035)[..., None] * np.array([.9, 1., .5]); nz = np.ones_like(u); side = np.sign(k) * cup * np.minimum(np.abs(k), 1) + roll - .22 * (vein - .3) * np.sign(k); along = (uc - .5) * .7
        n = np.stack([q[0] * side + t[0] * along, q[1] * side + t[1] * along, nz], -1); n = nrm(n); sl = (slice(y0, y1), slice(x0, x1)); m3 = m[..., None]
        s.c[sl] = s.c[sl] * (1 - m3) + c * m3; s.n[sl] = s.n[sl] * (1 - m3) + n * m3; s.a[sl] = np.maximum(s.a[sl], m)
    def stem(s, p0, p1, r, col): s.leaf(np.asarray(p0, float), math.atan2(p1[0] - p0[0], p1[1] - p0[1]), math.hypot(p1[0] - p0[0], p1[1] - p0[1]), r, col, .5, 1, 0, 1, .9)
    def half(s):
        f = lambda a: (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2]) / 4
        w = np.maximum(s.a, 1e-4)[..., None]; s.c = f(s.c * w) / f(w[..., 0])[..., None]; s.n = nrm(f(s.n)); s.a = f(s.a); s.w //= 2; s.h //= 2; return s

def bleed(c, a, n=24):
    """colour of the nearest leaf under transparent pixels, else mip levels grow dark rims"""
    c = c * (a[..., None] > .02); w = (a > .02).astype(np.float32)
    for _ in range(n):
        cc, ww = c.copy(), w.copy()
        for ax, d in ((0, 1), (0, -1), (1, 1), (1, -1)): cc += np.roll(c, d, ax) * (w[..., None] >= 0); ww += np.roll(w, d, ax)
        g = (w == 0) & (ww > 0); c[g] = (cc[g] / ww[g][:, None]); w[g] = 1
    c[w == 0] = c[w > 0].mean(0); return c

def twig(r, N, leaves, L, W, hue, shape, sides=4, serr=0., stemcol=(.30, .24, .15)):
    """a spray of leaves, stalk at the lower middle"""
    C = Canvas(N, N); lines = [((.5, .0), (.5 + r.normal(0, .03), .90))]
    for i in range(sides): y = .10 + .66 * i / sides; sg = 1 if i % 2 else -1; an = sg * r.uniform(.70, 1.12); l = r.uniform(.40, .52) * (1.12 - .62 * y); lines.append(((.5, y), (.5 + math.sin(an) * l, y + math.cos(an) * l)))
    S = []
    for j, (a, b) in enumerate(lines):
        a, b = np.array(a), np.array(b); ln = np.linalg.norm(b - a); k = max(3, int(leaves * ln / (.9 + sides * .36))); base = math.atan2(*(b - a))
        for i in range(k): t = (i + .6) / k; sg = 1 if i % 2 else -1; S.append((r.random() + (.4 if j == 0 else 0), a + (b - a) * (.12 + .88 * t), base + sg * r.uniform(.45, 1.15) * (1 - .55 * t) + r.normal(0, .12), L * r.uniform(.72, 1.1) * (1 - .25 * t), sg))
    for a, b in lines: C.stem(np.array(a) * N, np.array(b) * N, N * .0045, stemcol)
    for z, p, d, l, sg in sorted(S, key=lambda q: q[0]):
        h = np.array(hue[0]) + (np.array(hue[1]) - hue[0]) * r.random(); h = h * r.uniform(.86, 1.12); C.leaf(p * N, d, l * N, W * l / L * N, h, shape, 7, r.normal(0, .35), .72 + .28 * min(z, 1), .55, serr)
    return C.half()

def grass(r, N):
    C = Canvas(N, N)
    for i in range(130):
        z = i / 130; x = .5 + np.clip(r.normal(0, .13), -.26, .26); an = (x - .5) * 1.1 + r.normal(0, .13); l = r.uniform(.40, .92) * (1.05 - abs(x - .5)); g = np.array([.32, .42, .13]) if r.random() > .22 else np.array([.55, .50, .26]); C.leaf(np.array([x, -.01]) * N, an, l * N, N * .0085, g * r.uniform(.8, 1.15), .35, 1, r.normal(0, .5), .6 + .4 * z, .4)
    return C.half()

def frond(r, W, H):
    C = Canvas(W * 2, H * 2); N = H * 2; mid = W; S = []
    for i in range(74):
        t = (i + .5) / 74; y = (.07 + .92 * t) * N; reach = W * .98 * min(1, (t * 5.5 + .25)) * (1 - ss(.55, 1.02, t) * .72)
        for sg in (-1, 1): an = sg * (1.05 - .62 * t + r.normal(0, .035)); S.append((r.random(), (mid, y), an, reach / max(math.sin(abs(an)), .45) * r.uniform(.9, 1.02)))
    for z, p, an, l in sorted(S, key=lambda q: q[0]): C.leaf(np.array(p, float), an, l, N * .0058, np.array([.29, .40, .15]) * r.uniform(.84, 1.16) + np.array([.05, .02, 0]) * r.random(), .55, 1, r.normal(0, .3), .78 + .22 * z, .8)
    C.leaf(np.array([mid, 0.]), 0, N * .99, N * .0075, (.46, .44, .22), .32, 1, 0, 1, .9); return C.half()

def put(out, name, cs, cols):
    """tiles of equal size, first one lower left"""
    h, w = cs[0].h, cs[0].w; rows = (len(cs) + cols - 1) // cols; A = np.zeros((h * rows, w * cols, 4), np.float32); Nn = np.zeros((h * rows, w * cols, 3), np.float32); Nn[..., 2] = 1
    for i, c in enumerate(cs): sl = (slice(i // cols * h, i // cols * h + h), slice(i % cols * w, i % cols * w + w)); A[sl][..., :3] = bleed(c.c, c.a); A[sl][..., 3] = c.a; Nn[sl] = c.n
    im = lambda a: Image.fromarray((np.clip(a[::-1], 0, 1) * 255 + .5).astype(np.uint8)); im(A).save(f'{out}/{name}_c.png'); im(Nn * .5 + .5).save(f'{out}/{name}_n.jpg', quality=90); o = np.zeros_like(Nn); o[..., 0] = 1; o[..., 1] = .52 + .12 * (1 - A[..., 1]); im(o).resize((max(8, w * cols // 4), max(8, h * rows // 4))).save(f'{out}/{name}_o.jpg', quality=85); return A

# ------------------------------------------------------------------ growth
def grow(r, pts, trunk, step=.26, reach=1.5, kill=.42, iters=90):
    P = [np.zeros(3)]; par = [-1]; y = 0.
    lean = np.array([r.normal(0, .05), 1, r.normal(0, .05)])
    while y < trunk: P.append(P[-1] + nrm(lean + np.array([r.normal(0, .05), 0, r.normal(0, .05)])) * step); par.append(len(P) - 2); y = P[-1][1]
    P = np.array(P); par = list(par); live = np.ones(len(pts), bool); kids = np.zeros(4000, int)
    for _ in range(iters):
        A = pts[live]
        if not len(A): break
        d = np.linalg.norm(A[:, None] - P[None], axis=2); near = d.argmin(1); dm = d.min(1); use = dm < (reach if _ > 4 else 9.); dirs = {}
        for a, n in zip(A[use], near[use]): dirs.setdefault(n, []).append(nrm(a - P[n]))
        new = []
        for n, v in dirs.items():
            if kids[n] > 3: continue
            g = nrm(np.sum(v, 0) + r.normal(0, .25, 3) + np.array([0, .10, 0])); new.append((n, P[n] + g * step)); kids[n] += 1
        if not new: break
        for n, p in new: par.append(n)
        P = np.vstack([P, [p for _, p in new]]); d = np.linalg.norm(pts[:, None] - P[-len(new):][None], axis=2).min(1); live &= d > kill
        if len(P) > 2600: break
    return P, np.array(par)

def radii(P, par, tip=.0100, e=1.90):
    w = np.zeros(len(P)); has = np.zeros(len(P), bool); has[par[par >= 0]] = True
    for i in range(len(P) - 1, -1, -1):
        if not has[i]: w[i] = tip ** e
        if par[i] >= 0: w[par[i]] += w[i]
    return w ** (1 / e), has

class Mesh:
    def __init__(s): s.p, s.n, s.t, s.uv, s.ao, s.i = [], [], [], [], [], []; s.k = 0
    def add(s, p, n, t, uv, ao, idx): s.p.append(p); s.n.append(n); s.t.append(t); s.uv.append(uv); s.ao.append(ao); s.i.append(np.asarray(idx) + s.k); s.k += len(p)
    def save(s, path):
        p, n, t, uv, ao = (np.concatenate(a).astype(np.float32) for a in (s.p, s.n, s.t, s.uv, s.ao)); i = np.concatenate(s.i).reshape(-1, 3).astype(np.uint32); np.savez(path, pos=p, nrm=nrm(n), tan=t, uv=uv, region=np.clip(ao * 255, 0, 255).astype(np.int16), idx=i); print(os.path.basename(path), len(p), 'verts', len(i), 'tris', 'top', round(float(p[:, 1].max()), 2)); return s

def tubes(M, P, par, R, least=.0125, flare=.55):
    """one tube per limb: every node hands its axis on to its thickest child"""
    ch = {}
    for i, q in enumerate(par): ch.setdefault(q, []).append(i)
    starts = [(0, None)]
    while starts:
        i, fr = starts.pop(); line = [fr] if fr is not None else []
        while True:
            line.append(i); c = sorted(ch.get(i, []), key=lambda q: -R[q])
            for q in c[1:]:
                if R[q] > least: starts.append((q, i))
            if not c or R[c[0]] < least: break
            i = c[0]
        if len(line) < 2: continue
        rr = R[line].copy(); 
        if fr is not None: rr[0] = min(rr[0] * .85, rr[1] * 1.35)
        keep = [0] + [k for k in range(1, len(line) - 1) if rr[k] > .035 or k % 2 == 0] + [len(line) - 1]; L = P[line][keep]; rr = rr[keep]; n = 11 if rr.max() > .10 else 7 if rr.max() > .045 else 5 if rr.max() > .022 else 4
        T = nrm(np.gradient(L, axis=0)); ref = nrm(np.cross(T[0], [.3, .1, 1.])); V, Nn, Tt, U, A = [], [], [], [], []; run = 0.
        for k in range(len(L)):
            ref = nrm(ref - T[k] * ref.dot(T[k])); b = np.cross(T[k], ref); an = np.linspace(0, 2 * math.pi, n + 1); rk = rr[k] * (1 + (flare * math.exp(-L[k][1] / .16) * (1 + .22 * np.sin(an * 5 + 1)) if fr is None else 0 * an)); d = np.cos(an)[:, None] * ref + np.sin(an)[:, None] * b; run += np.linalg.norm(L[k] - L[k - 1]) if k else 0
            V.append(L[k] + d * np.reshape(rk, (-1, 1))); Nn.append(d); Tt.append(np.tile(np.append(T[k], 1.), (n + 1, 1))); U.append(np.stack([an / (2 * math.pi), np.full(n + 1, run)], 1)); A.append(np.full(n + 1, 1. - .30 * ss(1.6, 3.2, L[k][1])))
        I = [];
        for k in range(len(L) - 1):
            for j in range(n): a = k * (n + 1) + j; I += [a, a + n + 1, a + 1, a + 1, a + n + 1, a + n + 2]
        M.add(np.concatenate(V), np.concatenate(Nn), np.concatenate(Tt), np.concatenate(U), np.concatenate(A), np.array(I))

def card(M, p, up, face, size, cell, cols, rows, ao, out, bend=.25, mix=(.70, .40)):
    """a spray folded along its stalk, tip hanging a little"""
    up = nrm(up); face = nrm(face - up * face.dot(up)); s = np.cross(up, face); cx, cy = cell % cols, cell // cols; V, U, Nn = [], [], []
    for i, y in enumerate((0., .55, 1.)):
        for j, x in enumerate((-.5, 0., .5)): V.append(p + up * y * size + s * x * size - face * (abs(x) * .42 * size + bend * size * y * y)); U.append(((cx + .5 + x * .985) / cols, (cy + .006 + y * .985) / rows)); Nn.append(face + s * x * .5)
    V = np.array(V); Nn = nrm(nrm(out(V)) * mix[0] + np.array(Nn) * mix[1] + np.array([0, .12, 0])); I = []
    for i in range(2):
        for j in range(2): a = i * 3 + j; I += [a, a + 1, a + 4, a, a + 4, a + 3]
    M.add(V, Nn, np.tile(np.append(s, 1.), (9, 1)), np.array(U), ao(V), np.array(I))

def tree(r, name, out, trunk, lobes, n, ncards, size, cells):
    pts = []
    for c, e, share in lobes: q = nrm(r.normal(0, 1, (int(n * share), 3))) * r.random((int(n * share), 1)) ** (1 / 2.6); q[:, 1] = np.where(q[:, 1] < 0, q[:, 1] * .72, q[:, 1]); pts.append(np.array(c) + q * e)
    pts = np.concatenate(pts); P, par = grow(r, pts, trunk); R, has = radii(P, par); R = R * np.where(R > .03, 1.28, 1.); print(name, 'nodes', len(P), 'trunk', round(R[0], 3)); W, Lf = Mesh(), Mesh(); tubes(W, P, par, R); W.save(f'{out}/trees_{name}_wood.npz')
    cen = np.average([l[0] for l in lobes], 0, [l[2] for l in lobes]) - np.array([0, .35, 0]); thin = np.where((R < .027) & (P[:, 1] > trunk * .9))[0]; order = r.permutation(thin); pick = []; gap = .38
    while len(pick) < ncards and gap > .1:
        for i in order:
            if len(pick) >= ncards: break
            if all(np.linalg.norm(P[i] - P[j]) > gap for j in pick): pick.append(i)
        gap *= .8
    ext = np.max([np.linalg.norm(P[i] - cen) for i in pick]); f = lambda V: V - cen
    def ao(V): d = np.linalg.norm((V - cen) / ext, axis=1); up = (V[:, 1] - cen[1]) / ext; return np.clip(.34 + .62 * ss(.25, .95, d) + .16 * up, .3, 1)
    for i in pick:
        # Sprays lie on the crown like shingles, faces outwards, tips sideways and down; some stick out
        d = nrm(P[i] - P[par[i]]); o = nrm(P[i] - cen); side = nrm(np.cross(o, r.normal(0, 1, 3))); poke = r.random() < .25
        up = nrm(d * .35 + side * (.35 if poke else .85) + o * (.75 if poke else .18) + np.array([0, -.18 if o[1] < .5 else .05, 0])); face = nrm(o + r.normal(0, .38, 3) + np.array([0, .30, 0])); card(Lf, P[i] - up * size * .30 + o * .06, up, face, size * r.uniform(.8, 1.18), int(r.choice(cells)), 2, 2, ao, f, .18)
    Lf.save(f'{out}/trees_{name}_leaf.npz'); return W, Lf

def shrub(r, name, out, e, n, size, cells, block=False):
    M = Mesh(); f = lambda V: V * np.array([1, .8, 1]) + np.array([0, .1, 0])
    ao = lambda V: np.clip(.38 + .62 * ss(.1, 1., V[:, 1] / e[1]) * ss(.2, 1., np.linalg.norm(V / e, axis=1)), .35, 1)
    for i in range(n):
        if block: q = r.uniform(-1, 1, 3); k = r.integers(0, 5); ax = [0, 0, 2, 2, 1][k]; q[ax] = [1, -1, 1, -1, 1][k]; q[1] = abs(q[1]); p = q * e * .80; o = np.zeros(3); o[ax] = q[ax]
        else: o = nrm(r.normal(0, 1, 3)); o[1] = abs(o[1]); p = o * e * r.uniform(.45, .80)
        up = nrm(o + r.normal(0, .40, 3) + np.array([0, .45, 0])); card(M, p - up * size * .3, up, nrm(o + r.normal(0, .5, 3) + np.array([0, .6, 0])), size * r.uniform(.8, 1.15), int(r.choice(cells)), 2, 2, ao, f)
    M.save(f'{out}/trees_{name}_leaf.npz'); return M

def palm(r, name, out, n, L, W, dead):
    M = Mesh(); f = lambda V: V + np.array([0, .9, 0]); K = 8
    for i in range(n + dead):
        t = i / n; az = i * G + r.normal(0, .12); old = i >= n; el = 1.30 - 1.75 * min(t, 1) ** .85 + r.normal(0, .06) if not old else r.uniform(-1.25, -.95); l = L * (.72 + .28 * math.sin(min(t, 1) * 2.4 + .5)) * r.uniform(.93, 1.05) * (.62 if old else 1); h = np.array([math.cos(az), 0, math.sin(az)]); s = np.array([-h[2], 0, h[0]]); p = h * .10 + np.array([0, .14 - .30 * min(t, 1.2), 0]); V, U, Nn, A, T = [], [], [], [], []; roll = r.normal(0, .22); a = el
        for k in range(K + 1):
            y = k / K; d = h * math.cos(a) + np.array([0, math.sin(a), 0]); face = nrm(np.cross(s, d)); face = face if face[1] > 0 or old else -face; sd = nrm(s * math.cos(roll * y) + face * math.sin(roll * y)); w = W * (.30 + .70 * min(1, y * 5)) * (1 - .35 * y); drop = .34 + .30 * y
            for x in (-1, 0, 1): V.append(p + sd * x * w * .5 - face * abs(x) * w * .5 * drop); U.append((.5 + x * .49, .01 + y * .98)); Nn.append(face * .8 + sd * x * .55); A.append((.55 + .45 * min(1, y * 2.2)) * (.55 if old else 1.)); T.append(np.append(sd, 1.))
            p = p + d * l / K; a -= (.085 + .15 * y) * (1.0 if not old else .3) * (1 + .5 * math.cos(a))
        V = np.array(V); Nn = nrm(np.array(Nn) * .75 + nrm(f(V)) * .35); I = []
        for k in range(K):
            for j in range(2): q = k * 3 + j; I += [q, q + 1, q + 4, q, q + 4, q + 3]
        M.add(V, Nn, np.array(T), np.array(U), np.array(A) if not old else -np.array(A), np.array(I))
    # Withered fronds carry a flag: brightness below 100 of 255 is reserved for them
    for k in range(len(M.ao)): a = M.ao[k]; M.ao[k] = np.where(a < 0, -a * .38, .42 + .58 * a)
    M.save(f'{out}/trees_{name}_leaf.npz'); return M

def picture(out, items, tex, N=256):
    """far trees as pictures: points of every card splatted with a depth test, seen from the side"""
    C = np.zeros((N, N * len(items), 4), np.float32); th, tw = tex[0].shape[:2]
    for q, (W, Lf, top, lift, T) in enumerate(items):
        zb = np.full((N, N), -1e9); col = np.zeros((N, N, 4), np.float32); th, tw = T.shape[:2]
        for M, leaf in ((W, 0), (Lf, 1)):
            if M is None: continue
            p, uv, ao, idx = (np.concatenate(a) for a in (M.p, M.uv, M.ao, M.i)); tri = idx.reshape(-1, 3); r = np.random.default_rng(1)
            for _ in range(700 if leaf else 260):
                b = r.random((len(tri), 2)); fl = b.sum(1) > 1; b[fl] = 1 - b[fl]; w = np.stack([1 - b.sum(1), b[:, 0], b[:, 1]], 1)[..., None]; P = (p[tri] * w).sum(1); A = (ao[tri] * w[..., 0]).sum(1); x = ((P[:, 0] / top + .5) * N).astype(int); y = ((P[:, 1] + lift) / top * N).astype(int); ok = (x >= 0) & (x < N) & (y >= 0) & (y < N)
                if leaf: U = (uv[tri] * w).sum(1); t = T[np.clip((U[:, 1] * th).astype(int), 0, th - 1), np.clip((U[:, 0] * tw).astype(int), 0, tw - 1)]; ok &= t[:, 3] > .4; c = t[:, :3] * (.35 + .65 * np.clip(A, 0, 1))[:, None]
                else: c = np.tile(np.array([[.30, .25, .20]]), (len(P), 1)) * A[:, None]
                for i in np.where(ok)[0][np.argsort(P[ok, 2])]:
                    if P[i, 2] > zb[y[i], x[i]]: zb[y[i], x[i]] = P[i, 2]; col[y[i], x[i], :3] = c[i]; col[y[i], x[i], 3] = 1
        C[:, q * N:(q + 1) * N] = col
    return C

if __name__ == '__main__':
    out = sys.argv[1] + '/out'; r = np.random.default_rng(12)
    lime = [(.22, .33, .10), (.36, .45, .14)]; plane = [(.24, .34, .12), (.42, .46, .16)]; box = [(.17, .28, .10), (.28, .38, .13)]
    A = put(out, 'leaf', [twig(r, 1024, 250, .074, .026, lime, .74, 13), twig(r, 1024, 210, .084, .032, plane, .66, 12, .10), twig(r, 1024, 330, .052, .015, box, .80, 13), grass(r, 1024)], 2); F = put(out, 'frond', [frond(r, 256, 1024)], 1)
    a = tree(r, 'a', out, 2.1, [((0, 3.9, 0), (2.25, 1.75, 2.25), 1.)], 660, 310, 1.05, (0, 0, 1)); b = tree(r, 'b', out, 2.0, [((0, 3.7, 0), (1.65, 1.75, 1.65), .7), ((.2, 5.1, -.1), (1.05, 1.15, 1.05), .3)], 600, 280, .98, (0,)); c = tree(r, 'c', out, 1.7, [((-1.2, 3.4, .3), (1.65, 1.15, 1.6), .42), ((1.25, 3.7, -.4), (1.55, 1.2, 1.5), .38), ((.1, 4.3, .5), (1.4, .95, 1.4), .2)], 680, 320, 1.04, (1, 1, 0))
    rc = np.random.default_rng(77); tree(rc, 'cypress', out, 1.5, [((.35, 3.0, .1), (1.45, .50, 1.3), .32), ((1.25, 3.9, -.3), (1.75, .52, 1.55), .38), ((2.0, 4.7, .2), (1.45, .45, 1.3), .30)], 620, 270, .92, (2,))   # leans downwind, +x
    s = shrub(r, 'shrub', out, np.array([.62, .85, .62]), 46, .56, (2, 2, 0)); shrub(r, 'hedge', out, np.array([.62, .80, .42]), 58, .46, (2,), True); g = Mesh()
    for i in range(5): an = i * G; card(g, np.array([math.cos(an) * .07, -.02, math.sin(an) * .07]), np.array([math.cos(an) * .15, 1, math.sin(an) * .15]), np.array([math.cos(an), .2, math.sin(an)]), .34 * r.uniform(.85, 1.15), 3, 2, 2, lambda V: .55 + .45 * np.clip(V[:, 1] / .3, 0, 1), lambda V: V * 0 + np.array([0, 1., 0]), .10, (.9, .2))
    g.save(f'{out}/trees_grass_leaf.npz'); p = palm(r, 'palm', out, 30, 2.75, 1.05, 11); palm(r, 'palmb', out, 24, 2.35, .95, 16)
    if len(sys.argv) > 2: sys.exit()
    import time; t = time.time(); C = picture(out, [(a[0], a[1], 6.2, 0, A), (c[0], c[1], 6.2, 0, A), (None, s, 1.6, 0, A), (None, p, 6.2, 3.6, F)], [A]); im = np.concatenate([bleed(C[..., :3], C[..., 3], 12), C[..., 3:]], -1); Image.fromarray((np.clip(im[::-1], 0, 1) * 255).astype(np.uint8)).save(f'{out}/fartree_c.png'); print('far', round(time.time() - t), 's')
