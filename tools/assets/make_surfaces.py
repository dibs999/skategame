"""Paints the surfaces no photo fits: windows, curtain wall, glass, kerb paint, painted steel, galvanised pipe.
Everything tiles. usage: make_surfaces.py [name ...]   -> assets/textures/gen_<name>_{c,n,o}.jpg"""
import os, sys
import numpy as np
from PIL import Image
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'assets', 'textures')

def noise(h, w, lo, hi, seed, ax=1.0, power=1.0):
    """Periodic noise with wavelengths between lo and hi pixels; ax > 1 stretches it along x."""
    r = np.random.default_rng(seed); f = np.fft.rfft2(r.standard_normal((h, w))); fy = np.fft.fftfreq(h)[:, None]; fx = np.fft.rfftfreq(w)[None] * ax; k = np.sqrt(fx * fx + fy * fy); k[0, 0] = 1
    m = np.exp(-(k * lo) ** 2) * (1 - np.exp(-(k * hi) ** 2)) / k ** power; m[0, 0] = 0; n = np.fft.irfft2(f * m, (h, w)); n /= n.std() * 5; return np.clip(n + .5, 0, 1)
def ss(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def rgb(h): return np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)], np.float32) / 255
def mix(a, b, t): t = np.asarray(t)[..., None] if np.ndim(t) == 2 else t; return a * (1 - t) + b * t
def flat(h, w, c): return np.broadcast_to(rgb(c), (h, w, 3)).copy()
def normal(ht, px_per_m):
    """height in metres -> OpenGL normal map"""
    dx = (np.roll(ht, -1, 1) - np.roll(ht, 1, 1)) * .5 * px_per_m; dy = (np.roll(ht, -1, 0) - np.roll(ht, 1, 0)) * .5 * px_per_m; n = np.stack([-dx, dy, np.ones_like(ht)], -1); return n / np.linalg.norm(n, axis=-1, keepdims=True) * .5 + .5
def save(name, c, n, ao, ro, me, q=88):
    for s, a in (('c', c), ('n', n), ('o', np.stack([ao, ro, me], -1))): Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8)).save(os.path.join(OUT, f'gen_{name}_{s}.jpg'), quality=q, optimize=True)
def soft(a):
    for ax in (0, 1): a = np.roll(a, 1, ax) * .25 + a * .5 + np.roll(a, -1, ax) * .25
    return a
def load(name): return np.asarray(Image.open(os.path.join(OUT, name)).convert('RGB'), np.float32) / 255

def curb(name, col, worn):
    """Kerb paint on the concrete of ph_concrete_wall_007 (2.16 m), rolled on, chipped and waxed."""
    base, nr, o = (load(f'ph_concrete_wall_007_{s}.jpg') for s in 'cno'); h, w = base.shape[:2]; lum = base.mean(-1); lum = (lum - lum.mean()) / lum.std()
    big = noise(h, w, 40, 400, 3 + worn); mid = noise(h, w, 9, 70, 5 + worn); fine = noise(h, w, 1.5, 9, 7 + worn); scr = noise(h, w, 1.2, 14, 9 + worn, .06)
    k = big * .45 + mid * .38 + fine * .17 - .05 * np.clip(-lum, 0, 2); paint = 1 - ss(.60, .615, k); thin = ss(.50, .60, k)
    scr = ss(.70, .76, scr + .10 * (big - .5)); paint *= 1 - scr * .85
    c = rgb(col) * (.92 + .16 * noise(h, w, 60, 500, 11))[..., None] * (1 + .05 * lum)[..., None]; c = mix(c, c * .55 + rgb('b9ada0') * .45, ss(.5, .8, mid) * .22 + thin * .15)
    grime = ss(.52, .80, noise(h, w, 20, 200, 13)) * .28; c = mix(c, rgb('4a433b'), grime); bare = base * np.array([1.06, 1.05, 1.03]); c = mix(bare, c, paint)
    ht = paint * .0007 + fine * .00015; a = normal(ht, w / 2.16); n = np.concatenate([(nr[..., :2] - .5) * (1 - .45 * paint)[..., None] + (a[..., :2] - .5), np.ones((h, w, 1)) * .5], -1) * 2; n[..., 2] = np.sqrt(np.clip(1 - n[..., 0] ** 2 - n[..., 1] ** 2, .05, 1)); n = n * .5 + .5
    save(name, c, n, o[..., 0], np.where(paint > .5, .46 + .14 * mid + .2 * grime, .84), np.zeros((h, w)))

def steel():
    """Industrial enamel, 1.2 m: orange peel, dust, a few chips. Neutral grey, the game tints it."""
    n = 512; a = noise(n, n, 60, 300, 21); b = noise(n, n, 6, 40, 22); f = noise(n, n, 1.2, 5, 23); chip = ss(.78, .82, b * .6 + noise(n, n, 2, 14, 24) * .4 + .10 * (a - .5)); run = noise(n, n, 3, 60, 25, 9).T
    c = flat(n, n, '8f9296') * (.95 + .10 * a + .03 * (f - .5))[..., None]; c = mix(c, rgb('6d675e'), ss(.55, .9, run) * .22); c = mix(c, rgb('5b4636'), chip * .8)
    save('steel', c, normal(f * .00012 - chip * .0003, n / 1.2), np.ones((n, n)), .44 + .12 * a + .3 * chip, .10 * np.ones((n, n)), 90)

def pipe():
    """Galvanised and ground bare by trucks, .5 m"""
    n = 256; a = noise(n, n, 14, 60, 31); f = noise(n, n, 1.1, 4, 32); s = noise(n, n, 1.1, 5, 33, .05)
    c = flat(n, n, 'c4c8cb') * (.93 + .12 * a + .08 * (s - .5))[..., None]; save('pipe', c, normal((f - .5) * .00004 + (s - .5) * .00004, n / .5), np.ones((n, n)), .27 + .16 * a + .10 * s, .92 * np.ones((n, n)), 90)

def glass():
    """Plain pane, 2 m: rain spots, wiped arcs"""
    n = 256; a = noise(n, n, 20, 160, 41); d = ss(.72, .8, noise(n, n, 1.5, 8, 42)); c = flat(n, n, '7f8f94') * (.9 + .2 * a)[..., None]; c = mix(c, rgb('6f7470'), .10 * a + .10 * d); save('glass', c, normal((a - .5) * .0004, n / 2.), np.ones((n, n)), .06 + .10 * a + .2 * d, np.zeros((n, n)) + .55, 90)

def tower():
    """Curtain wall, 12 m square: 8 bays of 1.5 m, 3 floors of 4 m. Neutral, the game tints it."""
    N = 1024; m = N / 12; r = np.random.default_rng(5); c = np.zeros((N, N, 3), np.float32); ht = np.zeros((N, N), np.float32); ro = np.zeros((N, N), np.float32); me = np.zeros((N, N), np.float32); yy, xx = np.mgrid[0:N, 0:N]; X = (xx + .5) / m; Y = (N - yy - .5) / m   # Y up
    bx = np.floor(X / 1.5).astype(int); by = np.floor(Y / 4).astype(int); fx = X - bx * 1.5; fy = Y - by * 4; tone = r.uniform(.90, 1.10, (3, 8)); tilt = r.normal(0, .010, (3, 8, 2)); blind = r.choice([0, 0, 0, .25, .4, .55], (3, 8)); warm = r.random((3, 8)) > .86
    T = tone[by, bx]; span = fy < .85; mull = (fx < .035) | (fx > 1.465); trans = (np.abs(fy - .85) < .035) | (fy > 3.965) | (fy < .035) | (np.abs(fy - 1.75) < .02)
    g = rgb('4c5c64') * (T * (.75 + .25 * fy / 4))[..., None]; bl = (fy > 4 - .04 - 3.1 * blind[by, bx]) & ~span; slat = .80 + .20 * ((fy * 18) % 1 > .25); g = np.where(bl[..., None], mix(g, rgb('7c868a') * slat[..., None], .26), g); ceil = np.exp(-((fy - 3.75) / .10) ** 2) * (np.abs(((fx + .2) % .75) - .37) < .26) * warm[by, bx]; g = mix(g, rgb('ffe7bd'), np.clip(ceil * .7, 0, 1)); g = np.where((warm[by, bx] & ~span)[..., None], g * 1.12 + rgb('30230f') * .35, g)
    c = np.where(span[..., None], rgb('46535a') * T[..., None], g); fr = mull | trans; c = np.where(fr[..., None], rgb('8d9294'), c); streak = noise(N, N, 2, 80, 51, 8).T; c = c * (1 - .10 * ss(.5, .9, streak))[..., None]
    ht = np.where(mull, .05, np.where(trans, .03, 0)); hs = soft(ht); n = normal(hs, m * .25); t = tilt[by, bx]; pane = ~fr; n[..., :2] += (t * pane[..., None]) * .5 + ((noise(N, N, 40, 200, 52)[..., None] - .5) * .012 * pane[..., None])
    save('tower', c, n, np.where(fr, .9, 1.), np.where(fr, .42, np.where(span, .22, .07)) + .05 * streak, np.where(fr, .55, .10), 90)

def window():
    """Atlas of 4 x 3 punched windows, each 1 : 1.33; frame included, wall not."""
    CW, CH = 256, 340; W, H_ = 4 * CW, 3 * CH; H2 = 1024; C = np.zeros((H2, W, 3), np.float32); R = np.full((H2, W), .5, np.float32); D = np.zeros((H2, W), np.float32); M = np.zeros((H2, W), np.float32); r = np.random.default_rng(8)
    fr_cols = ['e4e0d4', 'e4e0d4', '2f3335', 'd9d3c2', '2f3335', 'e4e0d4', '55473a', 'e4e0d4', '3d4a44', '2f3335', 'e4e0d4', 'c9c3b4']; kinds = ['sash', 'sash', 'grid', 'two', 'two', 'sash', 'grid', 'two', 'sash', 'grid', 'sash', 'two']; dress = ['blind', 'curtain', 'dark', 'curtain', 'blind', 'lamp', 'dark', 'dark', 'curtain', 'blind', 'half', 'lamp']
    for i in range(12):
        ox, oy = i % 4 * CW, i // 4 * CH; h, w = CH, CW; y, x = np.mgrid[0:h, 0:w].astype(np.float32); u, v = x / w, y / h
        room = mix(flat(h, w, '232a2e'), flat(h, w, '12161a'), v); room += (np.exp(-(((u - .3) / .5) ** 2 + ((v - .15) / .3) ** 2)) * .05)[..., None]; d = dress[i]
        if d == 'lamp': room = mix(room, rgb('c98d4a'), np.clip(np.exp(-(((u - .68) / .28) ** 2 + ((v - .42) / .25) ** 2)) * .85, 0, 1)); room = mix(room, rgb('fff0cc'), np.exp(-(((u - .68) / .06) ** 2 + ((v - .40) / .05) ** 2)))
        if d in ('dark', 'lamp', 'half'):  # something on the sill, a shelf behind
            for k in range(3): px = r.uniform(.2, .8); room = np.where(((np.abs(u - px) < r.uniform(.02, .05)) & (v > r.uniform(.70, .84)))[..., None], rgb(r.choice(['4e6142', '6d5b48', '5f6b72'])) * .6, room)
        if d in ('curtain', 'half', 'lamp'):
            fold = .5 + .5 * np.sin(u * 95 + 2.5 * np.sin(u * 17 + i) + .8 * v); edge = r.uniform(.24, .34) + .05 * np.sin(v * 3); m = (u < edge) | (u > 1 - edge) if d != 'half' else v < .48; cc = rgb(r.choice(['b7ab97', 'a9a49b', '9c8a74', 'b9b9b2'])); room = np.where(m[..., None], cc * (.34 + .30 * fold)[..., None], room)
        if d == 'blind': lim = r.uniform(.45, .95); s = (v * 38) % 1; room = np.where((v < lim)[..., None], rgb('b3aea2') * (.36 + .24 * ss(0, .5, s) * ss(1, .8, s))[..., None], room); room = np.where((np.abs(v - lim) < .010)[..., None], rgb('8b877d') * .7, room)
        f, b = .062, .026; vv = v * 1.33; frame = (u < f) | (u > 1 - f) | (vv < f) | (vv > 1.33 - f * 1.2); k = kinds[i]; bar = np.abs(v - .5) < b * .75 if k == 'sash' else np.abs(u - .5) < b * .8 if k == 'two' else (np.abs(((u - .5) * 3 + .5) % 1 - .5) > .5 - b * .9) | (np.abs((v * 4) % 1 - .5) > .5 - b * .85)
        if k == 'two': bar = bar | (np.abs(v - .24) < b * .6)
        inner = frame | bar; ed = ((np.abs(u - f) < .006) | (np.abs(u - 1 + f) < .006) | (np.abs(vv - f) < .006)); g = noise(h, w, 2, 40, 60 + i); col = rgb(fr_cols[i]) * (.90 + .14 * g)[..., None]; col = mix(col, rgb('6d5a45'), ss(.80, .88, g) * .35); sh = np.where((vv > f) & (vv < f + .035) | (u > f) & (u < f + .018), .55, 1.); room = room * sh[..., None]; pic = np.where(inner[..., None], np.where(ed[..., None], col * .6, col), room)
        C[oy:oy + h, ox:ox + w] = pic; dirt = noise(h, w, 8, 80, 80 + i); R[oy:oy + h, ox:ox + w] = np.where(inner, .52, .05 + .10 * dirt); D[oy:oy + h, ox:ox + w] = np.where(frame, .05, np.where(bar, .032, 0))
    C[H_:] = C[H_ - 1]; hs = soft(D); n = normal(hs, 256 / 1.3 * .35); wob = noise(H2, W, 30, 160, 99); n[..., :2] += ((wob - .5) * .02 * (D == 0))[..., None]; save('window', C, n, np.ones((H2, W)), R, np.zeros((H2, W)), 90)

def ramp():
    """Resin-bonded ramp sheets, 2.44 x 1.22 m, two rows with staggered joints: screws, wheel marks, scuffs"""
    N = 1024; m = N / 2.44; yy, xx = np.mgrid[0:N, 0:N]; X = (xx + .5) / m; Y = (yy + .5) / m; row = (Y > 1.22).astype(int); x = (X + row * 1.22) % 2.44; y = Y % 1.22
    ex = np.minimum(x, 2.44 - x); ey = np.minimum(y, 1.22 - y); joint = np.minimum(ex, ey); a = noise(N, N, 60, 500, 71); b = noise(N, N, 5, 50, 72); f = noise(N, N, 1.1, 4, 73); mark = noise(N, N, 1.6, 26, 74, .03); mark2 = noise(N, N, 2.2, 40, 75, .02)
    base = np.where(row[..., None] == 0, rgb('8d7a66'), rgb('86735f')); c = base * (.90 + .16 * a + .05 * (b - .5) + .05 * (f - .5))[..., None]
    c = mix(c, rgb('3a332d'), ss(.66, .82, mark) * .34 + ss(.70, .84, mark2) * .30); c = mix(c, rgb('b8a894'), ss(.70, .84, noise(N, N, 1.4, 30, 76, .05)) * .22)
    sx = np.abs((x - .04 + .148) % .2966 - .148); sy = np.minimum(np.minimum(np.abs(ey - .035), np.abs(y - .41)), np.abs(y - .81)); d = np.hypot(sx, sy); screw = 1 - ss(.0045, .0060, d); ring = ss(.012, .006, d) * (1 - screw)
    c = mix(c, rgb('4a4540'), screw * .85); c = c * (1 - .35 * ring)[..., None]; j = 1 - ss(.0012, .0030, joint); c = mix(c, rgb('241f1b'), j * .85); c = c * (1 - .12 * ss(.05, .0, joint))[..., None]
    ht = -j * .0012 - screw * .0006 + (f - .5) * .00005; save('ramp', c, normal(ht, m), 1 - .5 * j, .42 + .16 * a + .10 * b, np.zeros((N, N)), 90)

def palm():
    """Palm trunk, .9 m high, half way round: rings of old leaf bases, cracks, fibres"""
    N = 512; yy, xx = np.mgrid[0:N, 0:N]; Y = 1 - (yy + .5) / N; X = (xx + .5) / N; wob = (noise(N, N, 14, 120, 81) - .5) * .075 + .012 * np.sin(X * 2 * np.pi * 3); r = ((Y + wob) * 14) % 1; ring = ss(.0, .10, r) * ss(1.0, .80, r); a = noise(N, N, 20, 200, 82); f = noise(N, N, 1.3, 26, 83, .10).T; crack = ss(.70, .80, noise(N, N, 1.6, 40, 84, .16).T)
    c = flat(N, N, '7c6f60') * (.82 + .18 * ring + .22 * (a - .5) + .20 * (f - .5))[..., None]; c = mix(c, rgb('5a4c3d'), (1 - ring) * .38 + crack * .45); c = mix(c, rgb('a99b87'), ss(.6, .9, a) * .3); ht = ring * .006 + (1 - r) * .004 * ring + f * .0012 - crack * .003; save('palm', c, normal(ht, N / .9), .55 + .45 * ring - .25 * crack, .82 + .1 * a, np.zeros((N, N)), 88)

def wax():
    """Wax, urethane and aluminium rubbed into a ledge, 2 m long and 12 cm deep, thickest at the very edge (top row)"""
    H, W = 128, 1024; y = (np.arange(H) + .5)[:, None] / H * np.ones((1, W)); s1 = noise(H, W, 1.0, 9, 91, .02); s2 = noise(H, W, 1.2, 30, 92, .035); big = noise(H, W, 30, 300, 93, .5); spot = noise(H, W, 6, 60, 94, .12); near = np.exp(-(y / .30) ** 1.4)
    a = np.clip(near * (.35 + .75 * big) + ss(.60, .80, s1) * near * .7 + ss(.68, .82, s2) * np.exp(-y / .45) * .75 + ss(.62, .80, spot) * np.exp(-y / .5) * .45, 0, 1); a *= ss(1., .75, y) * (.25 + .75 * ss(.30, .62, big)); c = flat(H, W, '1d1c1b') * (.8 + .5 * s1)[..., None]; c = mix(c, rgb('8d8a84'), ss(.80, .90, s2) * near * .5)
    Image.fromarray((np.clip(np.concatenate([c, a[..., None] * .82], -1), 0, 1) * 255 + .5).astype(np.uint8)).save(os.path.join(OUT, '..', 'models', 'wax_c.png'), optimize=True)

def stucco():
    """Fine trowelled plaster, 2 m, almost white: the game tints it"""
    N = 1024; m = N / 2; a = noise(N, N, 80, 700, 101); b = noise(N, N, 10, 60, 102); g = noise(N, N, 1.6, 7, 103); sw = noise(N, N, 5, 60, 104, .35); streak = noise(N, N, 5, 120, 105, 9).T
    c = flat(N, N, 'e6e2da') * (.93 + .10 * a + .05 * (b - .5) + .07 * (g - .5))[..., None]; c = mix(c, rgb('b9aa94'), ss(.62, .95, streak) * .16)
    ht = (g - .5) * .0016 + (b - .5) * .0016 + (sw - .5) * .0014; save('stucco', c, normal(ht, m), .90 + .10 * ss(.25, .55, g), .88 + .06 * a, np.zeros((N, N)), 86)

def siding():
    """Painted lap boards, 1.2 m square with eight boards of 15 cm, almost white"""
    N = 1024; m = N / 1.2; r = np.random.default_rng(111); yy, xx = np.mgrid[0:N, 0:N]; X = (xx + .5) / m; Y = (N - yy - .5) / m; k = np.floor(Y / .15).astype(int) % 8; t = Y / .15 - np.floor(Y / .15); tone = r.uniform(.955, 1.02, 8)[k]
    j = r.uniform(0, 1.2, 8)[k]; dj = np.abs((X - j + .6) % 1.2 - .6); joint = 1 - ss(.0010, .0028, dj); gr = noise(N, N, 1.3, 14, 112, .05); a = noise(N, N, 60, 400, 113); f = noise(N, N, 2, 18, 114)
    c = flat(N, N, 'ebe9e3') * (tone * (.95 + .06 * a + .05 * (gr - .5)))[..., None]; under = 1 - ss(.0, .075, t); c = c * (1 - .10 * ss(.55, 1., t) - .50 * under)[..., None]; c = mix(c, rgb('6e675c'), joint * .5); c = mix(c, rgb('a79c8a'), ss(.74, .84, f) * .16 * ss(.35, .05, t))
    ht = np.where(t < .05, 0., .013 * (1 - t) + .002) + (gr - .5) * .0005 - joint * .002; save('siding', c, normal(soft(ht), m), 1 - .45 * under, .50 + .10 * a + .06 * gr, np.zeros((N, N)), 90)

def trim():
    """Gloss paint on planed wood, .6 m: brush marks, a little dirt"""
    N = 512; g = noise(N, N, 1.2, 9, 121, .06); a = noise(N, N, 40, 300, 122); d = noise(N, N, 3, 30, 123); c = flat(N, N, 'eeebe4') * (.95 + .07 * a + .03 * (g - .5))[..., None]; c = mix(c, rgb('9d9382'), ss(.70, .95, d) * .22)
    save('trim', c, normal((g - .5) * .0002, N / .6), np.ones((N, N)), .38 + .14 * a, np.zeros((N, N)), 90)

def shingle():
    """Laminated roof shingles, 2 m square: ten courses, uneven tabs, mineral grit. Neutral, top of the picture = ridge"""
    N = 1024; m = N / 2; r = np.random.default_rng(131); yy, xx = np.mgrid[0:N, 0:N]; X = (xx + .5) / m; Y = (N - yy - .5) / m; k = np.floor(Y / .2).astype(int) % 10; t = Y / .2 - np.floor(Y / .2); hgt = np.zeros((N, N), np.float32); tone = np.ones((N, N), np.float32); gap = np.zeros((N, N), np.float32)
    for i in range(10):
        e = np.cumsum(np.concatenate([[0], r.uniform(.10, .24, 40)])); e = e[e < 1.94]; e = np.append(e, 2.0); q = (X + r.uniform(0, 2)) % 2.0; n_ = np.searchsorted(e, q, side='right') - 1; n_ = np.clip(n_, 0, len(e) - 2); m_ = k == i; tn = r.uniform(.76, 1.10, len(e)); up = r.integers(0, 2, len(e)); tone[m_] = tn[n_][m_]; hgt[m_] = up[n_][m_] * .004
        d = np.minimum(q - e[n_], e[n_ + 1] - q); gap[m_] = (1 - ss(.001, .004, d))[m_]
    g = noise(N, N, 1.1, 3, 132); a = noise(N, N, 60, 500, 133); shade = 1 - ss(.0, .16, t - .0) ; c = flat(N, N, 'cfcbc4') * (tone * (.90 + .16 * a + .30 * (g - .5)))[..., None]; c = c * (1 - .16 * ss(.55, 1., t) - .42 * gap * .8)[..., None]; edge = 1 - ss(.0, .05, t); c = c * (1 - .55 * edge)[..., None]
    ht = hgt + .006 * (1 - t) + (g - .5) * .0008 - gap * .003; save('shingle', c, normal(soft(ht), m), 1 - .35 * edge - .2 * gap, .90 - .06 * a, np.zeros((N, N)), 88)

def tile():
    """Barrel tiles of burnt clay, 2 m square: eight rows across, five courses. Neutral, top of the picture = ridge"""
    N = 1024; m = N / 2; r = np.random.default_rng(141); yy, xx = np.mgrid[0:N, 0:N]; X = (xx + .5) / m; Y = (N - yy - .5) / m; col = np.floor(X / .25).astype(int) % 8; u = X / .25 - np.floor(X / .25); cover = (u > .20) & (u < .80); v = Y + np.where(cover, 0., .2); k = np.floor(v / .4).astype(int) % 5; t = v / .4 - np.floor(v / .4)
    tn = r.uniform(.78, 1.12, (5, 8, 2)); warm = r.uniform(-.018, .030, (5, 8, 2)); tone = np.where(cover, tn[k, col, 0], tn[k, col, 1]); w_ = np.where(cover, warm[k, col, 0], warm[k, col, 1]); wide = .30 - .025 * t; hc = np.sqrt(np.clip(1 - ((u - .5) / wide) ** 2, 0, 1)) * .062; pu = np.where(u < .5, u, u - 1); hp = -.030 * np.sqrt(np.clip(1 - (pu / .27) ** 2, 0, 1))
    top = np.abs(u - .5) < wide; ht = np.where(top, hc + .016 * (1 - t), hp + .012 * (1 - t)); edge = 1 - ss(.0, .035, t); seam = 1 - ss(.0, .03, np.abs(np.abs(u - .5) - wide)); g = noise(N, N, 1.4, 6, 142); a = noise(N, N, 20, 200, 143); li = noise(N, N, 4, 30, 144)
    c = flat(N, N, 'd2ccc4') * (tone * (.90 + .16 * a + .12 * (g - .5)))[..., None]; c = c * (1 + w_[..., None] * np.array([1.2, .2, -.8])); c = c * (1 - .50 * seam - .48 * edge - .30 * (~top) * ss(.30, .0, np.abs(pu)))[..., None]; c = mix(c, rgb('77746a'), ss(.70, .82, li) * .30)
    save('tile', c, normal(soft(soft(ht)), m * .8), np.clip(1 - .45 * seam - .35 * edge - .30 * ~top, 0, 1), .80 + .08 * a, np.zeros((N, N)), 88)

def wear():
    """What happens to a street, 16 m square, laid over asphalt and paving in the shader.
    R tar: crack sealant (white) and dug-up, refilled patches (a third); G cracks; B stains, gum and tyre marks (dark on mid grey)"""
    from PIL import ImageDraw, ImageFilter
    N = 2048; m = N / 16; r = np.random.default_rng(151)
    def canvas(): im = Image.new('L', (N, N)); return im, ImageDraw.Draw(im)
    def poly(d, P, w, v):
        for ox in (-N, 0, N):
            for oy in (-N, 0, N): d.line([(x + ox, y + oy) for x, y in P], fill=v, width=max(1, int(round(w))), joint='curve')
    def walk(x, y, a, n, step, wob, home=.0):
        P = [(x, y)]; a0 = a
        for _ in range(n): a += r.normal(0, wob) - home * (a - a0); x += math.cos(a) * step; y += math.sin(a) * step; P.append((x, y))
        return P
    def arr(im, blur=0): return np.asarray(im.filter(ImageFilter.GaussianBlur(blur)) if blur else im, np.float32) / 255
    import math
    # Sealant: long wandering bands with side arms, edges uneven
    im, d = canvas()
    for x, y, a, n in ((100, 300, .05, 64), (1500, 0, 1.52, 58), (300, 1500, -.35, 44), (900, 900, 1.2, 26), (1750, 1250, 2.7, 30)):
        P = walk(x, y, a, n, 34, .20, .10); poly(d, P, 6.5, 255)
        for k in range(5, len(P) - 4, 11):
            if r.random() < .6: poly(d, walk(*P[k], a + r.choice([-1, 1]) * r.uniform(.8, 1.5), r.integers(5, 13), 26, .25), 5, 255)
    q = arr(im, 3.0); band = ss(.34, .46, q + .22 * (noise(N, N, 5, 40, 152) - .5))
    # Trenches and patches along the axes, a sealed joint around each
    yy, xx = np.mgrid[0:N, 0:N].astype(np.float32); patch = np.zeros((N, N), np.float32); rim = np.zeros((N, N), np.float32); wob = (noise(N, N, 20, 200, 153) - .5) * 5
    for cx, cy, hx, hy in ((620, 1160, 150, 95), (1620, 420, 88, 190), (1180, 1720, 235, 70), (250, 700, 70, 110), (1000, 330, N, 42)):
        dx = np.abs((xx - cx + N / 2) % N - N / 2) - hx if hx < N else np.full((N, N), -99., np.float32); dy = np.abs((yy - cy + N / 2) % N - N / 2) - hy; dd = np.maximum(dx, dy) + wob; patch = np.maximum(patch, 1 - ss(-1, 1.5, dd)); rim = np.maximum(rim, 1 - ss(2.0, 4.0, np.abs(dd)))
    R = np.maximum(.34 * patch, np.maximum(band, rim * .9))
    # Cracks: hairlines that fork, crazed areas
    im, d = canvas()
    for _ in range(26): P = walk(r.uniform(0, N), r.uniform(0, N), r.uniform(0, 6.3), r.integers(14, 46), 15, .42, .05); poly(d, P, r.choice([1, 2, 2, 3]), 255); [poly(d, walk(*P[k], r.uniform(0, 6.3), r.integers(4, 12), 12, .5), 1, 220) for k in range(6, len(P), 9)]
    craze = (1 - ss(.004, .016, np.abs(noise(N, N, 16, 60, 154) - .5))) * ss(.60, .68, noise(N, N, 160, 900, 155)); G = np.clip(arr(im, .7) * 1.3 + craze * .8, 0, 1)
    # Stains
    B = np.full((N, N), .5, np.float32); im, d = canvas()
    for _ in range(150):
        x, y, q_ = r.uniform(0, N), r.uniform(0, N), r.uniform(1.3, 3.4)
        for ox in (-N, 0, N):
            for oy in (-N, 0, N): d.ellipse([x + ox - q_, y + oy - q_ * r.uniform(.8, 1), x + ox + q_, y + oy + q_], fill=int(r.uniform(120, 255)))
    B -= .30 * arr(im, .6); im, d = canvas()
    for _ in range(16):
        x, y = r.uniform(0, N, 2)
        for _ in range(26):
            a, l = r.uniform(0, 6.3), abs(r.normal(0, 26)); q_ = r.uniform(2, 13) * (1 if l < 26 else .35)
            for ox in (-N, 0, N):
                for oy in (-N, 0, N): d.ellipse([x + ox + math.cos(a) * l - q_, y + oy + math.sin(a) * l - q_, x + ox + math.cos(a) * l + q_, y + oy + math.sin(a) * l + q_], fill=200)
    B -= .26 * arr(im, 5) * (.4 + 1.2 * noise(N, N, 4, 30, 156)); im, d = canvas()
    for x, y, a, n in ((200, 1900, -.25, 40), (1300, 700, .12, 30), (700, 200, 1.48, 36), (1900, 1000, 2.9, 26)):
        P = walk(x, y, a, n, 30, .025); nx, ny = -math.sin(a), math.cos(a)
        for o in (0, 1.45 * m): poly(d, [(px + nx * o, py + ny * o) for px, py in P], 21, 255)
    B -= .17 * arr(im, 3) * (.35 + 1.1 * noise(N, N, 2, 60, 157)) ; B += .05 * (noise(N, N, 60, 500, 158) - .5)
    Image.fromarray((np.clip(np.stack([R, G, B], -1), 0, 1) * 255 + .5).astype(np.uint8)).save(os.path.join(OUT, 'gen_wear_c.jpg'), quality=88, subsampling=0, optimize=True)

def paint():
    """White thermoplastic on the asphalt of ph_clean_asphalt, 2.1 m: worn off the stones, tyre dirt, cracks"""
    base, nr, o = (load(f'ph_clean_asphalt_{s}.jpg') for s in 'cno'); h, w = base.shape[:2]; lum = base.mean(-1); lum = (lum - lum.mean()) / lum.std()
    big = noise(h, w, 60, 500, 161); mid = noise(h, w, 8, 60, 162); fine = noise(h, w, 1.4, 6, 163); k = big * .30 + mid * .38 + fine * .32 + .035 * lum; on = 1 - ss(.575, .60, k); cr = 1 - ss(.004, .012, np.abs(noise(h, w, 30, 160, 164) - .5)); on *= 1 - cr * .8
    c = flat(h, w, 'dedbd2') * (.90 + .14 * big + .04 * lum)[..., None]; c = mix(c, rgb('6e6a63'), ss(.50, .85, mid) * .35 + ss(.50, .575, k) * .25); c = mix(base * 1.32, c, on); a = normal(on * .0012, w / 2.1); n = np.concatenate([(nr[..., :2] - .5) * (1 - .5 * on)[..., None] + (a[..., :2] - .5), np.zeros((h, w, 1))], -1) * 2; n[..., 2] = np.sqrt(np.clip(1 - n[..., 0] ** 2 - n[..., 1] ** 2, .05, 1)); n = n * .5 + .5
    save('paint', c, n, o[..., 0], np.where(on > .5, .55 + .15 * mid, o[..., 1]), np.zeros((h, w)))

def quay():
    """Port paving, 6 m square on ph_concrete_floor_worn_001: poured slabs with tarred joints, tyre dirt, rust runs"""
    N = 2048; m = N / 6; b, nr, o = (np.asarray(Image.fromarray((np.tile(load(f'ph_concrete_floor_worn_001_{s}.jpg'), (2, 2, 1)) * 255).astype(np.uint8)).resize((N, N), Image.LANCZOS), np.float32) / 255 for s in 'cno'); yy, xx = np.mgrid[0:N, 0:N]; X = (xx + .5) / m; Y = (yy + .5) / m; wob = (noise(N, N, 12, 90, 171) - .5) * .010
    jx = np.abs((X + wob + 3) % 6 - 3); jy = np.abs((Y + wob + 3) % 6 - 3); mid = np.abs(X + wob - 3); j = 1 - ss(.008, .014, np.minimum(jx, jy)); cut = (1 - ss(.0025, .005, np.minimum(mid, np.abs(Y + wob - 3)))) * .8; near = np.exp(-np.minimum(jx, jy) / .10); r = np.random.default_rng(172); tone = r.uniform(.92, 1.07, (2, 2))[(Y > 3).astype(int), (X > 3).astype(int)]
    big = noise(N, N, 120, 900, 173); a = noise(N, N, 10, 90, 174); chip = ss(.70, .76, noise(N, N, 3, 16, 175)) * (np.minimum(jx, jy) < .035); c = b * (tone * (.90 + .24 * big))[..., None]; c = mix(c, c * .72, ss(.62, .90, a) * .30); c = c * (1 - .16 * near)[..., None]; c = mix(c, rgb('232220'), np.clip(j + chip * .7, 0, 1) * .92); c = c * (1 - .55 * cut)[..., None]
    ht = -j * .004 - cut * .002 - chip * .003; h_ = normal(soft(ht), m); n = nr.copy(); n[..., :2] += h_[..., :2] - .5; save('quay', c, n, o[..., 0] * (1 - .3 * j), np.clip(o[..., 1] - .12 * j - .10 * ss(.6, .8, a), 0, 1), np.zeros((N, N)), 86)

def stencil():
    """Letters, digits and arrows for the yard, 4 x 4 fields on clear ground: worn paint. Goes to assets/models, it needs alpha"""
    from PIL import ImageDraw, ImageFont
    N = 1024; q = N // 4; im = Image.new('L', (N, N)); d = ImageDraw.Draw(im); f = ImageFont.truetype(os.path.join(OUT, '..', 'fonts', 'ui_display.otf'), 250)
    for i, t in enumerate('ABCD1234567890'): x0, y0, x1, y1 = f.getbbox(t); d.text((i % 4 * q + q / 2 - (x0 + x1) / 2, i // 4 * q + q / 2 - (y0 + y1) / 2), t, 255, font=f)
    x, y = 2 * q, 3 * q; d.polygon([(x + 128, y + 14), (x + 212, y + 118), (x + 156, y + 118), (x + 156, y + 242), (x + 100, y + 242), (x + 100, y + 118), (x + 44, y + 118)], fill=255)
    x += q; d.rectangle([x + 18, y + 18, x + 238, y + 238], outline=255, width=16); d.line([(x + 26, y + 26), (x + 230, y + 230)], fill=255, width=16); d.line([(x + 230, y + 26), (x + 26, y + 230)], fill=255, width=16)
    k = np.asarray(im, np.float32) / 255; bridge = np.ones((N, N), np.float32); yy, xx = np.mgrid[0:N, 0:N]; u, v = xx % q, yy % q; first = (yy // q * 4 + xx // q) < 14; bridge[first & (np.abs(u - q / 2) < 6)] = 0   # stencils need their bridges
    w = noise(N, N, 40, 300, 181) * .35 + noise(N, N, 4, 30, 182) * .40 + noise(N, N, 1.2, 4, 183) * .25; a = k * bridge * (1 - ss(.56, .62, w)) * .94; c = flat(N, N, 'e4dfd2') * (.88 + .2 * noise(N, N, 10, 90, 184))[..., None]
    Image.fromarray((np.clip(np.concatenate([c, a[..., None]], -1), 0, 1) * 255 + .5).astype(np.uint8)).save(os.path.join(OUT, '..', 'models', 'stencil_c.png'), optimize=True)

ALL = {'wax': wax, 'quay': quay, 'stencil': stencil, 'paint': paint, 'wear': wear, 'stucco': stucco, 'siding': siding, 'trim': trim, 'shingle': shingle, 'tile': tile, 'palm': palm, 'ramp': ramp, 'curb_red': lambda: curb('curb_red', '9d3a31', 1), 'curb_yellow': lambda: curb('curb_yellow', 'd2a02c', 2), 'steel': steel, 'pipe': pipe, 'glass': glass, 'tower': tower, 'window': window}
if __name__ == '__main__':
    for k in sys.argv[1:] or ALL: ALL[k](); print(k)
