"""Definitive Edition: relief for roads, paths and marks on the ground, made from their (enlarged) pictures.

python roads.py PICTURES OUT [name...] [-preview]
PICTURES: folder with <name>.dds as in Textures.pack. OUT gets <name>_nrm.dds (RGB normal, green up; A gloss), read by the game beside the picture.
The colours stay as they are: only what is painted as grooves, joints, ruts and cracks gets a shape, white lines stay flat."""
import os, sys, zlib, numpy as np
from PIL import Image
sys.path.insert(0, os.environ.get('ZH_MODEL', 'F:/ZH-LAN-Build/model'))
from nrm import save

# units: width of the picture in the world (across the road) | grain: roughness of the surface | crack: depth of thin dark lines | rut: depth of broad dark tracks | joint: depth of the gaps between stones
ASPHALT = dict(grain=0.05, crack=0.55, rut=0.05, joint=0.0, gloss=0.16)
DIRT = dict(grain=0.07, crack=0.15, rut=0.30, joint=0.30, gloss=0.05)
GRAVEL = dict(grain=0.06, crack=0.15, rut=0.25, joint=0.60, gloss=0.08)
STONES = dict(grain=0.04, crack=0.55, rut=0.10, joint=0.70, gloss=0.14)
TRACK = dict(grain=0.05, crack=0.40, rut=0.35, joint=0.55, gloss=0.12)
FLAT = dict(grain=0.03, crack=0.40, rut=0.0, joint=0.0, gloss=0.14)


def kind(n):
    if 'cobb' in n: return STONES
    if 'sidewalk' in n: return STONES
    if 'traintrack' in n: return TRACK
    if 'gravel' in n: return GRAVEL
    if 'dirt' in n or 'sand' in n or 'grass' in n: return DIRT
    if 'lane' in n or 'wide' in n or 'heli' in n: return ASPHALT
    return FLAT


def blur(x, s):
    """soft, without a border"""
    h, w = x.shape; fy = np.fft.fftfreq(h)[:, None]; fx = np.fft.rfftfreq(w)[None]
    return np.fft.irfft2(np.fft.rfft2(x) * np.exp(-2 * (np.pi * s) ** 2 * (fx ** 2 + fy ** 2)), s=x.shape).astype(np.float32)


def make(path, name):
    im = Image.open(path).convert('RGBA'); a = np.asarray(im).astype(np.float32) / 255; h, w = a.shape[:2]
    r = kind(name); u = h / 156.0  # points for one unit: a road of 39 units has a quarter of the picture
    alpha = a[..., 3]; full = max(alpha.max(), 0.05); alpha = np.clip(alpha / full, 0, 1)
    m = blur(alpha, 2.5 * u) + 0.02; Y = a[..., :3] @ np.float32([0.3, 0.59, 0.11]); fill = blur(Y * alpha, 2.5 * u) / m; Y = Y * alpha + fill * (1 - alpha)  # the colour where nothing can be seen does not count
    thin = blur(Y, 0.07 * u); mid = blur(Y, 0.35 * u); broad = blur(Y, 1.6 * u); wide = blur(Y, 7 * u); dev = max(float((thin - wide).std()), 0.02)
    crack = -np.clip((mid - thin) / dev - 0.9, 0, 2.2)          # darker than everything around
    joint = np.tanh((thin - broad) / dev * 0.7)                  # stones and clods: bright = high
    if r in (ASPHALT, FLAT): joint *= 0
    rut = np.clip((broad - wide) / dev, -1.6, 0.8)
    white = np.clip((Y - wide) / dev - 2.0, 0, 1) if r in (ASPHALT, FLAT) else 0 * Y
    rnd = np.random.default_rng(zlib.crc32(name.encode())); g = rnd.standard_normal((h, w)).astype(np.float32); g = blur(g, 0.075 * u) - blur(g, 0.22 * u); g /= max(float(g.std()), 1e-6)
    height = r['crack'] * crack * 0.16 + r['joint'] * joint * 0.20 + r['rut'] * rut * 0.9 + r['grain'] * g * 0.22 * (1 - 0.6 * white)   # units
    height *= np.clip(blur(alpha, 0.3 * u) * 1.6 - 0.4, 0, 1)
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5 * u; dy = (np.roll(height, 1, 0) - np.roll(height, -1, 0)) * 0.5 * u  # up is positive
    k = np.sqrt(dx * dx + dy * dy); lim = np.tanh(k / 0.8) * 0.8 / np.maximum(k, 1e-6); dx *= lim; dy *= lim
    n = np.stack([-dx, -dy, np.ones_like(dx)], -1); n /= np.linalg.norm(n, axis=-1, keepdims=True)
    gloss = np.clip(r['gloss'] * (1 + 0.8 * white) * (1 + 0.5 * np.clip(crack, -1, 0)), 0, 1)
    return a, n * 0.5 + 0.5, gloss, k


if __name__ == '__main__':
    src, out = sys.argv[1:3]; only = [x for x in sys.argv[3:] if x[0] != '-']; look = '-preview' in sys.argv; os.makedirs(out, exist_ok=True); rows = []
    for f in sorted(os.listdir(src)):
        n = f[:-4]
        if not f.endswith('.dds') or n.endswith('_nrm') or (only and n not in only): continue
        a, nrm, gloss, k = make(f'{src}/{f}', n); print(n, a.shape[:2], 'slope %.3f' % k.mean(), flush=True)
        if look:
            v = nrm * 2 - 1; sun = np.float32([0.75, 0.30, 0.55]); sun /= np.linalg.norm(sun); s = np.clip(v @ sun, 0, 1) / sun[2] * 0.6 + 0.4; o = a[..., :3] * a[..., 3:] / max(a[..., 3].max(), .05) + 0.35 * (1 - a[..., 3:] / max(a[..., 3].max(), .05))
            both = np.concatenate([o, np.clip(o * s[..., None], 0, 1), nrm], 1); c = min(256, a.shape[0] // 2); near = np.concatenate([x[c // 2:c // 2 + c, c // 2:c // 2 + c] for x in (o, np.clip(o * s[..., None], 0, 1))], 1)
            rows.append(np.concatenate([np.asarray(Image.fromarray((x * 255).astype('uint8')).resize((q, 256), Image.LANCZOS)) for x, q in ((both, 768), (near, 512))], 1))
        else: save(nrm, gloss, f'{out}/{n}_nrm.dds')
    if look: Image.fromarray(np.concatenate(rows)).save(out + '/roads.jpg', quality=92)
