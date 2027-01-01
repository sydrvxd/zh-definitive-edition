"""Emblem of the game: emblem.png and Product.ico. icon_scene.py builds and renders it in Blender.
python make_icon.py [sheet.png]    The variable BLENDER names blender.exe when it is not found by itself. Needs Pillow."""
import glob, os, shutil, subprocess, sys, tempfile
from PIL import Image, ImageFilter
HERE = os.path.dirname(os.path.abspath(__file__)); ICO = os.path.join(HERE, '..', '..', 'Game', 'Code', 'Main', 'Product.ico')
# 64 pixels and less: fewer, larger and brighter parts and a thin dark edge, so that the emblem stays clear on light ground too
SIZES = {256: 'full', 128: 'full', 96: 'full', 64: 'small', 48: 'small', 40: 'small', 32: 'small', 24: 'small', 20: 'small', 16: 'small'}

def blender():
    found = [os.environ.get('BLENDER'), shutil.which('blender'), *(p for d in 'CDEFK' for p in sorted(glob.glob(d + ':/Program Files/Blender Foundation/*/blender.exe'), reverse=True))]
    return next((p for p in found if p and os.path.exists(p)), None) or sys.exit('Blender not found, set BLENDER')
def render(kind, size, folder):
    out = os.path.join(folder, kind + '.png')
    subprocess.run([blender(), '-b', '--python-exit-code', '1', '-P', os.path.join(HERE, 'icon_scene.py'), '--', out, str(size), kind, '256'], check=True, stdout=subprocess.DEVNULL)
    with Image.open(out) as p: return p.convert('RGBA')
def scaled(p, s, edge):
    q = p.convert('RGBa').resize((s, s), Image.LANCZOS).convert('RGBA')  # premultiplied for clean edges
    if edge:
        a = p.getchannel('A').filter(ImageFilter.GaussianBlur(p.width / s * .55)).point(lambda v: min(255, int(v * 2.4))).resize((s, s), Image.LANCZOS)
        b = Image.new('RGBA', (s, s), (8, 13, 26, 0)); b.putalpha(a); q = Image.alpha_composite(b, q)
    if s == 256: return q
    c = q.convert('RGB').filter(ImageFilter.UnsharpMask(.6, 45, 0)); c.putalpha(q.getchannel('A')); return c

with tempfile.TemporaryDirectory() as t: pics = {k: render(k, s, t) for k, s in (('full', 1024), ('small', 768))}
pics['full'].save(os.path.join(HERE, 'emblem.png'), optimize=True)
icons = [scaled(pics[k], s, k == 'small') for s, k in SIZES.items()]
icons[0].save(ICO, sizes=[(s, s) for s in SIZES], append_images=icons[1:], bitmap_format='png')
if len(sys.argv) > 1:
    sheet = Image.new('RGB', (900, 560), (25, 25, 25)); sheet.paste((243, 243, 243), (0, 280, 900, 560))
    for y in (12, 292):
        x = 10
        for q in icons: sheet.paste(q, (x, y + 256 - q.height), q); x += q.width + 12
    sheet.save(sys.argv[1])
