"""Definitive Edition: makes the trees and bushes. The model of the original is the pattern: height, outline, places of the leaves, thickness of the
trunk and colours are measured on it, trunk, branches and leaves are made new.

  python trees.py OLD OUT [names ...] [-preview]
OLD: folder with trees_old.pkl and trees_tex.pkl (meshes and pictures of the original, see F:/ZH-LAN-Build/landscape/treeinfo.py).
OUT gets one file for every pair of model and texture (<model>@<texture>.tre), leaves.dds and leaves_nrm.dds."""
import math, os, pickle, re, struct, sys, time, zlib
import numpy as np, torch
from leaflib import *

L_ = {k: i for i, k in enumerate(LAYERS)}


def K(**k): return k


# kind: how it grows | leaf, bark: pictures | cards: number of twigs near by, middle, far | size: of a twig, share of the radius of the crown | snow 0 .. 1
BROAD = K(kind='broad', leaf='broad', bark='bark', cards=(1500, 620, 210), size=0.165)
AIRY = K(kind='broad', leaf='birch', bark='bark', cards=(1500, 620, 210), size=0.16)
CONE = K(kind='cone', leaf='fir', bark='bark', cards=(420, 190, 74), size=0.40)
BARE = K(kind='broad', leaf='twig', bark='bark', cards=(800, 340, 120), size=0.21, bare=1)
RULES = [  # texture, or model:name
    (r'ptdogwod0[345]$', K(**AIRY, dense=1.35, gain=1.2)), (r'ptdogwod01_b', None), (r'ptdogwod01_s', K(**BROAD, snow=0.5)), (r'ptdogwod', BROAD), (r'ptorangetr', K(**BROAD, fruit=1)),
    (r'ptoakfall[1]$', K(**{**BARE, 'leaf': 'oak', 'size': 0.14})), (r'ptoakfall[78]$', K(**{**BROAD, 'leaf': 'oak', 'size': 0.15})), (r'ptoakfall5$', BARE), (r'ptoak|ptxoak0[12]$', K(**{**BROAD, 'leaf': 'oak'})), (r'ptxoak0[34]$', K(**BARE, snow=0.8)),
    (r'ptxmaple04', K(**BARE, snow=0.35)), (r'ptx?maple', K(**{**BROAD, 'leaf': 'maple'})), (r'ptxbirch', K(**{**AIRY, 'bark': 'barkbirch'})), (r'ptblossom', K(**{**BROAD, 'leaf': 'blossom', 'size': 0.15})),
    (r'ptxwilow', K(kind='willow', leaf='willow', bark='bark', cards=(900, 360, 120), size=0.17)), (r'ptcypress', K(kind='column', leaf='cypress', bark='bark', cards=(900, 380, 140), size=0.5)),
    (r'ptxbamb0[34]', K(kind='bamboo', leaf='bamboo', bark='stalk', cards=(160, 60, 22), size=0.75, snow=0.6)), (r'ptxbamb', K(kind='bamboo', leaf='bamboo', bark='stalk', cards=(160, 60, 22), size=0.75)),
    (r'ptpine03_s', K(kind='cone', leaf='twig', bark='bark', cards=(150, 70, 26), size=0.55, snow=0.7, bare=1)), (r'ptpine0[124]_s', K(**CONE, snow=0.55)), (r'ptpine02', K(**{**CONE, 'leaf': 'pine'})), (r'ptpine', CONE), (r'ptspruce01_s', K(**CONE, snow=0.45)), (r'ptspruce', CONE),
    (r'ptxpine0[678]', K(kind='broad', leaf='pine', bark='bark', cards=(1200, 500, 170), size=0.165, snow=0.5)), (r'ptxpine', K(kind='broad', leaf='pine', bark='bark', cards=(1200, 500, 170), size=0.165)),
    (r'ptxfir0[679]', K(kind='broad', leaf='pine', bark='bark', cards=(1200, 500, 170), size=0.165, snow=0.65)), (r'ptxfir', K(kind='broad', leaf='pine', bark='bark', cards=(1300, 540, 180), size=0.16)), (r'ptxbon', K(kind='broad', leaf='pine', bark='bark', cards=(1000, 420, 150), size=0.15)),
    (r'ptbush13', K(kind='bush', leaf='shrub', bark='bark', cards=(150, 64, 24), size=0.42, snow=0.6)), (r'ptbush12', K(kind='bush', leaf='fan', bark='bark', cards=(34, 18, 9), size=1.0, snow=0.9)), (r'ptbush0[1-4]', K(kind='bush', leaf='shrub', bark='bark', cards=(150, 64, 24), size=0.42)),
    (r'ptbush', K(kind='bush', leaf='fan', bark='bark', cards=(34, 18, 9), size=1.0)), (r'ptpalm', K(kind='palm', leaf='frond', bark='barkpalm', cards=(40, 32, 20), size=1.0)),
]


def rule(name, t):
    if re.search('Stump', name): return None
    if name == 'Bush16': return K(**{**BARE, 'kind': 'bush', 'leaf': 'birch', 'cards': (40, 20, 10), 'size': 0.7, 'bare': 0})
    for p, r in RULES:
        if re.match(p, t['tex']): return r
    return None


# ---------------------------------------------------------------- measuring the old model

def old_triangles(t):
    P, U, X, N = [], [], [], []
    for m in t['mesh']:
        if m['uv'] is None or len(m['uv']) != len(m['v']): continue
        tri = np.asarray(m['t']).astype(np.int64); P.append(np.asarray(m['v'])[tri]); N.append(np.asarray(m['n'])[tri]); U.append(np.asarray(m['uv'])[tri]); X += [m['tex'][0] if m['tex'] else ''] * len(tri)
    return torch.tensor(np.concatenate(P), device=D).float(), torch.tensor(np.concatenate(U), device=D).float(), X, torch.tensor(np.concatenate(N), device=D).float()


def look_up(tex, uv):
    h, w = tex.shape[:2]; return tex[((1 - uv[..., 1]) * h).long() % h, (uv[..., 0] * w).long() % w]


def throw(P, U, n, g):
    """points on the triangles, evenly over the area -> triangle, position, coordinates of the picture"""
    a = torch.linalg.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]).norm(dim=1) + 1e-9; i = torch.multinomial(a, n, True, generator=g); r = torch.rand(n, 2, device=D, generator=g); f = r.sum(1) > 1; r[f] = 1 - r[f]
    w = torch.stack([1 - r.sum(1), r[:, 0], r[:, 1]], 1)[..., None]; return i, (P[i] * w).sum(1), (U[i] * w).sum(1)


def measure(t, pics):
    """leaves: points with colour; trunk: middle and radius for every height"""
    P, U, X, ON = old_triangles(t); g = gen(5); names = sorted(set(X)); one = t['module'].lower() == 'w3dtreedraw'
    tex = {n: torch.tensor(np.asarray(pics[t['tex'] if one or n not in pics else n]), device=D).float() / 255 for n in names}
    i, p, uv = throw(P, U, 120000, g); c = torch.zeros(len(i), 4, device=D)
    for n in names: k = torch.tensor([x == n for x in X], device=D)[i]; c[k] = look_up(tex[n], uv[k])
    full = torch.zeros(len(P), device=D).index_add_(0, i, (c[:, 3] > 0.8).float()) / torch.bincount(i, minlength=len(P)).clamp(min=1)
    hi, lo = P[..., 2].amax(1), P[..., 2].amin(1); H = P[..., 2].max(); wood = (full > 0.93)
    k = wood[i]; trunk = p[k]; leaf = p[~k & (c[:, 3] > 0.4)]; lc = c[~k & (c[:, 3] > 0.4)][:, :3]; bc = c[k][:, :3]
    # The picture of the trunk has holes at some trees. Points low down and close to the middle are no leaves.
    if t['module'].lower() == 'w3dtreedraw' and float(H) > 10 and len(leaf) > 200:
        low = leaf[leaf[:, 2] < 0.12 * H]; far_ = torch.quantile(leaf[:, :2].norm(dim=1), 0.95)
        if len(low) > 20 and low[:, :2].norm(dim=1).median() < 0.25 * far_:
            q = low[:, :2].median(0)[0]; k = (leaf[:, 2] < 0.36 * H) & ((leaf[:, :2] - q).norm(dim=1) < 0.20 * far_ + leaf[:, 2] * 0.06)
            if len(trunk) < 500: trunk = torch.cat([trunk, leaf[k]]); bc = torch.cat([bc, lc[k]])
            leaf, lc = leaf[~k], lc[~k]
    return dict(leaf=leaf, color=lc, bark=bc, trunk=trunk, H=float(H), z0=float(P[..., 2].min()), P=P, U=U, X=X, tex=tex, N=ON)


def spread_out(p, n, g):
    """farthest points first: the first ones of the list already cover the whole tree"""
    p = p[torch.randperm(len(p), device=D, generator=g)[:6000]]; d = torch.full((len(p),), 1e9, device=D); i = 0; out = []
    for _ in range(min(n, len(p))): out.append(i); d = torch.minimum(d, ((p - p[i]) ** 2).sum(1)); i = int(d.argmax())
    return p[torch.tensor(out, device=D)]


# ---------------------------------------------------------------- mesh

class Mesh:
    def __init__(self): self.v, self.i, self.n = [], [], 0

    def add(self, pos, nor, uv, a, b, tri):
        """a: weight of the branch, of the leaf, phase, light that comes in; b: shade of colour, layer, kind"""
        self.v.append(np.concatenate([np.asarray(x, np.float32).reshape(len(pos), -1) for x in (pos, nor, uv, a, b)], 1)); self.i.append(np.asarray(tri, np.int64).reshape(-1) + self.n); self.n += len(pos)

    def get(self): return (np.concatenate(self.v), np.concatenate(self.i)) if self.v else (np.zeros((0, 16), np.float32), np.zeros(0, np.int64))


def tube(m, pts, rad, sides, layer, turns=1, R=1.0, length=None, tip=False, axis=None, crown=1.0, light=1.0):
    """branch along the points; weight of the wind grows with the distance from the trunk"""
    pts = np.asarray(pts, float); rad = np.asarray(rad, float); n = len(pts)
    if n < 2: return
    d = np.gradient(pts, axis=0); d /= np.linalg.norm(d, axis=1, keepdims=True) + 1e-9; up = np.array([1.0, 0, 0]) if abs(d[0][2]) > 0.8 else np.array([0, 0, 1.0]); V, N, UV, A, B = [], [], [], [], []; at = 0
    for k in range(n):
        x = np.cross(d[k], up); x /= np.linalg.norm(x) + 1e-9; y = np.cross(d[k], x); up = np.cross(x, d[k]) if False else up
        if k: at += np.linalg.norm(pts[k] - pts[k - 1])
        w = min(1.0, np.hypot(*(pts[k] - axis(pts[k][2]))[:2]) / crown) if axis is not None else 0.0
        for s in range(sides + 1):
            q = s / sides * 2 * math.pi; e = x * math.cos(q) + y * math.sin(q); V.append(pts[k] + e * rad[k]); N.append(e); UV.append((s / sides * turns, at / (2 * math.pi * R))); A.append((w * 0.8, 0, 0, light)); B.append((0.5, layer, 0))
    tri = [(k * (sides + 1) + s, k * (sides + 1) + s + 1, (k + 1) * (sides + 1) + s) for k in range(n - 1) for s in range(sides)] + [(k * (sides + 1) + s + 1, (k + 1) * (sides + 1) + s + 1, (k + 1) * (sides + 1) + s) for k in range(n - 1) for s in range(sides)]
    m.add(V, N, UV, A, B, tri)


def card(m, root, direction, face, width, length, layer, which, normal, weight, phase, light, shade, bend=0.0, fold=0.0, parts=1, flutter=1.0, matter=1):
    """a twig: starts at the root, 'normal' gives the soft light of the crown for every corner"""
    d = direction / (np.linalg.norm(direction) + 1e-9); s = np.cross(d, face); s /= np.linalg.norm(s) + 1e-9; f = np.cross(s, d); u0, v0 = (which % 2) * 0.5, (which // 2) * 0.5; V, N, UV, A, B, T = [], [], [], [], [], []
    cols = (-1, 0, 1) if fold else (-1, 1)
    for k in range(parts + 1):
        t = k / parts; c = root + d * length * t - f * bend * length * t * t
        for q in cols:
            p = c + s * q * width * 0.5 - f * abs(q) * fold * width * 0.5; V.append(p); N.append(normal(p, f)); UV.append((u0 + (q * 0.5 + 0.5) * 0.496 + 0.002, v0 + (1 - t) * 0.496 + 0.002)); A.append((weight, t * flutter, phase, light(p))); B.append((shade, layer, matter))
    c = len(cols)
    for k in range(parts):
        for q in range(c - 1): a = k * c + q; T += [(a, a + 1, a + c), (a + 1, a + c + 1, a + c)]
    m.add(V, N, UV, A, B, T)


# ---------------------------------------------------------------- growing

def branches(points, start, H, step, g, reach=6.0):
    """space colonisation: the branches grow towards the leaves. start: nodes of the trunk -> nodes, parents"""
    node = [np.array(p) for p in start]; par = [i - 1 for i in range(len(start))]; T = points.copy(); r = np.random.default_rng(g); alive = np.ones(len(T), bool)
    for it in range(220):
        N = np.array(node); d = np.linalg.norm(T[alive][:, None] - N[None], axis=2) if alive.any() else None
        if d is None: break
        near = d.argmin(1); dist = d[np.arange(len(near)), near]; pull = {}
        A = T[alive]
        for i, (n, q) in enumerate(zip(near, dist)):
            v = (A[i] - N[n]) / (q + 1e-9); pull.setdefault(n, []).append(v)
        new = 0
        for n, v in pull.items():
            w = np.mean(v, 0) + r.normal(0, 0.12, 3); w[2] += 0.10; w /= np.linalg.norm(w) + 1e-9
            if par[n] >= 0: b = N[n] - N[par[n]]; b /= np.linalg.norm(b) + 1e-9; w = w + 0.35 * b; w /= np.linalg.norm(w)
            p = N[n] + w * step
            if np.min(np.linalg.norm(N - p, axis=1)) > step * 0.45: node.append(p); par.append(int(n)); new += 1
        N = np.array(node); k = np.where(alive)[0]; d = np.linalg.norm(T[k][:, None] - N[None, -max(new, 1):], axis=2).min(1); alive[k[d < step * 1.6]] = False
        if not new: break
    return np.array(node), np.array(par)


def limbs(N, par, base, thin, power=2.3):
    """thickness (every branch as thick as all that grow out of it) and the branches as lines, thick ones first"""
    n = len(N); kids = [[] for _ in range(n)]
    for i, p in enumerate(par):
        if p >= 0: kids[p].append(i)
    order = []; stack = [i for i in range(n) if par[i] < 0]
    while stack: i = stack.pop(); order.append(i); stack += kids[i]
    s = np.zeros(n)
    for i in reversed(order): s[i] = max(sum(s[k] for k in kids[i]), 0) if kids[i] else 1.0
    r = s ** (1 / power); r = thin + (base - thin) * (r - 1) / max(r.max() - 1, 1e-6); lines = []; todo = [(i, None) for i in range(n) if par[i] < 0]
    while todo:
        i, frm = todo.pop(); L = ([frm] if frm is not None else []) + [i]
        while kids[i]:
            k = max(kids[i], key=lambda q: s[q]); todo += [(q, i) for q in kids[i] if q != k]; i = k; L.append(i)
        lines.append(L)
    return r, sorted(lines, key=lambda L: -r[L[min(1, len(L) - 1)]])


def smooth_line(P, k=1):
    P = np.asarray(P, float)
    for _ in range(k): P[1:-1] = P[1:-1] * 0.5 + (P[:-2] + P[2:]) * 0.25
    return P


def trunk_line(o):
    """middle and radius of the old trunk"""
    p = o['trunk'].cpu().numpy(); z0, H = o['z0'], o['H']
    if len(p) < 50: return (lambda z: np.array([0.0, 0.0, z])), H * 0.018, H * 0.018, 0.4 * H
    top = np.quantile(p[:, 2], 0.98); zs = np.linspace(max(z0, p[:, 2].min()), top, 7); mid, rad = [], []
    for a in zs:
        k = np.abs(p[:, 2] - a) < max((top - z0) / 8, 0.5); q = p[k][:, :2] if k.sum() > 10 else p[:, :2]; c = (q.max(0) + q.min(0)) / 2; mid.append(c); rad.append(np.linalg.norm(q - c, axis=1).mean())
    mid, rad = np.array(mid), np.array(rad); mid = smooth_line(np.c_[mid, zs])[:, :2]
    f = lambda z: np.array([np.interp(z, zs, mid[:, 0]) if z <= top else mid[-1, 0] + (mid[-1, 0] - mid[0, 0]) / (top - zs[0] + 1e-6) * (z - top), np.interp(z, zs, mid[:, 1]) if z <= top else mid[-1, 1] + (mid[-1, 1] - mid[0, 1]) / (top - zs[0] + 1e-6) * (z - top), z])
    return f, float(np.clip(rad[1], H * 0.008, H * 0.05)), float(np.clip(rad[-2], H * 0.004, H * 0.04)), float(top)


def old_beard(o, axis, r0, top):
    """length and width of the skirt of dead leaves under the crown of a palm: leaves below the top of the trunk that stay close to it"""
    p = o['leaf'].cpu().numpy(); H = o['H']; r = np.linalg.norm(p[:, :2] - axis(top)[:2], axis=1); low = np.quantile(p[:, 2], 0.01); k = p[:, 2] < low + 0.4 * (top - low)
    if top - low < 0.06 * H or k.sum() < 50 or np.quantile(r[k], 0.8) > 0.6 * np.quantile(r, 0.97): return 0.08 * H, 0.04 * H, False
    return float(np.clip(top - low, 0.06 * H, 0.28 * H)), float(np.clip(np.quantile(r[k], 0.8), 0.03 * H, 0.14 * H)), True


def old_low(lp, green, top, crown, Rg):
    """how far the green leaves of a palm hang down: outside of the skirt of dead ones"""
    r = np.linalg.norm(lp[:, :2] - crown[:2], axis=1); k = r > 0.55 * Rg; return float(np.quantile(lp[k][:, 2], 0.04)) if k.sum() > 50 else top - 0.4 * Rg


def build(name, o, r, scales=(1.0, 1.0, 1.0), seed=None, only=None):
    """-> list of (vertices, indices), near to far"""
    seed = zlib.crc32(name.encode()) % 99991 if seed is None else seed; g = gen(seed); rng = np.random.default_rng(seed); H, z0 = o['H'], min(o['z0'], 0.0); kind = r['kind']; axis, r0, r1, top = trunk_line(o)
    leaf = o['leaf']; Rmax = torch.quantile(leaf[:, :2].norm(dim=1), 0.97).item(); lp = leaf.cpu().numpy(); cz0, cz1 = np.quantile(lp[:, 2], [0.02, 0.99]); lay, bark_ = L_[r['leaf']], L_[r['bark']]
    size0 = r['size'] * Rmax; most = r['cards'][0]; j = leaf + torch.randn(leaf.shape, device=D, generator=g) * torch.tensor([0.04, 0.04, 0.03], device=D) * Rmax; j[:, 2] = j[:, 2].clamp(max=H * 1.0 - 0.02 * H)
    F = spread_out(j, most, g).cpu().numpy(); phase = rng.random(len(F)); shade = rng.random(len(F)); which = rng.integers(0, 4, len(F)); mid = np.array([*axis((cz0 + cz1) / 2)[:2], cz0 + (cz1 - cz0) * 0.40]); high = max((cz1 - cz0) * 0.6, 1.0)
    low = np.array([mid[0], mid[1], cz0 + (cz1 - cz0) * 0.12]); half_ = np.array([Rmax, Rmax, high])  # low: the middle of the ball of light, so the lower half of the crown is not dark
    def normal(p, f):  # like a big soft ball, a little towards the face of the card
        q = (p - low) / half_
        if kind in ('cone', 'column'): q = np.array([p[0] - axis(p[2])[0], p[1] - axis(p[2])[1], 0.0]); q = q / (np.linalg.norm(q) + 0.05 * Rmax); q[2] = 0.35  # light like on a cone, no dark lower half
        q = q / (np.linalg.norm(q) + 1e-6); w = f if np.dot(f, q) >= 0 else -f; v = q * 0.70 + w * 0.30 + np.array([0, 0, 0.42]); return v / (np.linalg.norm(v) + 1e-9)
    def light(p): q = np.linalg.norm((p - mid) / half_); return 0.70 + 0.30 * min(1.0, max(0.0, (q - 0.25) / 0.65))
    out = []; sides = ((9, 6, 4), (6, 4, 3), (4, 3, 0))
    if kind in ('broad', 'willow', 'bush'):
        if kind == 'bush': start = [np.array([0, 0, z0]), np.array([0, 0, z0 + 0.12 * H])]; r0 = max(H * 0.03, 0.12)
        else:
            zc = max(cz0 + 0.10 * (cz1 - cz0), z0 + 0.12 * H); steps = max(4, int((zc - z0) / (0.045 * H))); start = [axis(z) for z in np.linspace(z0, zc, steps)]
            for k in range(1, len(start)): start[k] = start[k] + np.r_[rng.normal(0, r0 * 0.25, 2), 0]
        want = F[:min(len(F), 240 if kind != 'bush' else 40)]
        if kind == 'willow': want = want[want[:, 2] > cz0 + 0.45 * (cz1 - cz0)]
        N, par = branches(want, start, H, 0.042 * H if kind != 'bush' else 0.09 * H, seed); rad, lines = limbs(N, par, r0, max(0.0014 * H, 0.03), 1.8); rad[len(start):] *= 0.62  # the leaves are what counts
        rad[0] *= 1.35  # the foot of the trunk is wider
        if r['leaf'] == 'fan': lines = []  # the stems are in the picture
        if len(rad) > 1: rad[1] *= 1.08
        for lod in range(3):
            if only is not None and lod != only: out.append(None); continue
            least = 0.0 if kind not in ('broad', 'willow') else 0.85 if r['leaf'] in ('pine', 'fir') else 0.42 if r['leaf'] == 'twig' else 0.55 if kind == 'willow' else 0.75; thin = min(1.0, (scales[lod] / least) ** 2) if least else 1.0; scale = max(scales[lod], least); size = size0 * scale; m = Mesh(); s = sides[lod]; count = {0: 130, 1: 24, 2: 4}[lod] if not r.get('bare') else {0: 500, 1: 160, 2: 24}[lod]
            for q, L in enumerate(lines[:count]):
                P = smooth_line(N[L], 1); k = rad[L].copy(); k[0] = min(k[0], k[1] * 1.15) if q and len(k) > 1 else k[0]; k[-1] *= 0.5
                if lod and len(P) > 4: keep = sorted({*range(0, len(P), 2 if lod == 1 else 3), len(P) - 1}); P, k = P[keep], k[keep]
                n = s[0] if q == 0 else s[1] if k[0] > 0.25 * r0 else (s[2] or 3) if lod else 3
                tube(m, P, k, n, bark_, 2 if k[0] > 0.6 * r0 else 1, max(k[0], 0.1), axis=axis, crown=Rmax, light=0.9 if q == 0 else 0.42 + 0.36 * min(1.0, k[0] / r0))
            c = r['cards'][lod]; grow_ = (most / c) ** 0.42 if lod else 1.0; c = max(int(c * thin), 12); T = np.array(N[len(start) - 1:]) if len(N) > len(start) else N
            for i, p in enumerate(F[:c]):
                d2 = np.linalg.norm(T - p, axis=1); q = T[d2.argmin()]; out_ = p - mid; out_[2] *= 0.5; out_ /= np.linalg.norm(out_) + 1e-6; w = size * grow_ * (0.85 + 0.35 * phase[i])
                if kind == 'willow':
                    drop = 0.55 * (cz1 - cz0) * (0.6 + 0.5 * phase[i]) * (0.7 if p[2] > cz1 - 0.2 * (cz1 - cz0) else 1.0); a = np.array([p[0], p[1], min(p[2] + drop * 0.6, cz1)]); lean = np.array([out_[0] * 0.18, out_[1] * 0.18, -1.0]); face = np.array([out_[0], out_[1], 0.15]) + rng.normal(0, 0.35, 3)
                    card(m, a, lean, face, w * 1.1, min(drop, a[2] - cz0 * 0.8 - z0), lay, which[i], normal, 0.5 + 0.5 * min(1, np.hypot(*p[:2]) / Rmax), phase[i], light, shade[i], 0.08, 0, 3 if lod == 0 else 1, 1.6); continue
                v = (p - q); v = v / (np.linalg.norm(v) + 1e-6); d = v * 0.4 + out_ * 0.7 + rng.normal(0, 0.28, 3) + np.array([0, 0, 0.22 if kind != 'bush' else 0.5]); d /= np.linalg.norm(d)
                face = np.array([0, 0, 1.0]) * 0.55 + out_ * 0.45 + rng.normal(0, 0.40, 3); root = p - d * w * 0.90
                if kind == 'bush' and r['leaf'] == 'fan': a = phase[i] * 6.283; tilt = 0.25 + 0.75 * (i / max(c, 1)); d = np.array([math.cos(a) * tilt, math.sin(a) * tilt, 1.0]); d /= np.linalg.norm(d); root = np.array([math.cos(a), math.sin(a), 0]) * Rmax * 0.10 + np.array([0, 0, z0]); w = (H - z0) * 1.02 * scale * (0.75 + 0.3 * shade[i]); face = np.array([math.cos(a), math.sin(a), 0.2])
                far_ = min(1.0, np.hypot(*(p - axis(p[2]))[:2]) / Rmax); card(m, root, d, face, w * 1.12, w * 1.12, lay, which[i], normal, 0.25 + 0.75 * far_, phase[i], light, shade[i], 0.12, 0.22 if lod == 0 else 0.0, 1, 1.0)
            out.append(m.get())
    elif kind in ('cone', 'column', 'bamboo'):
        ang = np.arctan2(lp[:, 1], lp[:, 0]); top_ = np.array([*axis(H)[:2], H]); env = np.zeros(48); zz = np.linspace(cz0, H, 48); rr = np.linalg.norm(lp[:, :2] - np.array([axis(z)[:2] for z in lp[:, 2]]), axis=1)
        for k in range(48): q = np.abs(lp[:, 2] - zz[k]) < (H - cz0) / 24; env[k] = np.quantile(rr[q], 0.93) if q.sum() > 8 else 0.0
        env = np.maximum(env, 0.02 * Rmax); env[-1] *= 0.5; env[-2] *= 0.8; teeth = np.interp(np.linspace(0, 47, 48), range(48), env)
        c0 = most
        zs = [cz0 + (H * 0.985 - cz0) * ((i + 0.5) / c0 if kind == 'cone' else 1 - (1 - (i + 0.5) / c0) ** 0.85) for i in range(c0)]; order = np.argsort(rng.random(c0)); turn = rng.random() * 6.28
        for lod in range(3):
            if only is not None and lod != only: out.append(None); continue
            thin = min(1.0, (scales[lod] / 0.62) ** 2) if kind == 'cone' else 1.0; scale = max(scales[lod], 0.62) if kind == 'cone' else scales[lod]; size = size0 * scale; m = Mesh(); s = sides[lod]; Z = np.linspace(z0, H * (0.93 if kind == 'cone' else 0.99 if kind != 'bamboo' else 0.96), 12 if lod == 0 else 7 if lod == 1 else 4); f = np.interp(Z, [z0, z0 + 0.04 * H, max(top, cz0), H], [r0 * 1.3, r0, r0 * 0.62 if kind != 'bamboo' else r0 * 0.9, 0.02 * r0 + 0.03])
            tube(m, [axis(z) for z in Z], f, s[0], bark_, 2, r0, axis=axis, crown=Rmax, light=0.85); c = r['cards'][lod]; grow_ = (most / c) ** (0.42 if kind != 'cone' else 0.45) if lod else 1.0; c = max(int(c * thin), 16)
            pick = np.array(sorted({*order[:c].tolist(), *range(c0 - 6, c0)})) if c < c0 else np.arange(c0)  # the top is never missing
            for i in pick:
                z = zs[i]; a = turn + i * 2.39996 + rng.normal(0, 0.12); e = np.interp(z, zz, teeth) * (0.86 + 0.26 * phase[i]); o_ = np.array([math.cos(a), math.sin(a), 0]); base = axis(z); L = e
                far_ = lambda q: min(1.0, np.hypot(*(q - base)[:2]) / Rmax)
                if kind == 'cone':
                    droop = r.get('droop', 0.30) * (1.0 - 0.8 * (z - cz0) / (H - cz0)); d = o_ + np.array([0, 0, -droop + 0.10]); root = base + np.array([0, 0, 0.10 * L]); w = max(size * grow_ * 1.1 * (0.35 + 0.65 * L / Rmax), 0.35 * L); tip_up = i >= c0 - 6
                    if tip_up: d = o_ * 0.45 + np.array([0, 0, 1.0]); L = max(L * 0.8, 0.07 * H); root = axis(H * 0.93); w = max(w, 0.05 * H)
                    if lod == 0 and L > 0.35 * Rmax and i % 2 == 0: q = root + d / np.linalg.norm(d) * L * 0.75; tube(m, [root, (root + q) / 2 + np.array([0, 0, 0.02 * L]), q], [r0 * 0.20, r0 * 0.12, 0.03], 3, bark_, 1, r0 * 0.2, axis=axis, crown=Rmax, light=0.72)
                    roll = np.array([-o_[1], o_[0], 0]) * (0.55 if i % 2 else -0.55) * phase[i]; card(m, root, d, np.array([0, 0, 1.0]) + roll, w, L * 1.06 * (scale ** 0.25), lay, which[i], normal, 0.35 + 0.65 * L / Rmax, phase[i], light, shade[i], 0.16, 0.18 if lod == 0 else 0.0, 2 if lod < 2 and L > 0.3 * Rmax else 1, 0.6)
                elif kind == 'column':
                    p = base + o_ * e * 0.60; w = size * grow_ * 0.9 * (0.45 + 0.55 * e / Rmax); d = o_ * 0.20 + np.array([0, 0, 1.0]); card(m, p - np.array([0, 0, w * 0.5]), d, o_ + rng.normal(0, 0.35, 3), w * 1.15, w * 1.5, lay, which[i], normal, 0.3, phase[i], light, shade[i], 0.0, 0.15 if lod == 0 else 0, 1, 0.5)
                else:
                    p = base + o_ * e * 0.25; d = o_ + np.array([0, 0, 0.35 - 0.5 * phase[i]]); w = size * grow_ * (0.8 + 0.4 * shade[i]); card(m, p, d, np.array([0, 0, 1.0]) + rng.normal(0, 0.45, 3), w, max(w, e * 0.85), lay, which[i], normal, 0.8, phase[i], light, shade[i], 0.35, 0.15 if lod == 0 else 0, 2 if lod == 0 else 1, 1.3)
            out.append(m.get())
    elif kind == 'palm':
        crown = axis(top); green = lp[lp[:, 2] > top]; Lb, Rb, _ = old_beard(o, axis, r0, top); Rg = np.quantile(np.linalg.norm(green[:, :2] - crown[:2], axis=1), 0.985); up1 = (np.quantile(green[:, 2], 0.985) - top) / Rg; down1 = -(old_low(lp, green, top, crown, Rg) - top) / Rg
        for lod in range(3):
            if only is not None and lod != only: out.append(None); continue
            scale = scales[lod]; size = size0 * scale; m = Mesh(); s = sides[lod]; Z = np.linspace(z0, top, 16 if lod == 0 else 9 if lod == 1 else 5); f = np.interp(Z, [z0, z0 + 0.05 * H, top], [r0 * 1.35, r0 * 1.02, r1]); tube(m, [axis(z) for z in Z], f, (12, 8, 5)[lod], bark_, 1, r0 * 3.4, axis=axis, crown=Rg * 4, light=0.95)
            c = r['cards'][lod]; n = int(c * 0.46); scale = min(max(scale, 0.8), 1.25)
            for i in range(c):
                dry = i >= n; a = (i - (n if dry else 0)) * 2.39996 + rng.normal(0, 0.10); o_ = np.array([math.cos(a), math.sin(a), 0]); t = (i % n) / n
                if dry: k = 0.55 if i % 2 else 1.0; d = o_ * ((Rb * k - r1 * 0.7) / Lb) + np.array([0, 0, -1.0]); L = Lb * (0.92 + 0.25 * phase[i]); root = crown + o_ * r1 * 0.7 + np.array([0, 0, 0.012 * H]); card(m, root, d, o_, 2 * math.pi * Rb / (c - n) * 3.4, L, L_['dry'], which[i], lambda p, f: np.array([o_[0], o_[1], 0.45]) / 1.1, 0.12, phase[i], lambda p: 0.72 if k < 1 else 0.98, 0.5, -0.06, 0, 2 if lod == 0 else 1, 0.35, 0.7)
                else:
                    up = 1.15 * (1 - t) ** 1.3 + 0.10; x1 = Rg * (1.08 + 0.20 * phase[i]) * (0.84 + 0.16 * min(1.0, 2.5 * t)); z1 = Rg * (0.80 * up1 * (1 - t) ** 1.5 - 1.25 * down1 * t ** 0.75); q = 1 / math.sqrt(1 + up * up); s1 = up * q; L = x1 * q + z1 * s1; L = max(L, 0.5 * Rg); b = (x1 * s1 - z1 * q) / L  # the leaf ends there
                    d = o_ + np.array([0, 0, up]); root = crown + np.array([0, 0, 0.012 * H]); card(m, root, d, np.array([0, 0, 1.0]) - o_ * up * 0.8, Rg * 0.42 * scale * (1 if lod < 2 else 1.3), L, lay, which[i], normal, 0.9, phase[i], light, 0.55 + 0.45 * shade[i], b, 0.16, 6 if lod == 0 else 4 if lod == 1 else 2, 0.8)
            out.append(m.get())
    return out


# ---------------------------------------------------------------- comparison with the old one

def snow_on(up, tone, shade, snow):
    """the same as in D3D11Plants.cpp: snow lies in patches on what points upwards"""
    return smooth(0.0, 0.22, up * 0.22 + (tone - 0.95) * 1.5 + (shade - 0.5) * 0.45 - (0.75 - 1.5 * snow)) if snow > 0 else torch.zeros_like(up)


def game_light(nor, a, leafy, old, sun):
    """light of a typical map as W3DTreeBuffer::doLighting() and as D3D11Plants.cpp compute it: sun, sky, two weak lights"""
    v = lambda x: torch.tensor(x, device=D) / math.sqrt(sum(q * q for q in x)); hit = lambda s: nor @ v(s); fill = ((-sun[0], -sun[1], 0.6), (sun[1], -sun[0], 0.6))
    if old: return (0.40 + 0.85 * hit(sun).clamp(0, 1) + sum(0.16 * hit(f).clamp(0, 1) for f in fill)).clamp(max=1)
    soft = lambda q: torch.where(leafy, (q * 0.72 + 0.28).clamp(0, 1), q.clamp(0, 1)); return ((0.40 * (0.8 + 0.2 * nor[:, 2]) + 0.85 * 0.85 * soft(hit(sun)) + sum(0.16 * soft(hit(f)) for f in fill)) * a).clamp(max=1.15)  # 0.85: leaves shade each other


def picture_of(P, N, UV, A, B, tri, sheet, colors, n, ext, z0, H, yaw=0.6, pitch=0.0, count=3_000_000, snow=0.0, seed=1, old=None, sun=(0.69, -0.47, 0.55)):
    """one piece of render(): distance to the eye and colour of every point of the picture"""
    g = gen(seed); i, p, uv = throw(P, UV, count, g); view = lambda v: torch.stack([v[:, 0] * math.cos(yaw) + v[:, 1] * math.sin(yaw), v[:, 2] * math.cos(pitch) + (-v[:, 0] * math.sin(yaw) + v[:, 1] * math.cos(yaw)) * math.sin(pitch), (-(-v[:, 0] * math.sin(yaw) + v[:, 1] * math.cos(yaw))) * math.cos(pitch) + v[:, 2] * math.sin(pitch)], 1)
    if old: tex, names = old; c = torch.zeros(len(i), 4, device=D)
    if old:
        for q in set(names): k = torch.tensor([x == q for x in names], device=D)[i]; c[k] = look_up(tex[q], uv[k])
        nor = N[i].mean(1); a = torch.ones(len(i), device=D); leafy = torch.zeros(len(i), device=D) > 1; alb = c[:, :3]; al = c[:, 3] > 0.38
    else:
        im = sheet; layer = B[i][:, 0, 1].long(); h = im.shape[1]; x, y = uv[:, 0] * h - 0.5, uv[:, 1] * h - 0.5; x0, y0 = x.floor(), y.floor(); fx, fy = (x - x0)[:, None], (y - y0)[:, None]; x0, y0 = x0.long(), y0.long(); at = lambda dy, dx: im[layer, (y0 + dy) % h, (x0 + dx) % h]
        q = (at(0, 0) * (1 - fx) + at(0, 1) * fx) * (1 - fy) + (at(1, 0) * (1 - fx) + at(1, 1) * fx) * fy; nor = N[i].mean(1); nor = nor / (nor.norm(dim=1, keepdim=True) + 1e-9); a = A[i][:, :, 3].mean(1); leafy = B[i][:, 0, 2] > 0.8; sh = B[i][:, 0, 0][:, None]
        mix = (sh * 0.5 + (q[:, 1:2] / 0.7 - 0.7) * 0.8).clamp(0, 1); alb = q[:, :3] / 0.7 * torch.where(leafy[:, None], colors[0] * (1 - mix) + colors[1] * mix, colors[2]); s = snow_on(nor[:, 2], q[:, 1] / 0.7, sh[:, 0], snow)[:, None] * torch.where(leafy, 1.0, 0.5)[:, None]; alb = alb * (1 - s) + torch.tensor([0.86, 0.88, 0.92], device=D) * (0.75 + 0.35 * q[:, 1:2] / 0.7) * s; al = q[:, 3] > 0.42
    lit = game_light(nor, a, leafy, old is not None, sun)[:, None]; col = (alb * lit).clamp(0, 1); q = view(p); X = ((q[:, 0] + ext) / (2 * ext) * n).long(); Y = ((q[:, 1] - z0) / (2 * ext) * n).long(); ok = al & (X >= 0) & (X < n) & (Y >= 0) & (Y < n)
    idx = ((n - 1 - Y) * n + X)[ok]; dep = q[:, 2][ok]; best = torch.full((n * n,), -1e9, device=D).scatter_reduce(0, idx, dep, 'amax'); img = torch.zeros(n * n, 3, device=D); near = dep >= best[idx] - 1e-5; img[idx[near]] = col[ok][near]
    return best, img


PIECE = 1_500_000  # points at a time, so that a bake needs less than 2 GB of graphics memory


def render(P, N, UV, A, B, tri, sheet, colors, n, ext, z0, H, yaw=0.6, pitch=0.0, count=3_000_000, snow=0.0, seed=1, old=None, sun=(0.69, -0.47, 0.55), fine=1):
    """thrown points with depth: coverage, colour. sheet: layers, or None with old = (textures, names). fine: so many points of the grid for one of the picture, otherwise every thin leaf
    counts as a whole one. Then there are as many points thrown as the surfaces need."""
    if fine > 1: n *= fine; count = int(min(3.5 * 0.5 * torch.linalg.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]).norm(dim=1).sum().item() / (2 * ext / n) ** 2, 16e6))
    best, img = None, None; pieces = max(1, math.ceil(count / PIECE))
    for k in range(pieces):
        b, c = picture_of(P, N, UV, A, B, tri, sheet, colors, n, ext, z0, H, yaw, pitch, math.ceil(count / pieces), snow, seed + 1000 * k, old, sun)
        if best is None: best, img = b, c
        else: near = b > best; img = torch.where(near[:, None], c, img); best = torch.where(near, b, best)
    if fine > 1:
        there = (best > -1e8).float().view(1, 1, n, n); k = tf.avg_pool2d(there, fine)[0, 0]; return k, tf.avg_pool2d(img.view(n, n, 3).permute(2, 0, 1)[None], fine)[0].permute(1, 2, 0) / k[..., None].clamp(min=1e-3)
    return (best > -1e8).view(n, n), img.view(n, n, 3)


def tensors(v, i):
    t = torch.tensor(v, device=D)[torch.tensor(i, device=D).view(-1, 3)]; return t[..., 0:3], t[..., 3:6], t[..., 6:8], t[..., 8:12], t[..., 12:16]


def tints(o, r):
    """two colours of the leaves and the colour of the bark. The painted shadows of the old picture are left out: the brighter half counts"""
    c = o['color']
    if r['kind'] == 'palm': axis, r0, _, top = trunk_line(o); c = c[o['leaf'][:, 2] > top] if old_beard(o, axis, r0, top)[2] else c  # the dead leaves have the colour of the trunk
    Y = lum(c); q = torch.quantile(Y, torch.tensor([0.12, 0.45, 0.60, 0.94], device=D)); a = c[(Y > q[0]) & (Y < q[1])].mean(0); b = c[(Y > q[2]) & (Y < q[3])].mean(0)
    k = o['bark'].mean(0) if len(o['bark']) > 50 else torch.tensor([0.36, 0.31, 0.26], device=D)
    if r.get('snow'): s = (c.max(-1)[0] - c.min(-1)[0]) / Y.clamp(min=0.05); green = c[(s > torch.quantile(s, 0.5)) & (Y > q[0]) & (Y < q[3])]; a = green.mean(0) * 0.85; b = a * 1.4
    if r.get('bare'): a, b = a * 0.9, b
    return torch.stack([a, b.clamp(0, 1), k])


def write(path, lods, colors, r, o):
    """see W3DLandscape.cpp, readTree()"""
    H = o['H']; R = max(np.hypot(v[:, 0], v[:, 1]).max() for v, _ in lods); base = 0; V, I, head = [], [], []
    for v, i in lods:
        head.append((len(I) and sum(len(x) for x in I), len(i))); V.append(v); I.append(i + base); base += len(v)
    v = np.concatenate(V); i = np.concatenate(I).astype('<u4'); q = np.zeros(len(v), np.dtype([('p', '<f4', 3), ('n', 'i1', 4), ('uv', '<f2', 2), ('a', 'u1', 4), ('b', 'u1', 4)])); q['p'] = v[:, :3]; n = v[:, 3:6]; n = n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-9); q['n'][:, :3] = np.round(n * 127); q['uv'] = v[:, 6:8]; q['a'] = np.round(np.clip(v[:, 8:12], 0, 1) * 255); q['b'][:, 0] = np.round(v[:, 12] * 255); q['b'][:, 1] = v[:, 13]; q['b'][:, 2] = v[:, 14] * 255
    c = colors.cpu().numpy().reshape(-1)
    with open(path, 'wb') as f:
        f.write(struct.pack('<4sI2f9f4f', b'DTRE', 1, H, R, *c, r.get('snow', 0.0), r.get('through', 0.0 if r.get('bare') else 0.5), 0, 0) + struct.pack('<3I', len(v), len(i), len(lods)) + b''.join(struct.pack('<2I', *h) for h in head) + q.tobytes() + i.tobytes())


if __name__ == '__main__':
    src, out = sys.argv[1], sys.argv[2]; only = [a for a in sys.argv[3:] if a[0] != '-']; look = '-preview' in sys.argv; os.makedirs(out, exist_ok=True)
    # SEEN: levels of the leaf pictures that the game shows near by, at normal height and far away
    old = pickle.load(open(src + '/trees_old.pkl', 'rb')); pics = pickle.load(open(src + '/trees_tex.pkl', 'rb')); levels = [coverage_levels(*make_layer(k, 7 + i)) for i, k in enumerate(LAYERS)]; sheets = [torch.stack([q[l][0] for q in levels]) for l in range(6)]; del levels; [q[..., :3].mul_(0.7) for q in sheets]; sheet = sheets[0]; SEEN = (2, 3, 4); done = set(); rows = []
    if not look: save_layers(out)
    for name in only or old:
        t = old[name]; r = rule(name, t); key = t['modelname'].lower() + '@' + t['tex']
        if r is None or key in done or t['tex'] not in pics: continue
        if '-missing' in sys.argv and os.path.exists(f'{out}/{key}.tre'): done.add(key); continue
        done.add(key); T = time.time(); o = measure(t, pics); H = o['H']; ext = max(o['P'][..., :2].abs().max().item(), H / 2) * 1.08; n = 256; cov = lambda im: im.float().mean().item()
        # Counted within the outline of the old crown: a new crown that reaches further would otherwise be thinner with the same number of leaves
        view = [(y, 0.0) for y in (0.0, 0.8, 1.6, 2.4)] + [(y, 0.65) for y in (0.6, 2.2)]; was_ = [render(o['P'], o['N'], o['U'], None, None, None, None, None, n, ext, o['z0'], H, y, p, old=(o['tex'], o['X']), fine=3)[0].float() for y, p in view]
        inside = [blur(x, 0.03 * n) for x in was_]; inside = [(x > 0.45 * torch.quantile(x[x > 0.05], 0.8)).float() for x in inside]; within = lambda ims: float(np.mean([((im.float() * k).sum() / k.sum().clamp(min=1)).item() for im, k in zip(ims, inside)])); was = within(was_); dense = r.get('dense', 1.12 if r['kind'] in ('broad', 'cone') and not r.get('bare') else 1.0); goal = min(was * dense, 0.93); colors = tints(o, r)
        scales, now, lods = [1.0] * 3, [0.0] * 3, [None] * 3
        for lod in range(3):  # the crown has to be as dense as the old one, no more: units behind it stay visible
            for _ in range(8):
                lods[lod] = build(name, o, r, scales, only=lod)[lod]; m = tensors(*lods[lod]); now[lod] = within([render(*m, None, sheets[SEEN[lod]], colors, n, ext, o['z0'], H, y, p, fine=3)[0] for y, p in view])
                if abs(now[lod] / goal - 1) < 0.03 or _ == 7: break
                scales[lod] = float(np.clip(scales[lod] * (goal / now[lod]) ** 1.2, 0.25, 2.5))
            if lod == 0: scales[1:] = [scales[0]] * 2
        m = tensors(*lods[1])
        # the same share of snow, then the same colour in the same light
        pics_ = lambda new, sn: [render(*m, None, sheets[SEEN[1]], colors, n, ext, o['z0'], H, y, 0.65, 900000, snow=sn) if new else render(o['P'], o['N'], o['U'], None, None, None, None, None, n, ext, o['z0'], H, y, 0.65, 900000, old=(o['tex'], o['X'])) for y in (0.3, 1.9, 3.5, 5.0)]
        rows_ = int((1 - (trunk_line(o)[3] - o['z0']) * math.cos(0.65) / (2 * ext)) * n) if r['kind'] == 'palm' else n  # only the crown of a palm
        mean = lambda ims: sum(x[1][:rows_][x[0][:rows_]].sum(0) for x in ims) / sum(x[0][:rows_].sum() for x in ims); a = pics_(False, 0); snow = 0.0; white = lambda c: (c.min() / c.max()).item()
        if r.get('snow'):
            lo, hi = 0.0, 1.0  # as bright and as white as the old one
            grey = lambda c: white(c) + lum(c[None]).item()
            for _ in range(7): snow = (lo + hi) / 2; lo, hi = (snow, hi) if grey(mean(pics_(True, snow))) < grey(mean(a)) else (lo, snow)
            r = dict(r, snow=max(snow, 0.05)); snow = r['snow']
        k = torch.ones(3, device=D)
        for _ in range(2): q = (mean(a) / mean(pics_(True, snow))).clamp(0.4, 2.0); q = q if not snow else q.mean().clamp(0.7, 1.25).expand(3); k = k * q; colors[:2] = (colors[:2] * q).clamp(0, 1)
        if r['kind'] in ('broad', 'willow'): colors[0] = colors[0] * 0.94; colors[1] = (colors[1] * 1.12).clamp(0, 1)  # the single leaves are smaller than the painted ones, without that the crown looks like one even mass
        colors[:2] = (colors[:2] * r.get('gain', 1.0)).clamp(0, 1)  # bright autumn leaves would be lost in front of a ground of the same colour
        colors[2] = (colors[2] / (0.62 if r['kind'] == 'none' else sheet[L_[r['bark']], ..., :3].mean() / 0.7)).clamp(0, 1)
        print('%-20s %-24s cover old %.3f new %s size %s snow %.2f tint %s triangles %s %.1f s %d MB' % (name, key, was, [round(float(x), 3) for x in now], [round(x, 2) for x in scales], snow, [round(x, 2) for x in k.tolist()], [len(i) // 3 for _, i in lods], time.time() - T, tidy()), flush=True)
        if look:
            N_ = 340; bg = torch.tensor([0.42, 0.44, 0.40], device=D); pic = lambda im: im[1] * im[0][..., None] + bg * (1 - im[0][..., None]); row = [pic(render(o['P'], o['N'], o['U'], None, None, None, None, None, N_, ext, o['z0'] - 0.1 * H, H, 0.6, 0.62, old=(o['tex'], o['X']), fine=3))]
            for l, (v, i) in enumerate(lods): row.append(pic(render(*tensors(v, i), None, sheets[SEEN[l]], colors, N_, ext, o['z0'] - 0.1 * H, H, 0.6, 0.62, snow=r.get('snow', 0.0), fine=3)))
            rows.append(torch.cat(row, 1))
        else: write(f'{out}/{key}.tre', lods, colors, r, o)
    if look:
        a = torch.cat(rows, 0) if len(rows) < 6 else torch.cat([torch.cat(rows[:(len(rows) + 1) // 2], 0), torch.cat(rows[(len(rows) + 1) // 2:] + ([torch.zeros_like(rows[0])] if len(rows) % 2 else []), 0)], 1)
        from PIL import Image; Image.fromarray((a * 255).clamp(0, 255).byte().cpu().numpy()).save(out + '/trees.jpg', quality=92)
