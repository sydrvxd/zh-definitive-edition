"""Definitive Edition: pictures of twigs with leaves, needles or flowers and of bark, drawn by script (used by trees.py).

Every layer is a picture of 1024 x 1024 with alpha. Leaf layers hold 2 x 2 different twigs, the root of a twig is in the middle of its lower edge.
The colours are neutral (about 1.0 = the colour of the kind of tree), the shader multiplies the colours of the tree. Bark layers repeat."""
import math
import torch
from groundlib import *

LAYERS = ['broad', 'oak', 'maple', 'birch', 'willow', 'pine', 'fir', 'cypress', 'bamboo', 'blossom', 'twig', 'shrub', 'fan', 'frond', 'bark', 'barkbirch', 'barkpalm', 'stalk', 'dry']
S = 1024  # points of one twig while drawing, twice the size of the result


class Sheet:
    def __init__(self, k=0.84): self.k = k; self.c = Canvas(S); self.tone, self.nx, self.ny, self.wood = [], [], [], []; self.n = 0; self.z = 0

    def add(self, px, py, z, tone, nx, ny, wood=False):
        """points (0 .. 1, y up) with height, brightness and slope for every single point"""
        px = 0.5 + (px - 0.5) * self.k; py = py * self.k  # nothing is cut off at the edge
        ok = (px > 0.002) & (px < 0.998) & (py > 0.002) & (py < 0.998); m = int(ok.sum())
        self.c.put(px[ok] * S, (1 - py[ok]) * S, z[ok].clamp(0, 15), torch.arange(self.n, self.n + m, device=D))
        for store, v in ((self.tone, tone), (self.nx, nx), (self.ny, ny)): store.append(v.expand_as(px)[ok] if torch.is_tensor(v) else torch.full((m,), float(v), device=D))
        self.wood.append(torch.full((m,), 1.0 if wood else 0.0, device=D)); self.n += m

    def read(self):
        hit, h, k = self.c.read(); k = k.clamp(min=0, max=max(self.n - 1, 0)); pick = lambda v: torch.where(hit, torch.cat(v)[k], torch.zeros_like(h))
        return hit.float(), pick(self.tone), pick(self.nx), pick(self.ny), pick(self.wood)


def line(sh, pts, w0, w1, z=1.0, tone=0.75):
    """a twig along the points"""
    pts = torch.tensor(pts, device=D, dtype=torch.float32); seg = pts[1:] - pts[:-1]; L = seg.norm(dim=1); total = L.sum(); n = max(int(total.item() * S * 1.6), 4)
    t = (torch.arange(n, device=D) + 0.5) / n * total; e = torch.cumsum(L, 0); i = torch.searchsorted(e, t).clamp(max=len(L) - 1); f = 1 - (e[i] - t) / L[i]
    p = pts[i] + seg[i] * f[:, None]; d = seg[i] / L[i][:, None]; w = w0 + (w1 - w0) * t / total; k = max(int(max(w0, w1) * S * 3), 5); s = (torch.arange(k, device=D) + 0.5) / k * 2 - 1
    px = p[:, :1] - d[:, 1:] * w[:, None] * s; py = p[:, 1:] + d[:, :1] * w[:, None] * s
    sh.add(px, py, z + 0.2 * torch.sqrt(1 - s * s).expand_as(px), tone * torch.ones_like(px), (-d[:, 1:] * s * 0.9).expand_as(px), (d[:, :1] * s * 0.9).expand_as(px), True)


def shape(kind, t, s):
    """outline of a leaf: t 0 .. 1 along, s -1 .. 1 across -> along, across (in lengths of the leaf)"""
    if kind == 'maple':
        a = s * math.pi * 0.9; r = torch.full_like(a, 0.24)
        for at, high in ((0.0, 0.72), (0.88, 0.62), (-0.88, 0.62), (1.85, 0.42), (-1.85, 0.42)): r = torch.maximum(r, high * (1 - ((a - at).abs() / 0.62) ** 1.1).clamp(min=0) + 0.05 * torch.cos(a * 21))
        return 0.30 + t * r * torch.cos(a) * 0.85, t * r * torch.sin(a) * 0.85
    if kind == 'petal':
        a = s * math.pi; r = 0.32 + 0.18 * torch.cos(5 * a).abs() ** 0.6; return 0.5 + t * r * torch.cos(a), t * r * torch.sin(a)
    if kind == 'oak': w = 0.27 * torch.sin(math.pi * t.clamp(0, 1) ** 0.75) ** 0.7 * (1 + 0.30 * torch.sin(t * 27.0))
    elif kind == 'birch': w = 0.40 * torch.sin(math.pi * t ** 0.55) ** 0.9 * (1 - 0.25 * t)
    elif kind == 'long': w = 0.085 * torch.sin(math.pi * t ** 0.7) ** 0.8
    elif kind == 'needle': w = 0.035 * (1 - t ** 4)
    elif kind == 'round': w = 0.36 * torch.sin(math.pi * t ** 0.9) ** 0.6
    else: w = 0.27 * torch.sin(math.pi * t ** 0.72) ** 0.85
    return t, w * s


def leaves_(sh, kind, x, y, ang, L, z, g, bend=0.3, tone=(0.80, 1.18), res=None, tilt=0.55, lean=None, dark=None):
    """many leaves at once: x, y roots, ang direction, L length"""
    n = len(x); r = torch.rand(6, n, device=D, generator=g); T = res or max(int(L.max().item() * S * 1.35), 6); W = T if kind in ('maple', 'petal') else max(int(T * (0.12 if kind == 'needle' else 0.25 if kind == 'long' else 0.75)), 4)
    if kind in ('maple', 'petal'): W = int(T * 3.0)
    t = (torch.arange(T, device=D) + 0.5) / T; s = (torch.arange(W, device=D) + 0.5) / W * 2 - 1; t_, s_ = torch.meshgrid(t, s, indexing='ij'); al, ac = shape(kind, t_, s_)
    step = max(1, 20_000_000 // (T * W))
    for i in range(0, n, step):
        j = slice(i, i + step); e = lambda v: v[j][:, None, None]; b = (e(r[0]) - 0.5) * 2 * bend; a, c = al[None], ac[None] + b * al[None] ** 2 * 0.5
        ca, sa = torch.cos(e(ang)), torch.sin(e(ang)); px = e(x) + (a * ca - c * sa) * e(L); py = e(y) + (a * sa + c * ca) * e(L)
        rib = torch.exp(-(ac / 0.012) ** 2) if kind not in ('needle', 'petal') else torch.zeros_like(ac)
        vein = 0.05 * torch.sin((t_ + s_.abs() * 0.25) * 38) if kind in ('broad', 'oak', 'birch', 'maple') else 0 * t_
        q = (e(r[1]) * (tone[1] - tone[0]) + tone[0]) * (1 + vein + 0.16 * rib + 0.10 * (t_ - 0.5))[None]
        fold = torch.sign(s_) * 0.35 * (0 if kind == 'needle' else 1) + (s_ * 0.8 if kind == 'needle' else 0); tx, ty = (e(r[2]) - 0.5) * 2 * tilt, (e(r[3]) - 0.5) * 2 * tilt
        if lean is not None: tx, ty = tx - sa * e(lean), ty + ca * e(lean)  # the needles of a shoot lie around it like on a round brush
        if dark is not None: q = q * e(dark)
        nx = -sa * fold[None] + tx; ny = ca * fold[None] + ty; zz = e(z) + 0.15 * e(r[4]) - 0.05 * (s_ ** 2)[None]
        sh.add(px, py, zz.expand_as(px), q.expand_as(px), nx.expand_as(px), ny.expand_as(px))


def grow(g, side, spread, reach, start=0.12, curve=0.25, sway=0.10, top=0.94, wild=0.0):
    """main stem with side twigs: list of (points, width at the root)"""
    r = lambda: torch.rand(1, device=D, generator=g).item(); m = []; x, y, a = 0.5, 0.0, math.pi / 2 + (r() - 0.5) * sway; n = 14; out = []
    for i in range(n + 1): m.append((x, y)); a += (r() - 0.5) * sway; x += math.cos(a) * top / n; y += math.sin(a) * top / n
    out.append((m, 0.011))
    for i in range(side):
        f = start + (0.96 - start) * (i + 0.6 * r()) / side; k = min(int(f * n), n - 1); u = f * n - k; px, py = m[k][0] * (1 - u) + m[k + 1][0] * u, m[k][1] * (1 - u) + m[k + 1][1] * u
        d = 1 if i % 2 else -1; a = math.pi / 2 - d * (spread * (0.8 + 0.4 * r() - 0.5 * wild * (r() - 0.5))); L = reach * (1.05 - 0.55 * f) * (0.75 + 0.5 * r()) * (1 - 0.55 * wild * r()); p = []
        for j in range(8): p.append((px, py)); a += d * curve / 8 * (0.5 + r()); px += math.cos(a) * L / 7; py += math.sin(a) * L / 7
        out.append((p, 0.006))
    return out


def along(p, g, n, jitter=0.0):
    """n places along a line, with its direction"""
    p = torch.tensor(p, device=D, dtype=torch.float32); t = ((torch.arange(n, device=D) + 0.3 + 0.7 * torch.rand(n, device=D, generator=g)) / n * (len(p) - 1)).clamp(max=len(p) - 1.001)
    i = t.long(); f = (t - i)[:, None]; q = p[i] * (1 - f) + p[i + 1] * f; d = p[i + 1] - p[i]; return q[:, 0], q[:, 1], torch.atan2(d[:, 1], d[:, 0]), t / (len(p) - 1)


def twig(kind, seed):
    g = gen(seed); sh = Sheet(); R = lambda n: torch.rand(n, device=D, generator=g); sgn = lambda n: torch.where(torch.arange(n, device=D) % 2 == 0, 1.0, -1.0)
    if kind in ('broad', 'oak', 'maple', 'birch', 'blossom', 'shrub'):
        side, spread, reach = dict(broad=(7, 0.95, 0.56), oak=(7, 0.95, 0.56), maple=(6, 0.95, 0.56), birch=(8, 0.90, 0.56), blossom=(8, 0.9, 0.56), shrub=(9, 0.75, 0.58))[kind]
        per, size, leaf = dict(broad=(5, 0.088, 'broad'), oak=(4, 0.105, 'oak'), maple=(5, 0.112, 'maple'), birch=(6, 0.064, 'birch'), blossom=(8, 0.058, 'petal'), shrub=(9, 0.070, 'round'))[kind]
        for p, w in grow(g, side, spread, reach, wild=1.0):
            own = 0.76 + 0.48 * R(1).item(); line(sh, p, w, w * 0.3, 0.6); n = int(per * (1.6 if w > 0.01 else 1.0)); x, y, a, t = along(p, g, n)
            a = a + sgn(n) * (0.95 - 0.5 * t) * (0.7 + 0.6 * R(n)) if leaf != 'petal' else R(n) * 6.28; k = (0.25 + 0.75 * smooth(0.0, 0.25, t)) if w > 0.01 else 1.0
            leaves_(sh, leaf, x, y, a, size * (0.7 + 0.5 * R(n)) * k, 1.0 + R(n) * 6, g, tone=(0.90 * (own + 1) / 2, 1.12 * (own + 1) / 2) if kind == 'blossom' else (0.80 * own, 1.18 * own))
    elif kind == 'willow':  # hangs down: the root is above in the tree, the picture is turned by the card
        for i in range(6):  # single strands with air between them, begin and end at different heights
            x, a, p = 0.5 + (i - 2.5) * 0.155 + 0.05 * (R(1).item() - 0.5), math.pi / 2 + (i - 2.5) * 0.04, []; y = 0.0 if i in (2, 3) else 0.30 * R(1).item(); L = (0.45 + 0.52 * R(1).item()) * (0.97 - y)
            for j in range(12): p.append((x, y)); a += (math.pi / 2 - a) * 0.22 + (R(1).item() - 0.5) * 0.14; x += math.cos(a) * L / 11; y += math.sin(a) * L / 11
            line(sh, p, 0.004, 0.002, 0.5); n = int(30 * L) + 4; own = 0.78 + 0.44 * R(1).item(); x, y, a, t = along(p, g, n); leaves_(sh, 'long', x, y, a + sgn(n) * (0.40 + 0.5 * R(n)), (0.085 + 0.055 * R(n)) * (1.1 - 0.5 * t), 1 + R(n) * 5, g, 0.5, (0.80 * own, 1.18 * own))
    elif kind in ('fir', 'pine'):  # a shoot with its needles is what the eye can still see from the camera of the game: each has its own light, a dark root, a light tip and air beside it
        fir = kind == 'fir'
        for p, w in grow(g, *((13, 0.80, 0.50, 0.04, -0.20, 0.05, 0.94, 0.25) if fir else (8, 0.80, 0.50, 0.15, -0.30, 0.05, 0.94, 0.5))):
            main = w > 0.01; line(sh, p, w * 0.8, w * 0.35, 0.6, 0.55); total = sum(math.dist(p[k], p[k + 1]) for k in range(len(p) - 1)); m = max(int(total / (0.052 if fir else 0.085)), 2)
            for q in range(m + 1):  # shoots left and right, one at the end
                last = q == m; f = min((q + 0.35 + 0.4 * R(1).item()) / m, 0.999) * (len(p) - 1); k = min(int(f), len(p) - 2); u = f - k; x, y = p[k][0] * (1 - u) + p[k + 1][0] * u, p[k][1] * (1 - u) + p[k + 1][1] * u
                if main and f < (len(p) - 1) * 0.72: continue
                a = math.atan2(p[k + 1][1] - p[k][1], p[k + 1][0] - p[k][0]) + (0.0 if last else (1 if q % 2 else -1) * (0.62 + 0.22 * R(1).item())); L = (0.095 if fir else 0.10) * (0.75 + 0.6 * R(1).item()) * (1.15 - 0.45 * f / (len(p) - 1)); b = (R(1).item() - 0.5) * 0.5
                r = [(x + math.cos(a + b * t) * L * t, y + math.sin(a + b * t) * L * t) for t in (0.0, 0.35, 0.7, 1.0)]; own = 0.70 + 0.62 * R(1).item(); z = 1 + 7 * R(1).item(); line(sh, r, 0.0035, 0.002, z, 0.6)
                n = 60 if fir else 34; x_, y_, a_, t = along(r, g, n); side = sgn(n); leaves_(sh, 'needle', x_, y_, a_ + side * ((0.95 if fir else 0.75) - 0.45 * t) * (0.6 + 0.6 * R(n)), (0.026 + 0.012 * R(n)) if fir else (0.060 + 0.030 * R(n)), z + 0.3 + R(n) * 0.8, g, 0.15, (0.80 * own, 1.18 * own), tilt=0.3, lean=0.55 * side, dark=(0.62 + 0.48 * t))
    elif kind == 'cypress':  # pointed shoots that all grow upwards, each with its own light
        for i in range(30):
            f = i / 29; x, y, a_ = 0.5 + (R(1).item() - 0.5) * 0.62 * (1 - 0.5 * f), 0.55 * f * (0.7 + 0.5 * R(1).item()), math.pi / 2; a_ -= (x - 0.5) * 0.9; L = 0.30 + 0.16 * R(1).item(); b = (R(1).item() - 0.5) * 0.3
            p = [(x + math.cos(a_ + b * t) * L * t, y + math.sin(a_ + b * t) * L * t) for t in (0.0, 0.25, 0.5, 0.75, 1.0)]; own = 0.62 + 0.72 * R(1).item(); z = 9 - 7 * f + 3 * R(1).item(); line(sh, p, 0.005, 0.002, z, 0.6)
            n = 110; x, y, a, t = along(p, g, n); side = sgn(n); leaves_(sh, 'round', x, y, a + side * (0.35 + 0.35 * R(n)), (0.030 + 0.016 * R(n)) * (1.15 - 0.75 * t), z + 0.3 + R(n), g, 0.2, (0.80 * own, 1.20 * own), tilt=0.3, lean=0.5 * side, dark=0.66 + 0.46 * t)
    elif kind == 'bamboo':
        for p, w in grow(g, 9, 0.75, 0.42, 0.1, 0.4):
            line(sh, p, w * 0.7, w * 0.3, 0.6); n = 9; x, y, a, t = along(p, g, n); leaves_(sh, 'long', x, y, a + sgn(n) * (0.3 + 0.5 * R(n)), 0.20 + 0.12 * R(n), 1 + R(n) * 5, g, 0.6)
    elif kind == 'twig':
        for p, w in grow(g, 11, 0.7, 0.55, 0.10, -0.2, 0.25):
            line(sh, p, w * 1.1, w * 0.45, 1.0, 0.95)
            for i in range(5 if w < 0.01 else 0):
                k = 2 + i; a = math.atan2(p[k][1] - p[k - 1][1], p[k][0] - p[k - 1][0]) + (1 if i % 2 else -1) * (0.5 + 0.4 * R(1).item()); L = 0.07 + 0.10 * R(1).item(); b = (R(1).item() - 0.5) * 0.4
                line(sh, [p[k], (p[k][0] + math.cos(a) * L * 0.5, p[k][1] + math.sin(a) * L * 0.5), (p[k][0] + math.cos(a + b) * L, p[k][1] + math.sin(a + b) * L)], 0.0035, 0.0018, 0.9, 0.95)
    elif kind == 'fan':  # low desert bush: stems out of one root, each with its own light, air between their ends
        for i in range(15):
            a = math.pi / 2 + (i - 7) * 0.150 + (R(1).item() - 0.5) * 0.12; L = 0.58 + 0.40 * R(1).item(); x, y, p = 0.5, 0.0, []; b = -(a - math.pi / 2) * 0.05
            for j in range(8): p.append((x, y)); a += b + (R(1).item() - 0.5) * 0.12; x += math.cos(a) * L / 7; y += math.sin(a) * L / 7
            own = 0.66 + 0.66 * R(1).item(); z = 1 + 9 * R(1).item(); line(sh, p, 0.007, 0.0025, z, 0.7 * own); n = 20; x, y, a, t = along(p, g, n); side = sgn(n)
            leaves_(sh, 'long', x, y, a + side * (0.55 + 0.35 * R(n)), (0.085 + 0.055 * R(n)) * (0.35 + 0.75 * t), z + 0.3 + R(n), g, 0.4, (0.80 * own, 1.20 * own), tilt=0.4, lean=0.4 * side, dark=0.60 + 0.50 * t)
    elif kind == 'dry':  # the dead leaves of a palm, they hang down close to the trunk
        for i in range(34):
            x, a, p = 0.06 + 0.88 * (i + 0.6 * R(1).item()) / 34, math.pi / 2 + (R(1).item() - 0.5) * 0.10, []; y = 0.0; L = 0.62 + 0.36 * R(1).item(); w = 0.007 + 0.006 * R(1).item(); tone = 0.70 + 0.65 * R(1).item()
            for j in range(9): p.append((x, y)); a += (R(1).item() - 0.5) * 0.10; x += math.cos(a) * L / 8; y += math.sin(a) * L / 8
            line(sh, p, w, w * 0.35, 1.0 + 6 * R(1).item(), tone); n = 9; x, y, a, t = along(p, g, n); k = t > 0.35; m = int(k.sum())
            if m: leaves_(sh, 'long', x[k], y[k], a[k] + sgn(m) * (0.12 + 0.18 * R(m)), 0.10 + 0.08 * R(m), 1 + R(m) * 6, g, 0.3, (0.65, 1.15))
    elif kind == 'frond':  # leaf of a palm, along the whole height
        p = [(0.5, 0.0), (0.5, 0.25), (0.5, 0.5), (0.5, 0.75), (0.5, 0.97)]; line(sh, p, 0.018, 0.004, 5.0, 1.1); n = 150; x, y, a, t = along(p, g, n)
        L = 0.46 * (torch.sin(math.pi * (0.12 + 0.86 * t)) ** 0.6) * (0.88 + 0.2 * R(n)); leaves_(sh, 'long', x, y, a + sgn(n) * (1.05 - 0.55 * t + 0.10 * R(n)), L.clamp(min=0.05), 1 + R(n) * 3, g, 0.35, (0.82, 1.16), tilt=0.35)
    a, tone, nx, ny, wood = sh.read(); tone = torch.where(wood > 0, tone * 0.62, tone) if kind not in ('twig', 'dry') else tone
    # young leaves at the end are lighter than the old ones inside of the crown
    lo, hi = dict(fir=(0.55, 1.30), pine=(0.62, 1.28), cypress=(0.75, 1.18), frond=(0.80, 1.12), broad=(0.84, 1.12), oak=(0.84, 1.12), maple=(0.84, 1.12), birch=(0.86, 1.10), shrub=(0.80, 1.14)).get(kind, (1.0, 1.0)); y = 1 - (torch.arange(S, device=D) + 0.5)[:, None] / S; tone = (tone * (lo + (hi - lo) * y)).clamp(max=1.42)
    return a, tone, nx, ny


def bark(kind, seed):
    """repeats; 1 picture = one turn around the trunk"""
    n = S * 2; g = gen(seed)
    if kind == 'bark':
        p = noise(n, 9, seed, 5, 0.6, (2.2, 0.45)); q = 1 - p.abs().clamp(0, 1.2) / 1.2; groove = smooth(0.55, 1.0, q); h = 1 - groove + 0.12 * noise(n, 40, seed + 1, 3, 0.7, (1, 0.6)); tone = 1.02 - 0.22 * groove + 0.06 * noise(n, 14, seed + 2, 4); slope = slopes(blur(h, 3), 1.0) * 26
    elif kind == 'barkbirch':
        d = noise(n, 11, seed, 4, 0.6, (0.35, 1.8)); mark = smooth(1.15, 1.7, d); patch = smooth(1.5, 2.1, noise(n, 5, seed + 1, 4, 0.6)); tone = 1.05 - 0.75 * torch.maximum(mark, patch) + 0.03 * noise(n, 30, seed + 2, 3); h = -0.5 * mark - 0.4 * patch; slope = slopes(blur(h, 3), 1.0) * 12
    elif kind == 'barkpalm':
        y = (torch.arange(n, device=D) + 0.5)[:, None] / n + 0.012 * noise(n, 4, seed, 3); f = (y * 14) % 1; ring = torch.where(f < 0.8, f / 0.8, (1 - f) / 0.2); fib = noise(n, 60, seed + 1, 2, 0.6, (1.6, 0.25)); h = ring + 0.1 * fib; tone = 0.46 + 0.78 * ring ** 1.5 + 0.07 * fib; slope = slopes(blur(h, 3), 1.0) * 24
    else:  # bamboo
        y = (torch.arange(n, device=D) + 0.5)[:, None].expand(n, n) / n; f = (y * 4) % 1; knot = torch.exp(-((f - 0.5) / 0.02) ** 2); h = knot; tone = 1.0 + 0.10 * knot - 0.30 * torch.exp(-((f - 0.545) / 0.012) ** 2) + 0.05 * noise(n, 40, seed, 2, 0.6, (2.0, 0.2)); slope = slopes(blur(h, 3), 1.0) * 14
    return tone, slope


def make_layer(kind, seed):
    """colour + alpha (1024), slope (1024)"""
    if kind.startswith('bark') or kind == 'stalk':
        tone, slope = bark(kind, seed); rgb = tone[..., None].expand(-1, -1, 3); return half(torch.cat([rgb, torch.ones_like(tone)[..., None]], -1)), half(slope)
    rows = []
    for r in range(2):
        row = []
        for c in range(2):
            a, tone, nx, ny = twig(kind, seed * 10 + r * 2 + c)
            for _ in range(24):  # the colour goes on outside of the leaves, otherwise dark edges appear in the small levels
                k = blur(a, 2.5); grow_ = blur(tone * a, 2.5) / k.clamp(min=1e-3); fill = (a <= 0) & (k > 0.004); tone = torch.where(fill, grow_, tone); break
            mean = (tone * a).sum() / a.sum().clamp(min=1); tone = torch.where((a <= 0) & (tone == 0), mean, tone); row.append(torch.stack([tone, a, nx, ny], -1))
        rows.append(torch.cat(row, 1))
    t = torch.cat(rows, 0); t = half(t); a = t[..., 1]; rgb = t[..., :1].expand(-1, -1, 3).clone()
    return torch.cat([rgb, a[..., None]], -1), t[..., 2:4] / a[..., None].clamp(min=0.25)


def seen(a, cut=0.42, step=2 ** 0.8, most=512):
    """share that the pixel shader of D3D11Plants.cpp draws of this level: pixels are step texels apart, the card reads between the texels"""
    s = a.shape[0]; k = min(most, 4 * s); g = torch.Generator().manual_seed(1); tot = 0.0; i = torch.arange(k, device=D).float() * step; yy, xx = torch.meshgrid(i, i, indexing='ij')
    for turn in (0.2, 0.7, 1.2):
        o = torch.rand(2, generator=g) * s; c, d = math.cos(turn), math.sin(turn); x = (xx * c - yy * d + o[0].item()) % s; y = (xx * d + yy * c + o[1].item()) % s; x0, y0 = x.floor(), y.floor(); fx, fy = x - x0, y - y0; x0, y0 = x0.long() % s, y0.long() % s; x1, y1 = (x0 + 1) % s, (y0 + 1) % s
        v = (a[y0, x0] * (1 - fx) + a[y0, x1] * fx) * (1 - fy) + (a[y1, x0] * (1 - fx) + a[y1, x1] * fx) * fy
        w = (v[1::2] - v[0::2]).abs().repeat_interleave(2, 0) + (v[:, 1::2] - v[:, 0::2]).abs().repeat_interleave(2, 1); q = ((v - cut) / w.clamp(min=1e-3) + 0.5).clamp(0, 1); tot += torch.where(q < 0.06, torch.zeros_like(q), q).mean().item() / 3
    return tot


def coverage_levels(im, sl, cut=0.42):
    """smaller levels whose leaves cover as much as in the first one: thin leaves do not disappear far away"""
    want = (im[..., 3] > cut).float().mean().item(); out = [(im, sl)]; a0 = im
    while out[-1][0].shape[0] > 1:
        im, s = half(a0), half(out[-1][1]); a0 = im; q = im.clone()
        if im.shape[0] >= 4 and want < 0.999:
            lo, hi = 0.2, 6.0
            for _ in range(16):
                m = (lo + hi) / 2
                if seen((im[..., 3] * m).clamp(0, 1), cut) < want: lo = m
                else: hi = m
            q[..., 3] = (im[..., 3] * hi).clamp(0, 1)
        out.append((q, s))
    return out


def save_layers(folder):
    """leaves.dds, leaves_nrm.dds: arrays with all layers"""
    import struct
    A, B = b'', b''
    for i, kind in enumerate(LAYERS):
        im, sl = make_layer(kind, 7 + i); im = torch.cat([im[..., :3] * 0.7, im[..., 3:]], -1)  # room for bright points: the shader multiplies by 1 / 0.7
        for q, s in coverage_levels(im, sl): A += bc7(q, (1.0, 1.0, 1.0, 1.6)); z = torch.sqrt((s * s).sum(-1, keepdim=True) + 1); B += bc5(s / z)
    for name, fmt, data in (('leaves', 98, A), ('leaves_nrm', 83, B)):
        head = struct.pack('<4s7I44x', b'DDS ', 124, 0xA1007, 1024, 1024, 1024 * 1024, 0, 11) + struct.pack('<2I4s5I', 32, 4, b'DX10', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x401008, 0, 0, 0, 0) + struct.pack('<5I', fmt, 3, 0, len(LAYERS), 0)
        open(f'{folder}/{name}.dds', 'wb').write(head + data)
