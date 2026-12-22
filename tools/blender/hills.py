"""Coastal hills for the horizon: ground pushed up while streams cut it down,
colour and normals painted from slope, flow and height, mesh thinned in Blender.
usage: hills.py <workdir> [a|b|c]   -> out/hills_<k>.npz, out/hills_<k>_spots.npz, out/hills_<k>_{c,n,o}.jpg
Unit footprint: x and z from -1 to 1, height 0 to 1."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image
def ss(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def hexc(h): return np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)], np.float32) / 255
def mix(a, b, t): return a * (1 - t[..., None]) + b * t[..., None]
def value(n, f, seed):
    """smooth lattice noise, f cells across"""
    r = np.random.default_rng(seed); g = r.random((f + 3, f + 3)).astype(np.float32); x = np.linspace(0, f, n, endpoint=False); i = x.astype(int); t = x - i; t = t * t * t * (t * (t * 6 - 15) + 10); a = g[i][:, i] * (1 - t) + g[i][:, i + 1] * t; b = g[i + 1][:, i] * (1 - t) + g[i + 1][:, i + 1] * t; return a * (1 - t[:, None]) + b * t[:, None]
def fbm(n, f, o, seed, ridge=False):
    s = np.zeros((n, n), np.float32); a = 1.; w = 0.; prev = 1.
    for k in range(o):
        v = value(n, f << k, seed + k)
        if ridge: v = (1 - np.abs(v * 2 - 1)) ** 2 * prev; prev = np.clip(v * 1.6, 0, 1)
        s += v * a; w += a; a *= .5
    return s / w

def grain(n, f, seed, power=1.7, ridge=False):
    """isotropic noise, f waves across and finer: no lattice, no plaid"""
    r = np.random.default_rng(seed); F = np.fft.rfft2(r.standard_normal((n, n))); k = np.hypot(np.fft.fftfreq(n)[:, None], np.fft.rfftfreq(n)[None]) * n; a = np.where(k > 0, np.maximum(k / f, 1e-3) ** -power * (1 - np.exp(-(k / f) ** 4)) * np.exp(-(k / (n * .42)) ** 2), 0); v = np.fft.irfft2(F * a, (n, n)); v /= v.std(); return (np.clip(1 - np.abs(v) * .8, 0, 1) if ridge else np.clip(v * .2 + .5, 0, 1)).astype(np.float32)

def rivers(uplift, seed, steps=120, m=.45, K=.21, D=.16):
    """Uplift against stream erosion (implicit scheme of Braun & Willett 2013): every cell drains to its
    lowest neighbour and is cut down in proportion to the area above it. Heights in cells."""
    n = uplift.shape[0]; r = np.random.default_rng(seed); h = uplift * 1.5 + r.random((n, n)) * .8; off = [(-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1)]; dist = np.array([2 ** .5, 1, 2 ** .5, 1, 1, 2 ** .5, 1, 2 ** .5]); idx = np.arange(n * n).reshape(n, n); fixed = np.zeros((n, n), bool); fixed[0] = fixed[-1] = fixed[:, 0] = fixed[:, -1] = True; fixed |= uplift <= 0
    for k in range(steps):
        h = np.where(fixed, 0, h + uplift)
        for _ in range(12):      # lift pits over their rim
            q = np.pad(h, 1, mode='edge'); lo = np.min([q[1 + a:n + 1 + a, 1 + b:n + 1 + b] for a, b in off], 0); pit = (h <= lo) & ~fixed
            if not pit.any(): break
            h = np.where(pit, lo + .02, h)
        q = np.pad(h, 1, mode='edge'); qi = np.pad(idx, 1, mode='edge'); drop = np.stack([(h - q[1 + a:n + 1 + a, 1 + b:n + 1 + b]) / d for (a, b), d in zip(off, dist)]); best = drop.argmax(0); rec = np.take_along_axis(np.stack([qi[1 + a:n + 1 + a, 1 + b:n + 1 + b] for a, b in off]), best[None], 0)[0]; rec = np.where((drop.max(0) <= 0) | fixed, idx, rec).ravel().tolist(); dl = dist[best].ravel()
        order = np.argsort(h.ravel()).tolist(); A = [1.] * (n * n)
        for c in reversed(order):
            if rec[c] != c: A[rec[c]] += A[c]
        A = np.array(A); f = (K * A ** m / dl).tolist(); z = h.ravel().tolist()
        for c in order:
            if rec[c] != c: z[c] = (z[c] + f[c] * z[rec[c]]) / (1 + f[c])
        h = np.array(z).reshape(n, n); q = np.pad(h, 1, mode='edge'); h = h + D * (q[:-2, 1:-1] + q[2:, 1:-1] + q[1:-1, :-2] + q[1:-1, 2:] - 4 * h) * ~fixed
    return h.astype(np.float32), A.reshape(n, n).astype(np.float32)

KIND = {'a': dict(seed=11, tall=95., wide=240., ridge=.62, green=.55), 'b': dict(seed=37, tall=62., wide=230., ridge=.42, green=.75), 'c': dict(seed=71, tall=120., wide=300., ridge=.85, green=.42)}
def make(k, out):
    q = KIND[k]; n = 260; sd = q['seed']; size = q['wide'] / n; y, x = np.mgrid[0:n, 0:n] / (n - 1) * 2 - 1; r = np.random.default_rng(sd)
    wx, wy = (fbm(n, 3, 4, sd + 50) - .5) * .55, (fbm(n, 3, 4, sd + 60) - .5) * .55; an = np.arctan2(y + wy, x + wx); rad = np.hypot(x + wx, y + wy) * (1 + .10 * np.sin(an * 3 + sd) + .06 * np.sin(an * 5 + 2 * sd)); core = ss(1.02, .05, rad); rim = ss(1.0, .86, np.maximum(np.abs(x), np.abs(y)))
    up0 = ss(.02, 1.0, core) ** .8 * rim * (.45 + 1.1 * fbm(n, 3, 4, sd)) * (1 + q['ridge'] * (fbm(n, 2, 3, sd + 20, True) - .3)); up0 = np.where(core * rim > .03, np.maximum(up0, .02), 0); b, wet = rivers(up0, sd); b = b / b.max() * q['tall']
    N = 1024; up = lambda a: np.asarray(Image.fromarray(a.astype(np.float32)).resize((N, N), Image.BICUBIC)); B = np.maximum(up(b), 0); W = np.maximum(up(wet), 0); cell = q['wide'] / N; det = grain(N, 26, sd + 90); gy, gx = np.gradient(B, cell); slope = np.hypot(gx, gy); sm = np.asarray(Image.fromarray(slope.astype(np.float32)).resize((N // 8, N // 8), Image.BOX).resize((N, N), Image.BICUBIC)); p1, p2 = np.percentile(sm[B > .06 * B.max()], [q['green'] * 60 + 38, 98]); rock0 = ss(p1, p2, sm + (p2 - p1) * (1.1 * (det - .5) + .8 * (grain(N, 8, sd + 95) - .5))); B2 = B + rock0 * (grain(N, 30, sd + 91, 1.5, True) - .5) * 1.9 + (det - .5) * 1.3; gy, gx = np.gradient(B2, cell); slope2 = np.hypot(gx, gy)
    nn = np.stack([-gx, np.ones_like(gx), -gy], -1); nn /= np.linalg.norm(nn, axis=-1, keepdims=True); big = grain(N, 4, sd + 80, 2.); fine = grain(N, 120, sd + 81, 1.2); lw = np.log1p(W); flow = ss(np.percentile(lw, 55), np.percentile(lw, 97), lw); lap = up(b) - np.asarray(Image.fromarray(B).resize((N // 16, N // 16), Image.BOX).resize((N, N), Image.BICUBIC)); hollow = ss(.6, -2.2, lap); H = B / q['tall']
    dry, green, bush = hexc('8a8263'), hexc('69724e'), hexc('3b4632'); c = mix(np.broadcast_to(dry, (N, N, 3)), green, np.clip(ss(.35, .75, big * .6 + .4 * flow + .25 * q['green']) + .3 * hollow, 0, 1)); c = c * (.84 + .32 * det)[..., None]
    st = np.sin(B * .30 + 9 * big + 3 * det) * .5 + .5; rock = mix(np.broadcast_to(hexc('94826c'), (N, N, 3)), hexc('7a6a59'), ss(.1, .9, st) * .7); rock = mix(rock, hexc('a6967f'), ss(.75, .95, grain(N, 20, sd + 96)) * .7) * (.78 + .44 * fine)[..., None]; c = mix(c, rock, rock0)
    dens = np.clip(.15 + .75 * hollow + .60 * flow * q['green'] + .5 * (big - .5), 0, 1) * (1 - rock0) * ss(.01, .06, H); blob = grain(N, 75, sd + 82, 2.2); scrub = ss(.62, .50, blob + .42 * (1 - dens)) ; c = mix(c, bush * 1.0, scrub * .82); shade = np.roll(scrub, (3, 4), (0, 1)) * (1 - scrub); c = c * (1 - .38 * shade)[..., None]; c = c * (.72 + .28 * ss(-1.5, 1.2, lap))[..., None]
    trail = np.abs(fbm(N, 4, 3, sd + 200) - .5); c = mix(c, hexc('b8a27c'), ss(.0045, .0015, trail) * (1 - rock0) * ss(.0, .05, H) * .8)
    J = lambda a, s, z=N: Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8)).resize((z, z), Image.LANCZOS).save(f'{out}/hills_{k}_{s}.jpg', quality=88)
    # Row 0 is z = -1; the picture's upper edge is v = 1, so v = (1 - z) / 2. Normals: x along +x, y along -z, blue up
    J(c, 'c'); J(np.stack([nn[..., 0], -nn[..., 2], nn[..., 1]], -1) * .5 + .5, 'n'); J(np.stack([np.ones((N, N)), .86 + .1 * scrub, np.zeros((N, N))], -1), 'o', 64)
    from kit import reset; from board import mesh; import bpy
    reset(); m = 200; Z = np.asarray(Image.fromarray(B).resize((m, m), Image.BICUBIC)) / q['tall']; gx1 = np.linspace(-1, 1, m); X, Y = np.meshgrid(gx1, gx1); V = np.stack([X, Y, Z], -1).reshape(-1, 3); a = np.arange(m * (m - 1)).reshape(m - 1, m)[:, :-1].ravel(); o = mesh('h', V.tolist(), np.stack([a, a + 1, a + m + 1, a + m], 1).tolist())
    mod = o.modifiers.new('d', 'DECIMATE'); mod.ratio = 7000 / (2 * (m - 1) ** 2); bpy.context.view_layer.objects.active = o; bpy.ops.object.modifier_apply(modifier='d'); me = o.data; me.calc_loop_triangles(); co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3); ti = np.empty(len(me.loop_triangles) * 3, np.int32); me.loop_triangles.foreach_get('vertices', ti); ti = ti.reshape(-1, 3)
    P = np.stack([co[:, 0], co[:, 2], co[:, 1]], 1); P[:, 1] = np.where(np.maximum(abs(P[:, 0]), abs(P[:, 2])) > .985, -.03, P[:, 1]); e = np.cross(P[ti[:, 1]] - P[ti[:, 0]], P[ti[:, 2]] - P[ti[:, 0]]); ti = np.where((e[:, 1] < 0)[:, None], ti[:, ::-1], ti); keep = P[ti][..., 1].max(1) > .002; ti = ti[keep]; c1 = len(P)
    np.savez(f'{out}/hills_{k}.npz', pos=P.astype(np.float32), nrm=np.tile([0, 1, 0], (c1, 1)).astype(np.float32), tan=np.tile([1, 0, 0, 1], (c1, 1)).astype(np.float32), uv=np.stack([P[:, 0] * .5 + .5, .5 - P[:, 2] * .5], 1).astype(np.float32), idx=ti.astype(np.uint32))
    pr = (dens * (rock0 < .25) * (H > .02) * ss(.35, .8, scrub + .4)).ravel(); pr = pr / pr.sum(); s = r.choice(N * N, 230, False, pr); sy, sx = np.divmod(s, N); S = np.stack([sx / (N - 1) * 2 - 1, H.ravel()[s], sy / (N - 1) * 2 - 1], 1).astype(np.float32); np.savez(f'{out}/hills_{k}_spots.npz', pos=S, nrm=np.tile([0, 1, 0], (230, 1)).astype(np.float32), tan=np.tile([1, 0, 0, 1], (230, 1)).astype(np.float32), uv=r.random((230, 2)).astype(np.float32), idx=np.zeros((0, 3), np.uint32))
    print(k, 'peak', round(float(B.max()), 1), 'tris', len(ti), 'rock', round(float(rock0[B > 2].mean()), 2)); L = np.clip((nn * np.array([.5, .62, .6])).sum(-1), 0, 1) * 1.15 + .25; Image.fromarray((np.clip(c * L[..., None], 0, 1) * 255).astype(np.uint8)).resize((640, 640)).save(f'{out}/../hill_{k}.jpg')
if __name__ == '__main__':
    for k in sys.argv[2:] or KIND: make(k, sys.argv[1] + '/out')
