import sys, math, random
sys.path.insert(0, '/home/ubuntu/repos/skategame/assets')
from objwrite import write_obj, add_cyl

objects = {}

def sphere_blob(objects, name, cx, cy, cz, r, jitter, seed, nlat=7, nlon=10, squash=0.78):
    random.seed(seed)
    ov, of = objects.setdefault(name, ([], []))
    jtab = {}
    def jit(i, j):
        key = (i % nlon, j)
        if key not in jtab:
            jtab[key] = 1.0 + random.uniform(-jitter, jitter)
        return jtab[key]
    idx = []
    for j in range(nlat + 1):
        phi = -math.pi / 2 + math.pi * j / nlat
        row = []
        for i in range(nlon + 1):
            ii = i % nlon
            th = 2 * math.pi * i / nlon
            rr = r * jit(ii, j)
            x = cx + rr * math.cos(phi) * math.cos(th)
            y = cy + rr * math.sin(phi) * squash
            z = cz + rr * math.cos(phi) * math.sin(th)
            ov.append((x, y, z))
            row.append(len(ov) - 1)
        idx.append(row)
    for j in range(nlat):
        for i in range(nlon):
            a, b = idx[j][i], idx[j][i + 1]
            c2, d2 = idx[j + 1][i], idx[j + 1][i + 1]
            of.append((a, b, d2, c2))

def tree(x, z, trunkh, canopyy, seed, scale=1.0):
    random.seed(seed)
    leanx, leanz = random.uniform(-0.18, 0.18), random.uniform(-0.18, 0.18)
    # tapered, slightly bent trunk in three segments
    add_cyl(objects, 'bark_trunk', x, 0, z, x + leanx * 0.25, trunkh * 0.38, z + leanz * 0.25,
            0.19 * scale, 9)
    add_cyl(objects, 'bark_trunk', x + leanx * 0.25, trunkh * 0.36, z + leanz * 0.25,
            x + leanx * 0.65, trunkh * 0.72, z + leanz * 0.65, 0.145 * scale, 8)
    tx, tz = x + leanx, z + leanz
    add_cyl(objects, 'bark_trunk', x + leanx * 0.65, trunkh * 0.70, z + leanz * 0.65,
            tx, trunkh, tz, 0.105 * scale, 8)
    # branches reaching into a much fuller canopy cluster
    blobs = []
    nb = 7
    for b in range(nb):
        ang = b / nb * 6.283 + random.uniform(-0.35, 0.35)
        rr = random.uniform(0.45, 1.25) * scale
        bx = x + math.cos(ang) * rr
        bz = z + math.sin(ang) * rr
        by = canopyy + random.uniform(-0.65, 0.75) * scale
        br = random.uniform(0.62, 1.05) * scale
        blobs.append((bx, by, bz, br))
        add_cyl(objects, 'bark_trunk', tx, trunkh - 0.18, tz,
                bx, by - br * 0.28, bz, 0.045 * scale, 6)
    blobs.append((x, canopyy + 0.52 * scale, z, 1.20 * scale))
    blobs.append((x + 0.35 * scale, canopyy + 0.10 * scale, z - 0.25 * scale, 0.9 * scale))
    for i, (bx, by, bz, br) in enumerate(blobs):
        sphere_blob(objects, 'leaf_canopy', bx, by, bz, br, 0.24, seed * 31 + i,
                    nlat=7, nlon=10, squash=random.uniform(0.68, 0.86))

def add_frond(x, y, z, ang, length, droop, seed):
    random.seed(seed)
    ov, of = objects.setdefault('leaf_palm', ([], []))
    rx, rz = math.cos(ang), math.sin(ang)
    px, pz = -rz, rx
    sections = []
    for k in range(4):
        t = k / 3.0
        radial = length * (0.12 + 0.88 * t)
        cy = y - droop * t * t - 0.08 * t
        width = (0.30 * (1.0 - t) + 0.025) * (0.85 + random.uniform(0, 0.25))
        cx = x + rx * radial
        cz = z + rz * radial
        sections.append(((cx + px * width, cy, cz + pz * width),
                         (cx - px * width, cy, cz - pz * width)))
    for k in range(3):
        a, b = sections[k]
        c, d = sections[k + 1]
        of.append((len(ov) + 0, len(ov) + 1, len(ov) + 3, len(ov) + 2))
        ov.extend([a, b, d, c])

def palm(x, z, h, seed):
    random.seed(seed)
    bend_ang = random.uniform(0, 6.283)
    bx, bz = math.cos(bend_ang), math.sin(bend_ang)
    px, pz = x, z
    # segmented gently curved trunk
    for k in range(5):
        t0 = k / 5.0
        t1 = (k + 1) / 5.0
        nx = x + bx * math.sin(t1 * math.pi * 0.55) * 0.55
        nz = z + bz * math.sin(t1 * math.pi * 0.55) * 0.55
        add_cyl(objects, 'bark_palm', px, h * t0, pz, nx, h * t1, nz,
                0.16 * (1.0 - 0.45 * t1), 8)
        px, pz = nx, nz
    topy = h + 0.05
    # crownshaft
    add_cyl(objects, 'bark_palm', px, h - 0.15, pz, px, h + 0.35, pz, 0.13, 8)
    count = 11
    for i in range(count):
        ang = i / count * 6.283 + random.uniform(-0.15, 0.15)
        add_frond(px, topy + random.uniform(-0.05, 0.18), pz, ang,
                  random.uniform(1.65, 2.25), random.uniform(0.55, 0.95), seed * 17 + i)
    # coconut cluster
    for i in range(4):
        a = random.uniform(0, 6.283)
        sphere_blob(objects, 'bark_palm', px + math.cos(a) * 0.15, h + 0.05,
                    pz + math.sin(a) * 0.15, 0.11, 0.08, seed * 41 + i, nlat=4, nlon=6, squash=1.0)

random.seed(7)
# original planter trees
for k, (x, z) in enumerate([(-40, 10), (40, -20), (-8, 36), (-28, -2), (24, 14)]):
    tree(x, z, 2.6, 3.6, 100 + k, 1.0)
# established free-standing plaza trees
for k, (x, z) in enumerate([(-60, 30), (-58, -18), (60, 10), (56, -30), (-30, 50), (20, 48),
                            (38, 34), (52, 44), (70, 22), (80, 8), (64, -12), (44, 40)]):
    tree(x, z, 2.9, 3.9, 200 + k, 1.0)
# denser perimeter planting just outside the playable rail/walls
for k, (x, z) in enumerate([(-64, 67), (-48, 69), (-30, 66), (4, 68), (24, 67), (42, 66),
                            (68, 58), (86, 46), (-66, -38), (-67, 30)]):
    tree(x, z, 3.0, 4.1, 300 + k, 1.08)
# waterfront palms: strong coastal Port Carverton silhouette
for k, (x, z) in enumerate([(-62, 64.8), (-38, 65.2), (-18, 64.7), (8, 65.0), (30, 64.8),
                            (56, 64.5), (74, 64.3), (92, 64.5)]):
    palm(x, z, 4.4 + (k % 3) * 0.45, 500 + k)

# leafy tufts inside the east planters
for k, (x, z) in enumerate([(36, 26), (62, 4), (78, 20)]):
    random.seed(400 + k)
    for b in range(5):
        ang = random.uniform(0, 6.28)
        rr = random.uniform(0.2, 0.7)
        sphere_blob(objects, 'leaf_canopy', x + math.cos(ang) * rr,
                    0.9 + random.uniform(0, 0.5), z + math.sin(ang) * rr,
                    random.uniform(0.42, 0.72), 0.24, 500 + k * 10 + b, nlat=6, nlon=8)

write_obj(objects, '/home/ubuntu/repos/skategame/assets/trees.obj', 1.2)
