"""Shapes and lighting for the lettering and the emblem. Everything is drawn here from own coordinates, no picture is used."""
import numpy as np
from PIL import Image, ImageDraw

def distance(inside, reach):
    """Distance of every pixel inside to the nearest one outside, exact up to reach."""
    big = np.float32(reach + 1); g = np.where(inside, big, 0).astype(np.float32)
    for f in (g, g[::-1]):
        for y in range(1, len(f)): np.minimum(f[y], f[y - 1] + 1, out=f[y])
    q = np.pad(g * g, ((0, 0), (reach, reach)), constant_values=big * big); out = q[:, reach:-reach].copy(); w = out.shape[1]
    for k in range(1, reach + 1):
        np.minimum(out, q[:, reach - k:reach - k + w] + k * k, out=out); np.minimum(out, q[:, reach + k:reach + k + w] + k * k, out=out)
    return np.sqrt(out)

def gaussian_filter(a, sigma):
    sy, sx = sigma if isinstance(sigma, tuple) else (sigma, sigma)
    for axis, s in ((0, sy), (1, sx)):
        if s < .2: continue
        r = int(3 * s + 1); k = np.exp(-.5 * (np.arange(-r, r + 1) / s) ** 2); k = (k / k.sum()).astype(np.float32)
        b = np.pad(a, [(r, r) if i == axis else (0, 0) for i in (0, 1)], mode='edge'); n = b.shape[axis]
        f = np.fft.irfft(np.fft.rfft(b, n + 2 * r, axis=axis) * np.fft.rfft(k, n + 2 * r).reshape((-1, 1) if axis == 0 else (1, -1)), n + 2 * r, axis=axis)
        a = np.take(f, range(2 * r, 2 * r + a.shape[axis]), axis=axis).astype(np.float32)
    return a

def shift(a, by, order=0):
    out = np.zeros_like(a); y, x = by; h, w = a.shape
    out[max(y, 0):h + min(y, 0), max(x, 0):w + min(x, 0)] = a[max(-y, 0):h - max(y, 0), max(-x, 0):w - max(x, 0)]; return out

H, V, B = 10.0, 2.75, 2.35  # height of a letter, thickness of upright and level strokes

def letter(c):
    """Outer polygons and holes of a letter, 10 units high, and its width."""
    m = H / 2
    if c == 'I': return [[(.7, 0), (V, 0), (V, H - .7), (V - .7, H), (0, H), (0, .7)]], [], V
    if c == 'E':
        w = 6.7
        return [[(.9, 0), (w, 0), (w - .75, B), (V, B), (V, m - B / 2), (w - .9, m - B / 2), (w - 1.6, m + B / 2), (V, m + B / 2), (V, H - B), (w - .75, H - B), (w, H), (.9, H), (0, H - .9), (0, .9)]], [], w
    if c == 'F':
        w = 6.6
        return [[(.9, 0), (w, 0), (w - .75, B), (V, B), (V, m - B / 2 + .2), (w - .9, m - B / 2 + .2), (w - 1.6, m + B / 2 + .2), (V, m + B / 2 + .2), (V, H - .7), (V - .7, H), (0, H), (0, .9)]], [], w
    if c == 'D':
        w = 7.7
        return [[(0, 0), (w - 2.3, 0), (w, 2.3), (w, H - 2.3), (w - 2.3, H), (0, H)]], [[(V, B), (w - 3.3, B), (w - V, B + 1.1), (w - V, H - B - 1.1), (w - 3.3, H - B), (V, H - B)]], w
    if c == 'O':
        w = 7.9
        return [[(1.9, 0), (w - 1.9, 0), (w, 1.9), (w, H - 1.9), (w - 1.9, H), (1.9, H), (0, H - 1.9), (0, 1.9)]], [[(V + .75, B), (w - V - .75, B), (w - V, B + .85), (w - V, H - B - .85), (w - V - .75, H - B), (V + .75, H - B), (V, H - B - .85), (V, B + .85)]], w
    if c == 'N':
        w = 7.9
        return [[(0, 0), (V + .1, 0), (w - V, 5.3), (w - V, 0), (w - .7, 0), (w, .7), (w, H), (w - V - .1, H), (V, 4.7), (V, H), (.7, H), (0, H - .7)]], [], w
    if c == 'T':
        w = 7.2; a = (w - V) / 2
        return [[(.75, 0), (w - .75, 0), (w, .75), (w - .35, B), (a + V, B), (a + V, H - .7), (a + V - .7, H), (a, H), (a, B), (.35, B), (0, .75)]], [], w
    if c == 'V':
        w = 8.5; a = w / 2
        return [[(0, 0), (V + .15, 0), (a, 6.3), (w - V - .15, 0), (w, 0), (a + 1.75, H - .6), (a + 1.2, H), (a - 1.2, H), (a - 1.75, H - .6)]], [], w
    if c == 'Z':
        w = 7.3
        return [[(0, 0), (w - .8, 0), (w, .8), (w, 2.9), (3.5, H - B), (w - .55, H - B), (w, H), (.8, H), (0, H - .8), (0, 7.1), (3.8, B), (.55, B)]], [], w
    if c == 'H':
        w = 7.8
        return [[(.7, 0), (V, 0), (V, m - B / 2), (w - V, m - B / 2), (w - V, 0), (w, 0), (w, H - .7), (w - .7, H), (w - V, H), (w - V, m + B / 2), (V, m + B / 2), (V, H), (0, H), (0, .7)]], [], w

def text_width(text, unit, gap): return sum(letter(c)[2] * unit for c in text) + gap * (len(text) - 1)

def draw_text(mask, text, x, y, unit, gap):
    d = ImageDraw.Draw(mask)
    for c in text:
        solid, holes, w = letter(c)
        for p in solid: d.polygon([(x + a * unit, y + b * unit) for a, b in p], fill=255)
        for p in holes: d.polygon([(x + a * unit, y + b * unit) for a, b in p], fill=0)
        x += w * unit + gap

def ramp(t, stops):
    xs = [s[0] for s in stops]
    return np.stack([np.interp(t, xs, [s[1][k] for s in stops]) for k in range(3)], -1)

ICE = [(0, (246, 251, 255)), (.30, (196, 222, 246)), (.50, (128, 172, 222)), (.53, (70, 116, 178)), (.72, (112, 160, 214)), (1, (206, 230, 250))]
GOLD = [(0, (255, 244, 190)), (.35, (250, 206, 92)), (.52, (206, 140, 28)), (.56, (150, 92, 12)), (.8, (222, 164, 52)), (1, (255, 226, 140))]
STEEL = [(0, (252, 254, 255)), (.45, (206, 218, 232)), (.55, (150, 168, 190)), (1, (226, 234, 243))]
NAVY = [(0, (66, 110, 186)), (.5, (26, 54, 116)), (1, (12, 26, 66))]

def metal(mask, stops, bevel, top, bottom, grain=0.0, strength=1.0, seed=3, dark=(22, 52, 118)):
    """Colour of a bevelled metal surface; the light comes from the upper left."""
    a = np.asarray(mask, np.float32) / 255
    d = distance(a > .5, int(bevel) + 2)
    h = gaussian_filter(np.clip(d / bevel, 0, 1).astype(np.float32), bevel * .16) * bevel
    gy, gx = np.gradient(h)
    y = np.mgrid[0:a.shape[0], 0:a.shape[1]][0].astype(np.float32)
    t = np.clip((y - top) / (bottom - top), 0, 1)
    c = ramp(t, stops).astype(np.float32)
    if grain:
        n = gaussian_filter(np.random.default_rng(seed).normal(0, 1, a.shape).astype(np.float32), (.7, 14)); c *= (1 + grain * n / n.std())[..., None]
    lit = np.clip(gy * .85 + gx * .5, -1, 1) * strength
    up, down = np.clip(lit, 0, 1)[..., None], np.clip(-lit, 0, 1)[..., None]
    c = c * (1 - up * .8) + np.array([255, 255, 255]) * up * .8
    c = c * (1 - down * .85) + np.array(dark) * down * .85
    return np.clip(c, 0, 255), a

class Canvas:
    def __init__(self, w, h): self.c = np.zeros((h, w, 3), np.float32); self.a = np.zeros((h, w), np.float32)
    def put(self, colour, a):
        colour = np.broadcast_to(np.asarray(colour, np.float32), self.c.shape); a = np.clip(a, 0, 1); out = a + self.a * (1 - a)
        self.c = np.where(out[..., None] > 1e-4, (colour * a[..., None] + self.c * (self.a * (1 - a))[..., None]) / np.maximum(out, 1e-4)[..., None], self.c); self.a = out
    def image(self, size=None):
        p = np.dstack([self.c * self.a[..., None], self.a * 255]).clip(0, 255)  # premultiplied for clean edges
        ch = [Image.fromarray(p[..., k].astype(np.float32)) for k in range(4)]
        if size: ch = [i.resize(size, Image.LANCZOS) for i in ch]
        p = np.stack([np.asarray(i) for i in ch], -1); al = p[..., 3:4].clip(0, 255)
        return Image.fromarray(np.dstack([(p[..., :3] / np.maximum(al / 255, 1 / 255)).clip(0, 255), al]).round().astype(np.uint8), 'RGBA')

def grow(a, r): return np.clip(r + 1 - distance(a < .5, int(r) + 2), 0, 1).astype(np.float32)
def drop(a, dy, blur, dx=0): return gaussian_filter(shift(a, (dy, dx), order=1), blur)
