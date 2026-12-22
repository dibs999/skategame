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

ALL = {'wax': wax, 'palm': palm, 'ramp': ramp, 'curb_red': lambda: curb('curb_red', '9d3a31', 1), 'curb_yellow': lambda: curb('curb_yellow', 'd2a02c', 2), 'steel': steel, 'pipe': pipe, 'glass': glass, 'tower': tower, 'window': window}
if __name__ == '__main__':
    for k in sys.argv[1:] or ALL: ALL[k](); print(k)
