"""Fetches the photo-based surfaces (Poly Haven, CC0) into assets/textures as ph_<name>_{c,n,o}.jpg
and prints their real size, which texgen.cpp needs. usage: fetch_surfaces.py [name=resolution ...]"""
import io, json, os, sys, urllib.request
from concurrent.futures import ThreadPoolExecutor
from PIL import Image
SET = {'clean_asphalt': 1024, 'concrete_pavement': 1024, 'concrete_floor_worn_001': 1024, 'concrete_wall_007': 1024, 'concrete_pavement_02': 1024, 'red_brick_03': 1024,
       'leafy_grass': 1024, 'rock_face_03': 1024, 'corrugated_iron_02': 512, 'wood_planks_grey': 1024, 'square_pavers': 1024, 'bark_brown_02': 512, 'rough_wood': 512, 'sand_02': 1024}
TURN = {'rough_wood'}      # grain should run along u, so these are turned by a quarter
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'assets', 'textures')
def get(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'asset-fetch/1.0'}), timeout=60).read()
def one(a):
    n, px = a; f = json.loads(get(f'https://api.polyhaven.com/files/{n}')); info = json.loads(get(f'https://api.polyhaven.com/info/{n}')); r = '1k' if px <= 1024 else '2k'
    for key, suf in (('Diffuse', 'c'), ('nor_gl', 'n'), ('arm', 'o')):
        im = Image.open(io.BytesIO(get(f[key][r]['jpg']['url']))).convert('RGB').resize((px, px), Image.LANCZOS)
        if n in TURN:
            im = im.transpose(Image.ROTATE_90)
            if suf == 'n': x, y, z = im.split(); im = Image.merge('RGB', (y.point(lambda v: 255 - v), x, z))
        im.save(os.path.join(OUT, f'ph_{n}_{suf}.jpg'), quality=88, optimize=True)
        if suf == 'c': import statistics; t = im.resize((1, 1), Image.BOX).getpixel((0, 0))
    return n, info.get('dimensions'), t, ','.join(info.get('authors', {}))
if __name__ == '__main__':
    want = dict((a.split('=')[0], int(a.split('=')[1])) for a in sys.argv[1:]) or SET
    with ThreadPoolExecutor(6) as ex:
        for r in ex.map(one, want.items()): print(*r)
