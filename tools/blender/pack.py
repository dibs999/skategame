"""Step 6: collects finished parts into assets/models (one .kmd per model, textures next to it).
usage: pack.py <outdir with npz/jpg> <model name> <part,part,...> [texture=size ...]"""
import sys, os, struct, numpy as np
from PIL import Image

def write(path, parts):
    with open(path, 'wb') as f:
        f.write(b'KMD1' + struct.pack('<I', len(parts)))
        for name, d in parts:
            n = len(d['pos']); ix = d['idx'].ravel(); f.write(name.encode()[:23].ljust(24, b'\0') + struct.pack('<II', n, len(ix)))
            v = np.zeros(n, dtype=[('p', '<f4', 3), ('n', '<i2', 4), ('t', '<i2', 4), ('uv', '<f4', 2), ('b', 'u1', 4), ('w', 'u1', 4)])
            q = lambda a: np.clip(np.round(a * 32767), -32767, 32767).astype(np.int16)
            v['p'] = d['pos']; v['n'][:, :3] = q(d['nrm']); v['n'][:, 3] = d['region'] if 'region' in d else 0; v['t'] = q(d['tan']); v['uv'] = d['uv']
            if 'bone' in d:
                w = np.round(d['weight'] * 255).astype(np.int32); w[:, 0] += 255 - w.sum(1); v['b'] = d['bone']; v['w'] = np.clip(w, 0, 255)
            f.write(v.tobytes()); f.write(ix.astype(np.uint16 if n < 65536 else np.uint32).tobytes())
    print(os.path.basename(path), sum(len(d['pos']) for _, d in parts), 'verts', sum(d['idx'].size for _, d in parts) // 3, 'tris', os.path.getsize(path) // 1024, 'KB')

def texture(src, dst, size, q=88):
    im = Image.open(src)
    if im.size[0] > size: im = im.resize((size, im.size[1] * size // im.size[0]), Image.LANCZOS)
    if src.endswith('.png'): im.save(dst, optimize=True)
    else: im.convert('RGB').save(dst, quality=q, subsampling=0, optimize=True)

if __name__ == '__main__':
    out, model, names = sys.argv[1:4]; dst = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'assets', 'models'); os.makedirs(dst, exist_ok=True)
    write(os.path.join(dst, model + '.kmd'), [(n, np.load(os.path.join(out, n + '.npz'))) for n in names.split(',')])
    for a in sys.argv[4:]:
        n, s = a.split('='); src = [f for f in os.listdir(out) if f.rsplit('.', 1)[0] == n][0]; texture(os.path.join(out, src), os.path.join(dst, src), int(s))
    print('assets/models:', sum(os.path.getsize(os.path.join(dst, f)) for f in os.listdir(dst)) // 1024, 'KB')
