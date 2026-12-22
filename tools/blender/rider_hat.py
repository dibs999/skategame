"""Step 4: cap, beanie and the short hair under them, fitted to the head."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
import bmesh, numpy as np, rig
from rider_body import coords, set_coords, weights_array
from rider_cloth import ss, cut, shell
from rider_shoes import tube, spline
H = rig.PELVIS_H; HD = np.array(rig.GAME['head'][0])      # head joint

def skull(body, off, voxel=.005, smooth=14):
    o = shell(body, lambda co, W: (co[:, 2] > H + .655) & (np.abs(co[:, 0]) < .083), lambda co: np.full(len(co), off), voxel, smooth); return o

def solid(o, t):
    m = o.modifiers.new('s', 'SOLIDIFY'); m.thickness = t; m.offset = 1; apply_mods(o)

def cap(body):
    o = skull(body, .0065); co = coords(o.data) - HD; y = -co[:, 1]
    co[:, 2] += .010 * ss(.02, .10, y) * ss(.085, .13, co[:, 2]) + .006 * ss(.10, .15, co[:, 2])          # structured front, some air on top
    set_coords(o.data, co + HD)
    cut(o, [(tuple(HD + np.array((0, 0, .060))), Vector((0, -.24, -1)).normalized(), lambda c: True)]); solid(o, .0022); o.name = 'cap_crown'
    co = coords(o.data); low = co[co[:, 2] < co[:, 2].min() + .030]
    # Visor: springs from the front edge, bent down at the sides
    fy = co[:, 1].min(); V, F = [], []; NU, NV = 33, 12
    for lay in (0, 1):
        for j in range(NV):
            v = j / (NV - 1)
            for i in range(NU):
                u = -1 + 2 * i / (NU - 1); a = u * 1.16; cx, cy = .0800 * math.sin(a), -.1060 * math.cos(a)
                L = .072 * (1 - .10 * u * u) * (1 - abs(u) ** 5 * .75); dx, dy = math.sin(a) * .30, -1.0
                x = cx + dx * L * v; yy = HD[1] + .000 + cy + dy * L * v + .004
                dd = L * v; z = HD[2] + .0685 - .24 * (cy + .004) - .17 * dd - 58 * x * x * dd + lay * .0030 * (1 - .4 * v ** 6)
                V.append((x, yy, z))
    for lay in (0, 1):
        for j in range(NV - 1):
            for i in range(NU - 1):
                q = [lay * NU * NV + j * NU + i, lay * NU * NV + j * NU + i + 1, lay * NU * NV + (j + 1) * NU + i + 1, lay * NU * NV + (j + 1) * NU + i]; F.append(q if lay else q[::-1])
    n = NU * NV
    rim = [(NV - 1) * NU + i for i in range(NU)]
    for a, b in zip(rim[:-1], rim[1:]): F.append((a, b, b + n, a + n))
    for s in (0, NU - 1):
        for j in range(NV - 1): a, b = j * NU + s, (j + 1) * NU + s; F.append((a, b, b + n, a + n))
    me = bpy.data.meshes.new('v'); me.from_pydata(V, [], F); me.update(); v = bpy.data.objects.new('cap_visor', me); bpy.context.scene.collection.objects.link(v)
    bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free()
    m = v.modifiers.new('s', 'SUBSURF'); m.levels = 1; apply_mods(v)
    top = co[np.argmax(co[:, 2])]; bpy.ops.mesh.primitive_uv_sphere_add(segments=16, ring_count=8, radius=.0068, location=tuple(top)); b = bpy.context.object; b.scale = (1, 1, .55); bpy.context.view_layer.update(); apply_xform(b); b.name = 'cap_button'
    for x in (o, v, b):
        for p in x.data.polygons: p.use_smooth = True
    return [o, v, b]

def beanie(body):
    o = skull(body, .0075, smooth=18); co = coords(o.data) - HD; t = ss(.10, .17, co[:, 2])
    co[:, 2] += .034 * t; co[:, 1] += .022 * t * t; co[:, :2] *= (1 + .05 * bump(co[:, 2], .115, .03))[:, None]
    # Soft folds of the slack knit
    a = np.arctan2(co[:, 0], -co[:, 1]); co[:, 2] += .0035 * np.sin(a * 3 + 1.1) * ss(.12, .17, co[:, 2]); co[:, :2] *= (1 + .012 * np.sin(co[:, 2] * 210 + 1.3 * np.sin(a * 2)) * ss(.115, .14, co[:, 2]) * ss(.185, .165, co[:, 2]))[:, None]
    set_coords(o.data, co + HD)
    cut(o, [(tuple(HD + np.array((0, 0, .052))), Vector((0, -.22, -1)).normalized(), lambda c: True)]); solid(o, .0030); o.name = 'beanie'
    # Turned-up cuff
    low = coords(o.data); nrm = np.array(Vector((0, -.22, -1)).normalized()); d = -((low - (HD + np.array((0, 0, .052)))) @ nrm)   # height above the edge
    c = np.array((0, HD[1] - .002)); q = low[:, :2] - c; ang = np.arctan2(q[:, 0], -q[:, 1]); rad = np.hypot(q[:, 0], q[:, 1])
    N = 72; V, F = [], []; prof = [(-.0010, .0005), (.0034, -.0025), (.0060, .0015), (.0064, .0120), (.0062, .0300), (.0052, .0400), (.0028, .0435), (-.0015, .0425)]
    for off, h in prof:
        for i in range(N):
            a = 2 * math.pi * i / N; dx, dy = math.sin(a), -math.cos(a); near = np.abs((ang - a + math.pi) % (2 * math.pi) - math.pi) < .10
            w = near & (np.abs(d - np.clip(h, .004, 1)) < .006); r = rad[w].max() if w.any() else .085
            yy = c[1] + dy * (r + off); V.append((dx * (r + off), yy, HD[2] + .052 - .22 * (yy - HD[1]) + h))
    V = np.array(V).reshape(len(prof), N, 3)
    for _ in range(3): V = (np.roll(V, 1, 1) + 2 * V + np.roll(V, -1, 1)) / 4
    V = V.reshape(-1, 3)
    for l in range(len(prof) - 1):
        for i in range(N): F.append((l * N + i, l * N + (i + 1) % N, (l + 1) * N + (i + 1) % N, (l + 1) * N + i))
    me = bpy.data.meshes.new('c'); me.from_pydata(V.tolist(), [], F); me.update(); k = bpy.data.objects.new('beanie_cuff', me); bpy.context.scene.collection.objects.link(k)
    bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free()
    m = k.modifiers.new('s', 'SUBSURF'); m.levels = 1; apply_mods(k)
    for x in (o, k):
        for p in x.data.polygons: p.use_smooth = True
    return [o, k]

def bump(x, c, w): return np.exp(-((x - c) / w) ** 2)

if __name__ == '__main__':
    src, dst = sys.argv[-2:]; bpy.ops.wm.open_mainfile(filepath=src); b = bpy.data.objects['body']
    parts = cap(b) + beanie(b)
    for x in list(bpy.data.objects):
        if x not in parts and x.name not in ('body', 'eye_l', 'eye_r'): bpy.data.objects.remove(x)
    for p in parts: print(p.name, len(p.data.vertices), [round(v, 3) for v in p.dimensions])
    bpy.ops.wm.save_as_mainfile(filepath=dst)
