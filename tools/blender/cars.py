"""Cars of no make: a body is the smooth intersection of its side view, plan and front view, windows, gaps, lamps
and plates are painted into the same views. usage: cars.py <workdir> <a|b|c>  (hatchback, van, pickup)
-> out/cars_<k>.npz (near), cars_<k>_far, cars_<k>_wheel, cars_<k>_head, cars_<k>_tail, out/cars_<k>_{c,n,o}.jpg
Space: x forward, h up, s right. The paint mask sits in the blue channel of the normal picture."""
import sys, os, math; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image, ImageDraw, ImageFont
A = np.array
def ss(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def nrm(a): return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-12)
def hexc(h): return A([int(h[i:i + 2], 16) for i in (0, 2, 4)], np.float32) / 255
def smax(a, b, k): h = np.maximum(k - np.abs(a - b), 0) / k; return np.maximum(a, b) + h * h * k * .25
def smin(a, b, k): return -smax(-a, -b, k)
def poly(x, y, V):
    """signed distance to a polygon, negative inside"""
    V = A(V, float); d = np.full(np.broadcast(x, y).shape, 1e9); s = np.ones(d.shape); n = len(V); j = n - 1
    for i in range(n):
        e = V[j] - V[i]; wx, wy = x - V[i, 0], y - V[i, 1]; t = np.clip((wx * e[0] + wy * e[1]) / (e @ e), 0, 1); d = np.minimum(d, (wx - e[0] * t) ** 2 + (wy - e[1] * t) ** 2); c1, c2, c3 = y >= V[i, 1], y < V[j, 1], e[0] * wy > e[1] * wx; s = np.where((c1 & c2 & c3) | (~c1 & ~c2 & ~c3), -s, s); j = i
    return s * np.sqrt(d)
def path(x, y, V):
    V = A(V, float); d = np.full(np.broadcast(x, y).shape, 1e9)
    for a, b in zip(V[:-1], V[1:]): e = b - a; wx, wy = x - a[0], y - a[1]; t = np.clip((wx * e[0] + wy * e[1]) / (e @ e), 0, 1); d = np.minimum(d, np.hypot(wx - e[0] * t, wy - e[1] * t))
    return d
def rbox(x, y, x0, x1, y0, y1, r=.02): qx, qy = np.abs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r, np.abs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r; return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r

CAR = {
 'a': dict(R=.312, ax=(1.27, -1.27), crown=.045,
   side=[(2.00, .30), (2.055, .38), (2.05, .60), (1.99, .70), (1.55, .80), (.92, .895), (-.4, .925), (-1.90, .935), (-2.00, .88), (-2.055, .60), (-2.055, .38), (-1.99, .29), (-1.2, .22), (1.2, .22)],
   plan=[(2.055, 0), (2.055, .46), (1.99, .66), (1.75, .785), (1.27, .835), (.3, .855), (-.9, .852), (-1.6, .825), (-1.95, .765), (-2.055, .62), (-2.055, 0), (0, -.5)], sect=[(0, .2), (.72, .2), (.815, .29), (.845, .43), (.856, .62), (.846, .74), (.815, .90), (.78, 1.02), (0, 1.02), (-.5, .6)],
   cab=[(1.02, .86), (.30, 1.345), (.05, 1.405), (-.60, 1.43), (-1.30, 1.400), (-1.62, 1.34), (-1.98, .93), (-1.90, .80), (.95, .80)], cabplan=[(1.02, 0), (1.0, .60), (.72, .765), (0, .80), (-1.2, .79), (-1.75, .73), (-1.98, .62), (-1.98, 0), (0, -.5)], cabsect=[(0, .7), (.80, .7), (.796, .93), (.648, 1.34), (.56, 1.425), (.3, 1.445), (0, 1.45), (-.5, 1.)],
   wins=[[(.70, .955), (.245, 1.275), (-.02, 1.335), (-.265, 1.345), (-.265, .955)], [(-.335, .955), (-.335, 1.345), (-.90, 1.335), (-1.10, .955)], [(-1.165, .955), (-.975, 1.325), (-1.30, 1.30), (-1.56, .955)]],
   gaps=[[(.80, .90), (.83, .62), (.77, .30), (-.28, .29), (-.30, 1.385)], [(.80, .90), (.27, 1.31), (.02, 1.375), (-.30, 1.385)], [(-.28, .29), (-.80, .29), (-.90, .45), (-1.08, .66), (-1.13, .95), (-.93, 1.375), (-.30, 1.385)], [(1.93, .715), (.95, .865), (.80, .90)]],
   handles=[(-.17, .815), (-.96, .815)], shield=[(.93, 0), (.90, .60), (.40, .585), (.345, 0)], back=[(0, 1.31), (.52, 1.29), (.64, .985), (0, .97)], hood=[[(1.96, 0), (1.95, .60), (1.6, .70), (.98, .735)]], rgap=[[(0, 1.38), (.60, 1.36), (.74, .95), (.72, .58), (0, .56)]],
   lamp=(.40, .70, .565, .685), tail=(.50, .80, .62, .84), grille=(0, .36, .585, .665), mirror=(.60, .985), shield_h=.90, seats=(.12, -.62), bump=(.30, .50)),
 'b': dict(R=.325, ax=(1.45, -1.30), crown=.03,
   side=[(2.18, .32), (2.24, .42), (2.235, .68), (2.17, .86), (1.72, 1.02), (1.4, 1.06), (-2.10, 1.06), (-2.19, 1.0), (-2.21, .60), (-2.21, .38), (-2.15, .29), (-1.2, .24), (1.3, .24)],
   plan=[(2.24, 0), (2.24, .52), (2.17, .74), (1.9, .86), (1.45, .905), (.3, .92), (-1.6, .915), (-2.12, .885), (-2.21, .78), (-2.21, 0), (0, -.5)], sect=[(0, .22), (.78, .22), (.88, .31), (.91, .46), (.921, .70), (.915, .95), (.905, 1.15), (0, 1.15), (-.5, .6)],
   cab=[(1.80, .98), (1.02, 1.76), (.72, 1.885), (.2, 1.93), (-1.75, 1.93), (-2.05, 1.89), (-2.17, 1.70), (-2.20, 1.0), (-2.1, .86), (1.70, .86)], cabplan=[(1.80, 0), (1.77, .62), (1.45, .82), (.7, .893), (-1.6, .893), (-2.08, .865), (-2.20, .74), (-2.20, 0), (0, -.5)], cabsect=[(0, .7), (.905, .7), (.90, 1.10), (.80, 1.74), (.72, 1.90), (.45, 1.945), (0, 1.955), (-.5, 1.)],
   wins=[[(1.44, 1.13), (.93, 1.63), (.80, 1.70), (.48, 1.715), (.48, 1.13)], [(.385, 1.13), (.385, 1.715), (-.62, 1.715), (-.62, 1.13)], [(-.73, 1.13), (-.73, 1.715), (-1.90, 1.715), (-1.98, 1.60), (-2.0, 1.13)]],
   gaps=[[(1.50, 1.06), (1.18, .84), (1.03, .62), (1.00, .31), (.43, .31), (.43, 1.80)], [(1.50, 1.06), (.92, 1.68), (.76, 1.785), (.43, 1.80)], [(.43, .31), (-.68, .31), (-.68, 1.80), (.43, 1.80)], [(-.68, 1.045), (-2.05, 1.045)], [(2.10, .885), (1.62, 1.05), (1.50, 1.06)]],
   handles=[(.55, .985), (.30, .985)], shield=[(1.70, 0), (1.66, .665), (1.09, .665), (1.04, 0)], back=[(0, 1.74), (.66, 1.72), (.76, 1.16), (0, 1.15)], hood=[[(2.10, 0), (2.08, .66), (1.68, .78)]], rgap=[[(0, 1.85), (.74, 1.82), (.835, 1.10), (.82, .56), (0, .55)], [(0, 1.85), (0, .55)]],
   lamp=(.44, .78, .70, .85), tail=(.75, .87, .72, 1.08), grille=(0, .40, .72, .82), mirror=(1.34, 1.17), shield_h=1.06, seats=(.62, -.35, -1.35), bump=(.33, .56)),
 'c': dict(R=.345, ax=(1.50, -1.42), crown=.04,
   side=[(2.36, .40), (2.42, .48), (2.415, .74), (2.35, .86), (1.85, .945), (1.02, 1.00), (-2.36, 1.02), (-2.44, .98), (-2.45, .60), (-2.45, .48), (-2.38, .38), (-1.3, .32), (1.4, .32)],
   plan=[(2.42, 0), (2.42, .52), (2.35, .72), (2.05, .83), (1.5, .865), (.3, .875), (-2.2, .87), (-2.41, .84), (-2.45, .76), (-2.45, 0), (0, -.5)], sect=[(0, .3), (.76, .3), (.84, .38), (.868, .52), (.876, .72), (.868, .86), (.845, 1.02), (.83, 1.10), (0, 1.10), (-.5, .6)],
   cab=[(1.10, .95), (.50, 1.53), (.30, 1.60), (-.25, 1.625), (-.62, 1.60), (-.74, 1.52), (-.86, .95), (-.82, .88), (1.02, .88)], cabplan=[(1.10, 0), (1.08, .62), (.80, .775), (.1, .815), (-.6, .81), (-.80, .76), (-.86, .62), (-.86, 0), (0, -.5)], cabsect=[(0, .8), (.82, .8), (.815, 1.03), (.685, 1.50), (.60, 1.61), (.3, 1.638), (0, 1.645), (-.5, 1.)],
   wins=[[(.77, 1.055), (.405, 1.44), (.22, 1.515), (-.60, 1.525), (-.70, 1.055)]],
   gaps=[[(.90, 1.0), (.94, .70), (.86, .41), (-.36, .41), (-.60, .60), (-.76, 1.0), (-.635, 1.575)], [(.90, 1.0), (.43, 1.48), (.24, 1.565), (-.635, 1.575)], [(-.93, 1.02), (-.93, .36)], [(2.28, .872), (1.05, .985), (.90, 1.0)], [(-2.40, .97), (-2.40, .60)]],
   handles=[(-.53, .90)], shield=[(1.01, 0), (.98, .625), (.545, .60), (.50, 0)], back=[(0, 1.50), (.52, 1.485), (.60, 1.08), (0, 1.07)], hood=[[(2.30, 0), (2.28, .64), (1.8, .74), (1.12, .775)]], rgap=[[(0, .985), (.80, .985), (.80, .60), (0, .60)]],
   lamp=(.44, .74, .70, .83), tail=(.70, .845, .66, .95), grille=(0, .40, .70, .82), mirror=(.66, 1.085), shield_h=1.01, seats=(.10,), bump=(.42, .62), bed=(-2.36, -.95, .60, .735)),
}

def body(P, c):
    x, h, s = P[..., 0], P[..., 1], np.abs(P[..., 2]); hc = h + c['crown'] * (s / .8) ** 2; low = smax(smax(poly(x, hc, c['side']), poly(x, s, c['plan']), .11), poly(s, h, c['sect']), .07); cab = smax(smax(poly(x, h, c['cab']), poly(x, s, c['cabplan']), .07), poly(s, h, c['cabsect']), .05); f = smin(low, cab, .035)
    b0, b1 = c['bump']; pl = poly(x, s, c['plan']); f = smin(f, smax(pl - .035, np.maximum(np.abs(h - (b0 + b1) / 2) - (b1 - b0) / 2, 1.62 - np.abs(x + (c['side'][2][0] + c['side'][9][0]) * 0)), .035), .012)
    if 'bed' in c: x0, x1, z0, w = c['bed']; f = smax(f, -np.maximum(np.maximum(np.abs(x - (x0 + x1) / 2) - (x1 - x0) / 2, s - w), z0 - h), .03)
    for a in c['ax']: r = np.hypot(x - a, h - c['R'] * .98); w = c['R'] + .055; f = f - .020 * np.exp(-((r - w - .028) / .030) ** 2) * ss(.55, .68, s); f = smax(f, -np.maximum(r - w, .50 - s), .016)
    mx, mh = c['mirror']; q = np.stack([(x - mx) * 1.0 - (s - .93) * .25, h - mh, s - .955], -1); m = np.linalg.norm(np.maximum(np.abs(q) - A([.045, .055, .085]), 0), axis=-1) - .030; arm = np.linalg.norm(np.maximum(np.abs(np.stack([x - mx - .01, h - mh + .055, s - .85], -1)) - A([.020, .012, .07]), 0), axis=-1) - .012; return smin(f, np.minimum(m, arm), .01)

def nets(c, step):
    """surface nets over the right half, mirrored afterwards"""
    L = c['side'][2][0] + .16; H = max(v[1] for v in c['cab']) + .12; gx = np.arange(-L - .05, L, step); gh = np.arange(.10, H, step); gs = np.arange(-step * 1.5, 1.14, step); G = np.stack(np.meshgrid(gx, gh, gs, indexing='ij'), -1); F = np.empty(G.shape[:3])
    for i in range(0, len(gx), 24): F[i:i + 24] = body(G[i:i + 24], c)
    I = F < 0; cnt = np.zeros(A(F.shape) - 1); acc = np.zeros(tuple(A(F.shape) - 1) + (3,)); cr = [(0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0), (0, 0, 1), (1, 0, 1), (0, 1, 1), (1, 1, 1)]; sl = lambda o: tuple(slice(k, n - 1 + k) for k, n in zip(o, F.shape))
    for a in cr:
        for ax in range(3):
            if a[ax]: continue
            b = list(a); b[ax] = 1; fa, fb = F[sl(a)], F[sl(b)]; x = (fa < 0) != (fb < 0); t = np.where(x, fa / np.where(x, fa - fb, 1), 0); acc += x[..., None] * (A(a) + t[..., None] * (A(b) - A(a))); cnt += x
    on = cnt > 0; vid = np.full(on.shape, -1); vid[on] = np.arange(on.sum()); V = (np.argwhere(on) + acc[on] / cnt[on][:, None]) * step + A([gx[0], gh[0], gs[0]]); Q = []
    for ax in range(3):
        o1, o2 = [k for k in range(3) if k != ax]; s0 = [slice(1, -1)] * 3; s0[ax] = slice(0, -1); s1 = list(s0); s1[ax] = slice(1, None); a, b = I[tuple(s0)], I[tuple(s1)]; W = np.argwhere(a != b) + A([1 if k != ax else 0 for k in range(3)]); fl = a[a != b]; g = lambda d1, d2: vid[tuple((W - (np.eye(3, dtype=int)[o1] * d1 + np.eye(3, dtype=int)[o2] * d2)).T)]; q = np.stack([g(1, 1), g(0, 1), g(0, 0), g(1, 0)], 1); q = np.where((fl ^ (ax == 1))[:, None], q, q[:, ::-1]); Q.append(q[(q >= 0).all(1)])
    return V, np.concatenate(Q)

def grad(P, c, e=.004): return nrm(np.stack([body(P + np.eye(3)[k] * e, c) - body(P - np.eye(3)[k] * e, c) for k in range(3)], -1))
def settle(P, c, n=4):
    for _ in range(n): P = P - grad(P, c) * np.clip(body(P, c), -.02, .02)[:, None]
    return P

# ------------------------------------------------------------------ pictures, 400 px per metre
PX = 400; N = 2048; PAD = .02     # half views start a little beyond the middle
VIEW = {'side': (0, 0, 1960, 820), 'top': (0, 830, 1960, 385), 'front': (0, 1225, 385, 815), 'rear': (395, 1225, 385, 815)}   # left, bottom, width, height in pixels
SW = dict(dark=(800, 1240, 60, 60), paint=(870, 1240, 60, 60), rubber=(940, 1240, 60, 60), chrome=(1010, 1240, 60, 60), plate=(800, 1320, 460, 100), wheel=(1330, 1235, 700, 700))
class Sheet:
    def __init__(s): s.c = np.full((N, N, 3), .93, np.float32); s.m = np.ones((N, N), np.float32); s.r = np.full((N, N), .24, np.float32); s.t = np.zeros((N, N), np.float32); s.h = np.zeros((N, N), np.float32)
    def on(s, d, col=None, mask=0., rough=.5, metal=0., height=None, soft=1., amount=1.):
        """lays a material over everything where d < 0; d in metres in the current view"""
        a = np.clip(.5 - d * PX / soft, 0, 1) * amount; sl = s.sl
        if col is not None: s.c[sl] = s.c[sl] * (1 - a[..., None]) + np.asarray(col) * a[..., None]; s.m[sl] = s.m[sl] * (1 - a) + mask * a; s.r[sl] = s.r[sl] * (1 - a) + rough * a; s.t[sl] = s.t[sl] * (1 - a) + metal * a
        if height is not None: s.h[sl] = s.h[sl] * (1 - a) + (s.h[sl] * 0 + height) * a
    def gap(s, d, w=.0036): s.on(d - w, (.02, .02, .02), 0, .8, 0, -.0025)
    def view(s, name, ox, oy): L, B, W, H = VIEW[name]; s.sl = (slice(B, B + H), slice(L, L + W)); y, x = np.mgrid[0:H, 0:W]; return (x + .5) / PX + ox, (y + .5) / PX + oy
GLASS = hexc('49575d')
def pane(S, d, u, v, lo, hi, dark=None):
    S.on(d - .020, (.03, .03, .032), 0, .55, 0, -.002); sky = ss(lo, hi, v)[..., None]; col = GLASS * (.55 + .75 * sky)
    if dark is not None: col = col * (1 - .20 * np.clip(.5 - dark * PX / 14, 0, 1)[..., None])
    S.on(d, col, 0, .05, .55, -.009)
def paint(k, c, S):
    b0, b1 = c['bump']; blk = (.045, .046, .048); L = c['side'][2][0]; Lr = c['side'][9][0] if k != 'b' else c['side'][8][0]; r = np.random.default_rng(ord(k)); low = c['side'][-1][1]
    # side
    x, h = S.view('side', -2.45, 0); S.h[S.sl] += .004 * np.exp(-((h - (.70 if k != 'b' else .90)) / .010) ** 2) + .003 * np.exp(-((h - .50) / .012) ** 2)
    for g in c['gaps']: S.gap(path(x, h, g))
    S.on(low + .075 - h, None) ; S.on(h - (low + .085), blk, 0, .7, 0, .004)                      # sill
    S.on(np.maximum(rbox(x, h, Lr - .1, L + .1, b0 + .01, b1 - .01), 1.60 - np.abs(x)), blk, 0, .62, 0, .0)   # bumper wraps round
    for w in c['wins']:
        lo, hi = min(v[1] for v in w), max(v[1] for v in w); sil = np.full(x.shape, 9.)
        for q in c['seats']: sil = np.minimum(sil, np.minimum(rbox(x + (h - lo) * .25, h, q - .16, q + .02, lo - .5, lo + (hi - lo) * .52, .05), rbox(x + (h - lo) * .25, h, q - .14, q - .01, lo + (hi - lo) * .40, lo + (hi - lo) * .78, .05)))
        pane(S, poly(x, h, w) - .012, x, h, lo, hi, sil)
    for hx, hh in c['handles']: S.on(rbox(x, h, hx - .085, hx + .085, hh - .026, hh + .026, .024), (.10, .10, .10), .9, .4, 0, -.008); S.on(rbox(x, h, hx - .075, hx + .075, hh - .004, hh + .018, .010), blk if k == 'c' else (.93, .93, .93), 0 if k == 'c' else 1, .3, 0, .012)
    lh0, lh1 = c['lamp'][2:]; S.on(np.maximum(rbox(x, h, L - .165, L + .2, lh0, lh1, .02), 0 * x - 1), hexc('d98a35'), 0, .12, .1, -.002); th0, th1 = c['tail'][2:]; S.on(rbox(x, h, Lr - .2, Lr + (.13 if k != 'b' else .09), th0, th1, .02), hexc('a3211c'), 0, .14, .1, -.002)
    if k == 'a': S.gap(rbox(x, h, -1.60, -1.42, .70, .87, .03).__abs__(), .002)
    if k == 'b': S.on(np.abs(h - 1.045) - .004, (.05, .05, .05), 0, .6, 0, -.004, amount=1. ); S.on(np.maximum(np.abs(h - .60) - .030, np.abs(x) - 2.12), blk, 0, .6, 0, .010)
    if k == 'c': S.on(np.maximum(np.abs(h - .56) - .022, np.abs(x) - 2.3), blk, 0, .6, 0, .008)
    dirt = ss(low + .55, low, h) * (.35 + .65 * r.random((N // 32 + 1, N // 32 + 1)).repeat(32, 0).repeat(32, 1)[S.sl[0], S.sl[1]] * 0 + .35)
    sp = ss(.36, .0, np.minimum(np.hypot(x - c['ax'][0] + .25, h - .30), np.hypot(x - c['ax'][1] + .25, h - .30))); S.c[S.sl] *= (1 - (.22 * dirt + .25 * sp)[..., None] * A([.8, .95, 1.1])); S.r[S.sl] = np.minimum(1, S.r[S.sl] + .35 * dirt + .2 * sp)
    # top: v = |s|
    x, s = S.view('top', -2.45, -PAD)
    for g in c['hood']: S.gap(path(x, s, g))
    if 'bed' in c: x0, x1, z0, w = c['bed']; S.on(rbox(x, s, x0, x1, -1, w, .02), hexc('26282a') * (.8 + .4 * ((s / .11) % 1 > .5))[..., None], 0, .75, 0, 0.); S.h[S.sl] += .006 * ((s / .11) % 1 > .5) * (rbox(x, s, x0, x1, -1, w, .02) < 0)
    else: S.h[S.sl] += .004 * np.exp(-((((s + .06) / .17) % 1 - .5) / .12) ** 2) * (x < .1) * (x > -1.5) * (s < .55) * (k == 'b')
    lo, hi = c['shield'][3][0], c['shield'][0][0]; pane(S, poly(x, s, c['shield']) - .012, x, hi + lo - x, lo, hi, rbox(x, s, lo - .1, lo + .10, .22, .50, .08)); bx = hi + .015
    S.on(np.maximum(path(x, s, [(bx, .05), (bx - .055, .60)]) - .008, -1), blk, 0, .6, 0, .006); S.on(path(x, s, [(bx + .02, 0), (bx, .60)]) - .020, (.03, .03, .03), 0, .7, 0, -.006)
    # front: u = |s|, v = h
    s, h = S.view('front', -PAD, 0); u0, u1, z0, z1 = c['lamp']; S.on(rbox(s, h, -1, 2, b0 + .01, b1 - .01, .0), blk, 0, .62, 0, 0.); S.gap(np.abs(h - (z1 + .035)) + 0 * s, .0025)
    d = rbox(s, h, u0, u1, z0, z1, .025); S.on(d - .010, (.03, .03, .03), 0, .5, 0, -.004); rr = np.hypot(s - (u0 + (u1 - u0) * .40), h - (z0 + z1) / 2); S.on(d, (A([.80, .82, .84]) * (.45 + .55 * ss(.075, .0, np.abs(rr - .035)))[..., None]), 0, .08, .75, -.004); S.on(rr - .038, (.95, .95, .92), 0, .06, .2, .0); S.on(np.maximum(d, u0 + (u1 - u0) * .80 - s), hexc('e2963c'), 0, .1, .1, -.003); S.h[S.sl] += .0012 * np.sin(s * 520) * (d < 0)
    g0, g1, z2, z3 = c['grille']; d = rbox(s, h, -1, g1, z2, z3, .02); S.on(d, (.03, .03, .032), 0, .6, 0, -.012); S.on(np.maximum(d + .010, np.abs(((h - z2) / .026) % 1 - .5) * .026 - .0055), (.16, .16, .165), 0, .35, .4, .0); S.on(rbox(s, h, -1, .045, (z2 + z3) / 2 - .028, (z2 + z3) / 2 + .028, .012), hexc('c9ccce'), 0, .25, .8, .004)
    S.on(rbox(s, h, -1, .42, b0 - .085, b0 - .015, .015), (.025, .025, .027), 0, .7, 0, -.012); S.on(np.hypot(s - .58, h - b0 + .045) - .036, (.75, .77, .78), 0, .1, .6, -.004)
    # rear
    s, h = S.view('rear', -PAD, 0); S.on(rbox(s, h, -1, 2, b0 + .01, b1 - .01, .0), blk, 0, .62, 0, 0.)
    for g in c['rgap']: S.gap(path(s, h, g))
    w = c['back']; pane(S, poly(s, h, w + [(-.6, 1.2)]) - .012, s, h, min(v[1] for v in w), max(v[1] for v in w), rbox(s, h, .22, .50, 0, min(v[1] for v in w) + .20, .06)); u0, u1, z0, z1 = c['tail']; d = rbox(s, h, u0, u1, z0, z1, .02); S.on(d - .008, (.03, .03, .03), 0, .5, 0, -.003); S.on(d, hexc('ab231d'), 0, .10, .1, -.002); t = (h - z0) / (z1 - z0) if k != 'a' else (s - u0) / (u1 - u0); S.on(np.maximum(d, np.abs(t - .5) - .13), hexc('e8e6e0'), 0, .1, .2, -.002); S.on(np.maximum(d, .68 - t), hexc('d98a35'), 0, .1, .1, -.002); S.h[S.sl] += .0010 * np.sin(h * 560) * (d < 0)
    S.on(rbox(s, h, -1, .30, b1 + .055, b1 + .195, .02), (.93, .93, .93), 1, .3, 0, -.012); S.on(np.minimum(path(s, h, [(.0, w[-1][1] + .03), (.36, w[-1][1] + .06)]) - .007, 9) if k == 'a' else d * 0 + 1, blk, 0, .6, 0, .008); S.on(rbox(s, h, .06, .16, b1 + .205, b1 + .222, .006), hexc('c9ccce'), 0, .3, .7, .006)
    # swatches, plate, wheel
    def box(n): L, B, W, H = SW[n]; S.sl = (slice(B, B + H), slice(L, L + W)); y, x = np.mgrid[0:H, 0:W]; return (x + .5) / W, (y + .5) / H, W, H
    for n, col, m, ro, me in (('dark', (.022, .022, .023), 0, .9, 0), ('rubber', (.045, .045, .046), 0, .82, 0), ('chrome', (.6, .61, .62), 0, .3, .8)): box(n); S.c[S.sl] = col; S.m[S.sl] = m; S.r[S.sl] = ro; S.t[S.sl] = me
    x, y, W, H = box('plate'); im = Image.new('RGB', (W, H), (232, 230, 220)); D = ImageDraw.Draw(im); ft = ImageFont.truetype(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'assets', 'fonts', 'ui_bold.ttf'), 76); tx = {'a': 'VH 2714', 'b': 'VH 0386', 'c': 'VH 5190'}[k]; D.rounded_rectangle((3, 3, W - 4, H - 4), 14, outline=(40, 52, 70), width=5); D.text((W / 2, H / 2), tx, font=ft, fill=(34, 44, 60), anchor='mm'); S.c[S.sl] = np.asarray(im, np.float32)[::-1] / 255; S.m[S.sl] = 0; S.r[S.sl] = .35
    x, y, W, H = box('wheel'); X, Y = x * 2 - 1, y * 2 - 1; q = np.hypot(X, Y); an = np.arctan2(Y, X); rim = .70; S.c[S.sl] = (.045, .045, .046); S.m[S.sl] = 0; S.r[S.sl] = .80; S.t[S.sl] = 0; H0 = np.zeros((H, W)); H0 += .006 * np.exp(-((q - .86) / .03) ** 2) + .004 * np.exp(-((q - .95) / .015) ** 2); al = hexc('a9adb0'); spk = {'a': 5, 'b': 8, 'c': 6}[k]; w = np.abs(((an / (2 * np.pi) * spk) % 1) - .5) * 2 * np.pi / spk * 2 * q / 2; sp = w - (.105 - .035 * q if k != 'b' else .19 * q + .02); hole = smax(smax(q - .60, .235 - q, .03), -sp if k != 'b' else sp - .055, .03); d = q - rim; put = lambda d, col, ro, me, hh=None: (S.on(d * 700 / 2 / PX, col, 0, ro, me), H0.__iadd__(0) if hh is None else H0.__setitem__(d < 0, hh))
    put(d, al, .32, .75, .0); H0 += .010 * ss(.05, .0, np.abs(q - .665)); hh = (hole < 0); put(hole, (.030, .030, .032), .7, .1, -.03); disc = np.maximum(hole, smax(q - .50, .24 - q, .01)); put(disc, (.20, .20, .205), .45, .6, -.026); put(q - .155, al * .92, .35, .7, .004); put(q - .070, (.10, .10, .105), .4, .3, .008)
    for i in range(5): put(np.hypot(X - .118 * math.cos(i * 1.2566 + .3), Y - .118 * math.sin(i * 1.2566 + .3)) - .017, (.25, .25, .26), .4, .7, .001)
    S.h[S.sl] = H0 * .6; S.c[S.sl] *= (.86 + .14 * r.random((H, W)))[..., None]; S.c[S.sl] *= np.where(q < rim, 1 - .30 * ss(.3, .7, q) * (q < rim), 1)[..., None]

def save(S, out, k):
    H = S.h.copy()
    for ax in (0, 1): H = np.roll(H, 1, ax) * .25 + H * .5 + np.roll(H, -1, ax) * .25
    nx = -(np.roll(H, -1, 1) - np.roll(H, 1, 1)) * .5 * PX * .45; ny = -(np.roll(H, -1, 0) - np.roll(H, 1, 0)) * .5 * PX * .45; l = np.sqrt(nx * nx + ny * ny + 1); occ = 1 - .5 * np.clip(-S.h / .010, 0, 1) * (S.m > .5)
    J = lambda a, n, z=N: Image.fromarray((np.clip(a[::-1], 0, 1) * 255 + .5).astype(np.uint8)).resize((z, z), Image.LANCZOS).save(f'{out}/cars_{k}_{n}.jpg', quality=90, subsampling=0, optimize=True)
    J(S.c, 'c'); J(np.stack([nx / l * .5 + .5, ny / l * .5 + .5, S.m], -1), 'n'); J(np.stack([occ, S.r, S.t], -1), 'o', 1024)

def dress(V, Nn, T, c):
    """picks a view per triangle and unrolls: position, normal, tangent, uv, light"""
    P = V[T]; m = P.mean(1); n = nrm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])); s = np.where(m[:, 2] >= 0, 1., -1.); x, h, a = m[:, 0], m[:, 1], np.abs(m[:, 2]); well = np.zeros(len(T), bool)
    for q in c['ax']: r = np.hypot(x - q, h - c['R'] * .98); well |= (r < c['R'] + .066) & (a > .40) & ((np.abs(n[:, 2]) < .75) | (a < .56))
    under = (n[:, 1] < -.55) & (h < .75); mx, mh = c['mirror']; mir = (np.hypot(x - mx, h - mh) < .20) & (a > .885); screen = (n[:, 0] > 0) & (h > c['shield_h']); nose = np.abs(n[:, 0]) > np.maximum(np.abs(n[:, 2]) * 1.05, np.abs(n[:, 1]) * np.where(screen, 2.4, .80)); up = (n[:, 1] > np.abs(n[:, 2]) * 1.15) & ~nose; v = np.where(nose, np.where(n[:, 0] > 0, 2, 3), np.where(up, 1, 0))
    if 'bed' in c: x0, x1, z0, w = c['bed']; inb = (x > x0 - .01) & (x < x1 + .01) & (a < w + .01) & (h > z0 - .02) & ~up; under |= inb
    v = np.where(mir, 5, np.where(well | under, 4, v)); uv = np.zeros((len(T), 3, 2)); tan = np.zeros((len(T), 3, 4)); X, H, Sg = P[..., 0], P[..., 1], np.abs(P[..., 2])
    for i, (nm, u, w, t, sign) in enumerate((('side', X + 2.45, H, [1, 0, 0], 1), ('top', X + 2.45, Sg + PAD, [1, 0, 0], -1), ('front', Sg + PAD, H, [0, 0, 1], -1), ('rear', Sg + PAD, H, [0, 0, 1], 1))):
        k = v == i; L, B, _, _ = VIEW[nm]; uv[k] = np.stack([(L + u[k] * PX) / N, (B + w[k] * PX) / N], -1); d = np.tile(A(t, float), (k.sum(), 1)); d *= s[k][:, None] if i > 1 else 1; tan[k, :, :3] = d[:, None]; tan[k, :, 3] = (s[k] * sign)[:, None]
    for i, nm in ((4, 'dark'), (5, 'paint')): k = v == i; L, B, W, H_ = SW[nm]; uv[k] = [(L + W / 2) / N, (B + H_ / 2) / N]; tan[k] = [1, 0, 0, 1]
    # normals of a corner may not tilt away from its flat triangle in the smoothing of tiny pieces
    nn = Nn[T]; light = np.clip(.42 + (H - .22) * .9, .3, 1) * np.where((v == 4)[:, None], .45, 1.); t3 = tan[..., :3] - nn * (tan[..., :3] * nn).sum(-1, keepdims=True); tan[..., :3] = nrm(t3); return P.reshape(-1, 3), nn.reshape(-1, 3), tan.reshape(-1, 4), uv.reshape(-1, 2), light.ravel()

def write(path, p, n, t, uv, light):
    key = np.round(np.concatenate([p * 4000, n * 60, t[:, 3:], uv * 16384], 1)).astype(np.int64); _, f, inv = np.unique(key, axis=0, return_index=True, return_inverse=True); np.savez(path, pos=p[f].astype(np.float32), nrm=n[f].astype(np.float32), tan=t[f].astype(np.float32), uv=uv[f].astype(np.float32), region=np.clip(light[f] * 255, 0, 255).astype(np.int16), idx=inv.ravel().reshape(-1, 3).astype(np.uint32)); print(os.path.basename(path), len(f), 'verts', len(p) // 3, 'tris')

def lathe(prof, n, close=False):
    """profile (radius, s) turned round the s axis -> triangles, outward normals from the profile"""
    pr = A(prof, float); an = np.linspace(0, 2 * np.pi, n + 1); P = np.stack([pr[:, None, 0] * np.cos(an), pr[:, None, 0] * np.sin(an), np.repeat(pr[:, 1:2], n + 1, 1)], -1); d = np.gradient(pr, axis=0); nr = nrm(np.stack([-d[:, 1], d[:, 0]], 1)); Q = np.stack([nr[:, None, 0] * np.cos(an), nr[:, None, 0] * np.sin(an), np.repeat(nr[:, 1:2], n + 1, 1)], -1); T = []
    for i in range(len(pr) - 1):
        for j in range(n): T += [(i, j), (i, j + 1), (i + 1, j + 1), (i, j), (i + 1, j + 1), (i + 1, j)]
    T = A(T); p, q = P[T[:, 0], T[:, 1]], Q[T[:, 0], T[:, 1]]; t = p.reshape(-1, 3, 3); g = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]); ok = np.linalg.norm(g, axis=1) > 1e-9; fl = (g * q.reshape(-1, 3, 3).mean(1)).sum(1) < 0; t[fl] = t[fl][:, ::-1]; q = q.reshape(-1, 3, 3); q[fl] = q[fl][:, ::-1]; return t[ok].reshape(-1, 3), q[ok].reshape(-1, 3)

def wheel(c, path):
    R = c['R']; w = .098; p, n = lathe([(.02, .055), (R * .16, .060), (R * .30, .046), (R * .58, .040), (R * .655, .072), (R * .70, .080), (R * .78, .094), (R * .90, .100), (R * .965, .086), (R, .060), (R, -.060), (R * .95, -.090), (R * .70, -.085), (R * .68, 0), (.02, 0)], 20); L, B, W, H = SW['wheel']; face = p[:, 2] > .03; uv = np.stack([(L + (p[:, 0] / R * .5 + .5) * W) / N, (B + (p[:, 1] / R * .5 + .5) * H) / N], 1); tr = face.reshape(-1, 3).all(1).repeat(3); D = SW['rubber']; uv = np.where(tr[:, None], uv, A([(D[0] + 30) / N, (D[1] + 30) / N])); t = np.tile(A([1., 0, 0, 1]), (len(p), 1)); lt = np.where(tr, .55 + .45 * ss(.0, .3, np.hypot(p[:, 0], p[:, 1]) / R), .8); write(path, p, n, t, uv, lt)

def march(o, d, c, far=1.2):
    t = np.zeros(len(o))
    for _ in range(70): t += np.clip(body(o + d * t[:, None], c), -.05, .08) * .8
    return o + d * t[:, None]
def lamps(c, path, rect, sign, plate=False):
    u0, u1, z0, z1 = rect; U, Vv = np.meshgrid(np.linspace(u0 + .012, u1 - .012, 7), np.linspace(z0 + .010, z1 - .010, 4)); out = []
    for sd in (1, -1):
        o = np.stack([np.full(U.size, sign * 2.75), Vv.ravel(), U.ravel()], 1); q = march(o, np.tile(A([-sign, 0., 0]), (U.size, 1)), c); q[:, 0] += sign * .006; q[:, 2] *= sd; g = q.reshape(4, 7, 3)
        for i in range(3):
            for j in range(6): out += [g[i, j], g[i, j + 1], g[i + 1, j + 1], g[i, j], g[i + 1, j + 1], g[i + 1, j]]
    p = A(out); t = p.reshape(-1, 3, 3); f = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])[:, 0] * sign < 0; t[f] = t[f][:, ::-1]; write(path, t.reshape(-1, 3), np.tile(A([sign, 0., 0]), (len(p), 1)), np.tile(A([0, 0, 1., 1]), (len(p), 1)), np.zeros((len(p), 2)) + .5, np.ones(len(p)))

def plates(c):
    """two flat plates standing 5 mm off the body"""
    L, B, W, H = SW['plate']; b0, b1 = c['bump']; R = []
    for sg, z in ((1, (b0 + b1) / 2), (-1, b1 + .125 if 'bed' not in c else b1 + .0 - .10)):
        w, hh = .235, .054; q = march(A([[sg * 2.75, z, 0.], [sg * 2.75, z, .2]]), np.tile(A([-sg, 0., 0]), (2, 1)), c); X = q[:, 0].max() + .006 if sg > 0 else q[:, 0].min() - .006; r = A([0, 0, -1.]) * sg; C = [A([X, z - hh, 0]) - r * w * -1 * -1, A([X, z - hh, 0]) + r * w, A([X, z + hh, 0]) + r * w, A([X, z + hh, 0]) - r * w]; U = [(L, B), (L + W, B), (L + W, B + H), (L, B + H)]; n = A([sg, 0., 0]); I = [0, 1, 2, 0, 2, 3]
        if np.cross(C[1] - C[0], C[2] - C[0]) @ n < 0: I = [0, 2, 1, 0, 3, 2]
        R.append((A([C[i] for i in I]), np.tile(n, (6, 1)), np.tile(np.append(r, 1.), (6, 1)), A([U[i] for i in I], float) / N, np.ones(6)))
    return [np.concatenate(a) for a in zip(*R)]

def discs(c):
    """wheels of the far model: one eight-cornered picture each"""
    L, B, W, H = SW['wheel']; R = []; w = max(v[1] for v in c['plan']) - .02
    for ax in c['ax']:
        for sd in (1, -1):
            an = np.arange(9) * math.pi / 4; q = np.stack([np.cos(an), np.sin(an)], 1); I = []
            for i in range(8): I += [(0, 0), q[i], q[i + 1]] if sd > 0 else [(0, 0), q[i + 1], q[i]]
            I = A(I, float); R.append((np.stack([ax + I[:, 0] * c['R'], c['R'] + I[:, 1] * c['R'], np.full(24, sd * w)], 1), np.tile(A([0, 0, sd * 1.]), (24, 1)), np.tile(A([1., 0, 0, sd]), (24, 1)), np.stack([(L + (I[:, 0] * .5 + .5) * W) / N, (B + (I[:, 1] * .5 + .5) * H) / N], 1), np.ones(24)))
    return [np.concatenate(a) for a in zip(*R)]

def thin(V, Q, want):
    import bpy; from kit import reset; from board import mesh
    reset(); o = mesh('c', V.tolist(), Q.tolist()); bpy.context.view_layer.objects.active = o; m = o.modifiers.new('d', 'DECIMATE'); m.ratio = want / (2 * len(Q)); bpy.ops.object.modifier_apply(modifier='d'); me = o.data; me.calc_loop_triangles(); co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', co); t = np.empty(len(me.loop_triangles) * 3, np.int32); me.loop_triangles.foreach_get('vertices', t); return co.reshape(-1, 3).astype(float), t.reshape(-1, 3)

def make(k, wd):
    out = wd + '/out'; c = CAR[k]; S = Sheet(); paint(k, c, S); save(S, out, k); V, Q = nets(c, .022); V = settle(V, c); V[:, 2] = np.where(np.abs(V[:, 2]) < .012, 0, V[:, 2]); keep = V[Q][..., 2].max(1) > 1e-6; Q = Q[keep]
    t = V[Q]; g = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]); f = (g * grad(t.mean(1), c)).sum(1) < 0; Q[f] = Q[f][:, ::-1]
    for name, want in (('', 2900), ('_far', 330)):
        v, T = thin(V, Q, want); mid = np.abs(v[:, 2]) < .006; v[mid, 2] = 0; v = np.maximum(v, [-9, -9, 0]); n = grad(v, c, .006 if not name else .012); n[mid, 2] = 0; n = nrm(n); v2 = v * [1, 1, -1]; n2 = n * [1, 1, -1]; P = np.concatenate([v, v2]); Nn = np.concatenate([n, n2]); T = np.concatenate([T, T[:, ::-1] + len(v)]); parts = list(dress(P, Nn, T, c))
        if not name: parts = [np.concatenate([a, b]) for a, b in zip(parts, plates(c))]
        else: parts = [np.concatenate([a, b]) for a, b in zip(parts, discs(c))]
        write(f'{out}/cars_{k}{name}.npz', *parts)
    wheel(c, f'{out}/cars_{k}_wheel.npz'); lamps(c, f'{out}/cars_{k}_head.npz', c['lamp'], 1); lamps(c, f'{out}/cars_{k}_tail.npz', c['tail'], -1); print(k, 'length', round(V[:, 0].max() - V[:, 0].min(), 2), 'width', round(2 * V[:, 2].max(), 2), 'height', round(V[:, 1].max(), 2))
if __name__ == '__main__': make(sys.argv[2], sys.argv[1])
