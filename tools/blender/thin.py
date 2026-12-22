"""Far versions of furniture: every part above 600 triangles gets a copy with about a seventh of them.
usage: thin.py <workdir>   out/own_bench.npz -> out/own_bench~.npz ..."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rider_build import *
import glob, bpy
def main(out):
    for f in sorted(glob.glob(out + '/own_*.npz') + glob.glob(out + '/prop_*.npz')):
        if '~' in f: continue
        d = np.load(f)
        if len(d['idx']) < 600: continue
        reset(); q = d['pos']; co = np.stack([-q[:, 2], -q[:, 0], q[:, 1] + H], 1); _, first, inv = np.unique(np.round(co * 5000).astype(int), axis=0, return_index=True, return_inverse=True); inv = inv.ravel(); T = inv[d['idx'].reshape(-1, 3)]; ok = (T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2]); T = T[ok]; src = d['idx'].reshape(-1, 3)[ok]
        me = bpy.data.meshes.new('p'); me.from_pydata(co[first].tolist(), [], T.tolist()); me.update(); uv = me.uv_layers.new(name='UVMap'); lv = np.empty(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', lv)
        if len(me.polygons) == len(T): uv.data.foreach_set('uv', d['uv'][src.ravel()].astype(np.float32).ravel())
        else: print('skipped', os.path.basename(f)); continue
        o = bpy.data.objects.new('p', me); bpy.context.scene.collection.objects.link(o); decimate(o, max(70, len(T) // 7)); triangulate(o); smooth(o); o.data.set_sharp_from_angle(angle=math.radians(55)); export(o, rigid(o, 'pelvis'), f[:-4] + '~.npz')
main(sys.argv[1] + '/out')
