"""Street furniture from Poly Haven (CC0): fetched, thinned out, repacked. usage: props.py <workdir> [name ...]
Writes out/prop_<name>[_k].npz and the matching textures; prints sizes in metres (forward, up, right)."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rider_build import *
import json, urllib.request, bpy
# name: (triangles, picture size)
SET = {'fire_hydrant': (1500, 512), 'metal_trash_can': (1200, 512), 'street_lamp_01': (1500, 512), 'street_lamp_02': (1500, 512), 'utility_box_01': (700, 512), 'utility_box_02': (800, 512), 'concrete_road_barrier': (700, 1024), 'concrete_road_barrier_02': (700, 1024),
       'barrel_03': (500, 512), 'trashbag': (500, 512), 'cardboard_box_01': (500, 512), 'old_tyre': (500, 256), 'exterior_aircon_unit': (1100, 512), 'security_light': (400, 256), 'outdoor_table_chair_set_01': (2000, 1024),
       'covered_car': (1800, 1024), 'water_manhole_cover': (300, 512), 'shrub_02': (2600, 1024), 'shrub_03': (2600, 1024), 'shrub_04': (2600, 1024), 'wooden_crate_02': (300, 512), 'modular_fire_escape': (2600, 1024), 'propane_tank': (500, 256)}
SKIP = ('_aged', '_rust', 'shrub_02_b', 'shrub_02_c')   # variants that lie next to the wanted one
SHORT = {'concrete_road_barrier_02': 'barrier_plain', 'concrete_road_barrier': 'barrier_striped', 'exterior_aircon_unit': 'aircon', 'outdoor_table_chair_set_01': 'cafe_set'}   # part names hold 24 characters
def get(url): return urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'asset-fetch/1.0'}), timeout=90).read()

def fetch(n, wd):
    d = f'{wd}/ph/{n}'; g = f'{d}/{n}.gltf'
    if not os.path.exists(g):
        f = json.loads(get(f'https://api.polyhaven.com/files/{n}'))['gltf']['1k']['gltf']; os.makedirs(d + '/textures', exist_ok=True)
        for rel, v in f['include'].items():
            p = os.path.normpath(os.path.join(d, rel)); assert p.startswith(d); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(get(v['url']))
        open(g, 'wb').write(get(f['url']))
    return g

def picture(mat, sock):
    b = next((x for x in mat.node_tree.nodes if x.type == 'BSDF_PRINCIPLED'), None); s = b.inputs.get(sock) if b else None
    seen = [s] if s else []
    while seen:
        q = seen.pop(0)
        for l in q.links:
            if l.from_node.type == 'TEX_IMAGE' and l.from_node.image: return l.from_node.image
            seen += list(l.from_node.inputs)
    return None

def one(n, wd, out):
    tr, px = SET[n]; reset(); bpy.ops.import_scene.gltf(filepath=fetch(n, wd)); obs = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    for o in [o for o in obs if any(w in o.name for w in SKIP)]: obs.remove(o); bpy.data.objects.remove(o)
    # some sets hold several variants side by side: keep what is asked for by index, default all
    for o in obs: mw = o.matrix_world.copy(); o.parent = None; o.matrix_world = mw
    bpy.context.view_layer.update()
    for o in obs:
        if o.data.users > 1: o.data = o.data.copy()
        apply_xform(o); o.modifiers.clear(); 
        while len(o.data.uv_layers) > 1: o.data.uv_layers.remove(o.data.uv_layers[-1])
        o.data.uv_layers[0].name = 'UVMap'
    names = [(o.name, [round(v, 2) for v in o.dimensions], [round(v, 2) for v in o.location]) for o in obs]
    if len(obs) > 1: print('   pieces', [(a, b) for a, b, _ in names][:14])
    o = join(obs, n); n0 = tris(o); mats = [s.material for s in o.material_slots]; W = {}
    for k, m in enumerate(mats):
        x = copy(o, f'm{k}'); mi = np.empty(len(x.data.polygons), np.int32); x.data.polygons.foreach_get('material_index', mi); bm = bmesh.new(); bm.from_mesh(x.data); bm.faces.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index != k], context='FACES'); bm.to_mesh(x.data); bm.free(); t = tris(x)
        if t: W[k] = (x, t)
        else: bpy.data.objects.remove(x)
    lo = np.min([coords(x.data).min(0) for x, _ in W.values()], 0); hi = np.max([coords(x.data).max(0) for x, _ in W.values()], 0); c = np.array(((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2])); res = []
    for i, (k, (x, t)) in enumerate(W.items()):
        set_coords(x.data, coords(x.data) - c + np.array((0, 0, H))); want = max(60, int(tr * t / sum(q for _, q in W.values()))); leaf = 'shrub' in n
        if leaf and t > want:   # leaves: keep every n-th card and make it bigger instead of melting them together
            bm = bmesh.new(); bm.from_mesh(x.data); bm.verts.ensure_lookup_table(); seen = set(); isl = []
            for v in bm.verts:
                if v in seen: continue
                st, comp = [v], []; seen.add(v)
                while st:
                    a = st.pop(); comp.append(a)
                    for e in a.link_edges:
                        b = e.other_vert(a)
                        if b not in seen: seen.add(b); st.append(b)
                isl.append(comp)
            step = t / want; kill = []; f = min(2.2, step ** .5); random_ = np.random.default_rng(3); keep = set(random_.permutation(len(isl))[:max(1, int(len(isl) / step))].tolist())
            for j, comp in enumerate(isl):
                if j not in keep: kill += comp; continue
                m_ = sum((v.co for v in comp), Vector()) / len(comp)
                for v in comp: v.co = m_ + (v.co - m_) * f
            bmesh.ops.delete(bm, geom=kill, context='VERTS'); bm.to_mesh(x.data); bm.free()
        else: decimate(x, want)
        triangulate(x); smooth(x); x.data.set_sharp_from_angle(angle=math.radians(50)); nm = 'prop_' + SHORT.get(n, n) + (f'_{i}' if len(W) > 1 else ''); export(x, rigid(x, 'pelvis'), f'{out}/{nm}.npz'); m = mats[k]; from PIL import Image as I_
        for sock, suf, q in (('Base Color', 'c', 86), ('Normal', 'n', 88), ('Roughness', 'o', 84)):
            im = picture(m, sock)
            if im is None: print('   no', sock, m.name); continue
            p = bpy.path.abspath(im.filepath_raw or im.filepath); a = I_.open(p) if os.path.exists(p) else None
            if a is None: print('   unreadable', p); continue
            al = picture(m, 'Alpha') if suf == 'c' else None
            if al is not None and leaf:
                ap = bpy.path.abspath(al.filepath_raw); A = I_.open(ap); A = A.getchannel('A') if A.mode == 'RGBA' else A.convert('L'); a = a.convert('RGB').resize((px, px), I_.LANCZOS); a.putalpha(A.resize((px, px), I_.LANCZOS)); a.save(f'{out}/{nm}_c.png')
            else: a.convert('RGB').resize((px, px), I_.LANCZOS).save(f'{out}/{nm}_{suf}.jpg', quality=q)
        res.append(nm)
    d = hi - lo; print(n, 'tris', n0, '| size fwd/up/right', round(float(d[1]), 2), round(float(d[2]), 2), round(float(d[0]), 2), '|', ' '.join(res))

if __name__ == '__main__':
    wd = sys.argv[1]; out = wd + '/out'; bpy.ops.preferences.addon_enable(module='io_scene_gltf2')
    for n in sys.argv[2:] or SET:
        try: one(n, wd, out)
        except Exception as e: print(n, 'FAILED', type(e).__name__, str(e)[:200])
