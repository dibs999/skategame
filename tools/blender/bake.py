"""Texture baking and painting helpers. Maps are numpy arrays (rows bottom-up like Blender images)."""
import bpy, numpy as np, math
from kit import *

def unwrap(o, angle=60, margin=.004):
    activate(o); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(angle), island_margin=margin, area_weight=.3, correct_aspect=True, scale_to_bounds=False)
    bpy.ops.object.mode_set(mode='OBJECT')

def tri_data(o):
    me = o.data; me.calc_loop_triangles(); n = len(me.loop_triangles)
    vi = np.empty(n * 3, np.int32); me.loop_triangles.foreach_get('vertices', vi); li = np.empty(n * 3, np.int32); me.loop_triangles.foreach_get('loops', li)
    co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3)
    uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers.active.data.foreach_get('uv', uv); uv = uv.reshape(-1, 2)
    nr = np.empty(len(me.loops) * 3, np.float32); me.corner_normals.foreach_get('vector', nr); nr = nr.reshape(-1, 3)
    return vi.reshape(-1, 3), li.reshape(-1, 3), co, uv, nr

def raster(o, size, extra=None):
    """Position, normal (and extra per-vertex data) for every texel."""
    vi, li, co, uv, nr = tri_data(o); P = np.zeros((size, size, 3), np.float32); N = np.zeros((size, size, 3), np.float32); M = np.zeros((size, size), bool)
    E = np.zeros((size, size, extra.shape[1]), np.float32) if extra is not None else None
    for t in range(len(vi)):
        a, b, c = uv[li[t]] * size - .5; x0, y0 = np.floor(np.minimum(np.minimum(a, b), c) - 1).astype(int); x1, y1 = np.ceil(np.maximum(np.maximum(a, b), c) + 1).astype(int)
        x0, y0 = max(x0, 0), max(y0, 0); x1, y1 = min(x1, size - 1), min(y1, size - 1)
        if x1 < x0 or y1 < y0: continue
        X, Y = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1)); D = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        if abs(D) < 1e-9: continue
        l1 = ((X - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (Y - a[1])) / D; l2 = ((b[0] - a[0]) * (Y - a[1]) - (X - a[0]) * (b[1] - a[1])) / D; l0 = 1 - l1 - l2
        e = -.02 - .6 / max(1.0, math.sqrt(abs(D))); m = (l0 >= e) & (l1 >= e) & (l2 >= e)
        if not m.any(): continue
        ys, xs = Y[m], X[m]; L = np.stack([l0[m], l1[m], l2[m]], 1)
        inside = (L >= -1e-4).all(1); keep = inside | ~M[ys, xs]; ys, xs, L = ys[keep], xs[keep], L[keep]
        P[ys, xs] = L @ co[vi[t]]; N[ys, xs] = L @ nr[li[t]]; M[ys, xs] = True
        if E is not None: E[ys, xs] = L @ extra[vi[t]]
    N /= np.maximum(np.linalg.norm(N, axis=2, keepdims=True), 1e-6)
    return P, N, M, E

def dilate(img, mask, n=12):
    """Bleed colours over the island borders so mips stay clean."""
    img = img.copy(); m = mask.copy(); ch = img.ndim == 3
    for _ in range(n):
        acc = np.zeros_like(img); cnt = np.zeros(m.shape, np.float32)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (-1, -1), (1, -1), (-1, 1)):
            r = np.roll(img, (dy, dx), (0, 1)); k = np.roll(m, (dy, dx), (0, 1)); acc += r * (k[..., None] if ch else k); cnt += k
        new = ~m & (cnt > 0); img[new] = acc[new] / (cnt[new][:, None] if ch else cnt[new]); m |= new
    return img

MISS = None
def bake(kind, low, high, size, extrude=.012, samples=32, hide=(), reach=.25):
    """kind: NORMAL | AO | POINTY ; high may be None (bake from itself)"""
    sc = bpy.context.scene; sc.render.engine = 'CYCLES'; sc.cycles.device = 'CPU'; sc.cycles.samples = 1 if kind == 'NORMAL' else samples; sc.cycles.use_denoising = False
    img = bpy.data.images.new('b_' + kind, size, size, alpha=False, float_buffer=True); img.colorspace_settings.name = 'Non-Color'
    mt = material('bake_' + low.name); nt = mt.node_tree; node = nt.nodes.get('target') or nt.nodes.new('ShaderNodeTexImage'); node.name = 'target'; node.image = img; nt.nodes.active = node; set_material(low, mt)
    vis = {o: o.hide_render for o in bpy.data.objects}
    for o in bpy.data.objects: o.hide_render = o.name in hide
    low.hide_render = False; typ = kind
    if kind == 'POINTY':
        typ = 'EMIT'; hm = material('pointy'); t = hm.node_tree; t.nodes.clear(); g = t.nodes.new('ShaderNodeNewGeometry'); e = t.nodes.new('ShaderNodeEmission'); out = t.nodes.new('ShaderNodeOutputMaterial'); t.links.new(g.outputs['Pointiness'], e.inputs[0]); t.links.new(e.outputs[0], out.inputs[0])
        old = [s.material for s in high.material_slots]; set_material(high, hm)
    activate(low)
    if high is not None: high.hide_render = False; high.select_set(True); bpy.context.view_layer.objects.active = low
    if kind == 'AO':
        w = sc.world or bpy.data.worlds.new('w'); sc.world = w; w.light_settings.distance = reach
    bpy.ops.object.bake(type=typ, use_selected_to_active=high is not None, cage_extrusion=extrude, max_ray_distance=extrude * 2.5, margin=0, normal_space='TANGENT', use_clear=True)
    a = np.array(img.pixels[:], np.float32).reshape(size, size, 4)[..., :3]; bpy.data.images.remove(img)
    global MISS     # texels whose ray hit nothing: neutral instead of black
    if kind == 'NORMAL': MISS = a.sum(2) < .02; a[MISS] = (.5, .5, 1)
    elif MISS is not None and MISS.shape == a.shape[:2]: a[MISS] = .9 if kind == 'AO' else .5
    for o, h in vis.items(): o.hide_render = h
    return a

def height_to_normal(nrm, h, texel):
    """Adds relief h (metres) to a tangent normal map (0..1). texel: metres per texel, map or scalar"""
    gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / (2 * texel); gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) / (2 * texel)
    n = nrm * 2 - 1; n[..., 0] -= np.clip(gx, -1.5, 1.5); n[..., 1] -= np.clip(gy, -1.5, 1.5); n /= np.linalg.norm(n, axis=2, keepdims=True)
    return n * .5 + .5

def texel_size(P, M, most=.02):
    dx = np.linalg.norm(np.roll(P, -1, 1) - P, axis=2); ok = M & np.roll(M, -1, 1) & (dx < most); return float(np.median(dx[ok]))

# ---- noise on positions ----
def _h(x, y, z, s): 
    n = (x * 374761393 + y * 668265263 + z * 2147483647 + s * 1274126177) & 0xffffffff; n = ((n ^ (n >> 13)) * 1274126177) & 0xffffffff; return ((n ^ (n >> 16)) & 0xffffff) / 16777215.0
def vnoise(P, f, seed=0):
    q = P * f; i = np.floor(q).astype(np.int64); w = q - i; w = w * w * (3 - 2 * w); r = 0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                k = np.abs(1 - dx - w[..., 0]) * np.abs(1 - dy - w[..., 1]) * np.abs(1 - dz - w[..., 2]); r = r + k * _h(i[..., 0] + dx, i[..., 1] + dy, i[..., 2] + dz, seed)
    return r.astype(np.float32)
def fbm(P, f, o=4, seed=0):
    s, a, t = 0, .5, 0
    for k in range(o): s = s + a * vnoise(P, f, seed + k * 17); t += a; a *= .5; f *= 2.03
    return s / t
def ss(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def mix(a, b, t): return a + (np.asarray(b) - a) * (t[..., None] if np.ndim(t) == 2 else t)

def save(path, img, q=91, gray=False):
    from PIL import Image
    a = (np.clip(img, 0, 1) * 255 + .5).astype(np.uint8)[::-1]; Image.fromarray(a if not gray else a, 'L' if gray else 'RGB').save(path, quality=q, subsampling=0)
