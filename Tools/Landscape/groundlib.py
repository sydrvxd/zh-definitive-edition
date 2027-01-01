"""Definitive Edition: building blocks for the materials of the ground (used by ground.py). Everything is a torch tensor on the graphics card.

Pictures are N x N, row 0 is the north, they repeat without a border. Heights are in units of the game (a soldier is about 10 units high),
u is the number of points per unit."""
import math, os, struct
import numpy as np, torch
import torch.nn.functional as tf

D = os.environ.get('DEVICE') or ('cuda' if torch.cuda.is_available() else 'cpu')
if D == 'cuda': torch.cuda.set_per_process_memory_fraction(0.25)  # games run on the same card


def tidy():
    """gives the memory of the graphics card back between two pictures, returns the most that was in use in MB"""
    if D != 'cuda': return 0
    most = torch.cuda.max_memory_reserved() >> 20; torch.cuda.empty_cache(); torch.cuda.reset_peak_memory_stats(); return most

LUM = torch.tensor([0.30, 0.59, 0.11], device=D)


def gen(seed):
    return torch.Generator(device=D).manual_seed(seed)


def lum(c):
    return (c * LUM).sum(-1)


def freq(N):
    f = torch.fft.fftfreq(N, device=D) * N
    return torch.meshgrid(f, f, indexing='ij')  # fy, fx in waves per picture


def blur(x, sigma):
    """gauss without a border, sigma in points"""
    if sigma <= 0: return x
    ch = x.dim() == 3
    y = x.permute(2, 0, 1) if ch else x
    N = y.shape[-1]; fy, fx = freq(N)
    k = torch.exp(-2 * (math.pi * sigma / N) ** 2 * (fx * fx + fy * fy))
    y = torch.fft.ifft2(torch.fft.fft2(y) * k).real
    return y.permute(1, 2, 0) if ch else y


def resize(x, N):
    """bicubic, repeats"""
    ch = x.dim() == 3
    y = (x.permute(2, 0, 1) if ch else x[None])[None]
    if y.shape[-1] != N:
        if N < y.shape[-1] and y.shape[-1] % N == 0:
            y = tf.avg_pool2d(y, y.shape[-1] // N)
        else:
            p = 4; M = y.shape[-1]; s = N / M
            y = tf.pad(y, (p, p, p, p), mode='circular')
            c = (torch.arange(N, device=D) + 0.5) / s + p
            g = c / (M + 2 * p) * 2 - 1
            gy, gx = torch.meshgrid(g, g, indexing='ij')
            y = tf.grid_sample(y, torch.stack([gx, gy], -1)[None], mode='bicubic', align_corners=False)
    return y[0].permute(1, 2, 0) if ch else y[0, 0]


def noise(N, waves, seed, octaves=1, gain=0.5, stretch=(1.0, 1.0)):
    """soft noise with about 'waves' waves across the picture, average 0, deviation 1. stretch: factor for the waves in x and y"""
    r = torch.randn(N, N, device=D, generator=gen(seed)); fy, fx = freq(N)
    q = torch.sqrt((fx / stretch[0]) ** 2 + (fy / stretch[1]) ** 2)
    k = sum(gain ** o / (waves * 2 ** o) * torch.exp(-0.5 * ((q / (waves * 2 ** o) - 1) / 0.45) ** 2) for o in range(octaves))
    k[0, 0] = 0
    x = torch.fft.ifft2(torch.fft.fft2(r) * k).real
    return (x - x.mean()) / x.std()


def smooth(a, b, x):
    t = ((x - a) / (b - a)).clamp(0, 1)
    return t * t * (3 - 2 * t)


def otsu(x):
    """threshold that divides the values into two groups best"""
    lo, hi = torch.quantile(x.flatten()[::7], torch.tensor([0.005, 0.995], device=D))
    h = torch.histc(x.clamp(lo, hi), 256, lo.item(), hi.item()); c = torch.linspace(lo.item(), hi.item(), 256, device=D)
    w = h.cumsum(0); m = (h * c).cumsum(0); W, M = w[-1], m[-1]
    v = (M * w / W - m) ** 2 / (w * (W - w)).clamp(min=1)
    return c[v[:-1].argmax()].item()


def slopes(h, u):
    """how far the normal leans to the east and to the north"""
    dx = (torch.roll(h, -1, 1) - torch.roll(h, 1, 1)) * (0.5 * u)
    dy = (torch.roll(h, -1, 0) - torch.roll(h, 1, 0)) * (0.5 * u)
    return torch.stack([-dx, dy], -1)


def from_paint(Y, u, light=(-1.0, -1.0), widest=9.0, finest=0.0):
    """Relief out of painted light: bright flanks look towards the light (picture coordinates, y down), dark ones away from it."""
    N = Y.shape[0]; fy, fx = freq(N); n = math.hypot(*light); d = (-light[0] / n, -light[1] / n)
    along = fx * d[0] + fy * d[1]; q = torch.sqrt(fx * fx + fy * fy).clamp(min=1e-6)
    period = N / u; low = period / widest
    k = -1j * along / (along ** 2 + (0.8 * q) ** 2 + 1e-6) * (1 - torch.exp(-(q / low) ** 2))
    if finest > 0: k = k * torch.exp(-(q * finest / period) ** 2)
    h = torch.fft.ifft2(torch.fft.fft2(Y - Y.mean()) * k).real
    return h * period / (2 * math.pi)


def distance(mask, steps):
    """distance to the edge inside of the mask, in points, at most steps"""
    d = torch.zeros_like(mask); m = mask[None, None]
    for i in range(steps):
        m = -tf.max_pool2d(tf.pad(-m, (1, 1, 1, 1), mode='circular'), 3 if i % 2 else (3, 3), 1) if i % 3 else \
            torch.minimum(-tf.max_pool2d(tf.pad(-m, (1, 1, 0, 0), mode='circular'), (1, 3), 1), -tf.max_pool2d(tf.pad(-m, (0, 0, 1, 1), mode='circular'), (3, 1), 1))
        d += m[0, 0]
    return d


class Canvas:
    """Highest wins: every point keeps the height and the number of the thing that lies on top."""

    def __init__(self, N):
        self.N = N; self.key = torch.full((N * N,), -1, dtype=torch.int64, device=D)

    def put(self, x, y, z, ident):  # points (float), height 0 .. 8 units
        ix = torch.remainder(torch.floor(x).long(), self.N); iy = torch.remainder(torch.floor(y).long(), self.N)
        key = ((z.clamp(0, 15.9) * 65536).long() << 40) | ident.long()
        self.key.scatter_reduce_(0, (iy * self.N + ix).flatten(), key.flatten(), 'amax')

    def read(self):
        k = self.key.view(self.N, self.N); hit = k >= 0
        return hit, (k >> 40).float() / 65536, k & ((1 << 40) - 1)


def blades(N, u, seed, mask, density=10.0, length=(1.2, 2.6), width=(0.10, 0.2), height=(0.6, 1.4), lean=None, tufts=0.0, base=None, crook=0.5):
    """Blades of grass seen from above. mask 0..1: how many of them grow at a place. lean: main direction in picture coordinates, or None.
    Returns hit, height, number of the blade, place along it (0 root .. 1 tip), slope of the blade, roots (y, x) and random numbers."""
    g = gen(seed); n = int(density * (N / u) ** 2)
    x = torch.rand(n, device=D, generator=g) * N; y = torch.rand(n, device=D, generator=g) * N
    if tufts > 0:  # they stand together
        m = max(int(n / 14), 1); cx = torch.rand(m, device=D, generator=g) * N; cy = torch.rand(m, device=D, generator=g) * N
        w = torch.randint(m, (n,), device=D, generator=g); s = torch.randn(2, n, device=D, generator=g) * (0.45 * u)
        pick = torch.rand(n, device=D, generator=g) < tufts
        x = torch.where(pick, cx[w] + s[0], x); y = torch.where(pick, cy[w] + s[1], y); out = torch.atan2(s[1], s[0])
    keep = torch.rand(n, device=D, generator=g) < mask[y.long() % N, x.long() % N]
    x, y = x[keep], y[keep]; n = len(x); r = torch.rand(8, n, device=D, generator=g)
    a = r[0] * 2 * math.pi
    if tufts > 0: a = torch.where(pick[keep], out[keep] + (r[0] - 0.5) * 1.6, a)
    vx, vy = torch.cos(a), torch.sin(a)
    if lean is not None:
        vx, vy = vx + lean[0], vy + lean[1]; q = torch.sqrt(vx * vx + vy * vy).clamp(min=1e-3); vx, vy = vx / q, vy / q
    L = (length[0] + (length[1] - length[0]) * r[1]) * u; W = (width[0] + (width[1] - width[0]) * r[2]) * u * 0.5
    H = height[0] + (height[1] - height[0]) * r[3]; bend = (r[4] - 0.5) * 2 * crook; droop = 0.5 + 0.9 * r[5]
    ground = base[y.long() % N, x.long() % N] if base is not None else torch.zeros(n, device=D)
    c = Canvas(N); T = int(length[1] * u * 1.25) + 2; S = int(width[1] * u * 1.5) + 2; step = max(1, 24_000_000 // (T * S))
    t = (torch.arange(T, device=D) + 0.5) / T; s = (torch.arange(S, device=D) + 0.5) / S * 2 - 1
    t_, s_ = t[None, :, None], s[None, None, :]
    for i in range(0, n, step):
        j = slice(i, i + step); e = lambda v: v[j][:, None, None]
        lx, ly = e(vx), e(vy); b = e(bend) * t_ * t_ * 0.5
        w = e(W) * torch.sqrt((1 - t_ ** 2).clamp(min=0)) * s_
        px = e(x) + (lx * t_ - ly * b) * e(L) - ly * w; py = e(y) + (ly * t_ + lx * b) * e(L) + lx * w
        z = e(ground) + e(H) * (1.9 * t_ - e(droop) * t_ * t_) + 0.05 - 0.04 * s_ * s_
        ident = (torch.arange(i, min(i + step, n), device=D)[:, None, None] * 256 + (t_ * 15.99).long() * 16 + ((s_ * 0.5 + 0.5) * 15.99).long()).expand_as(px)
        c.put(px, py, z.expand_as(px), ident)
    hit, h, k = c.read(); b = (k >> 8).clamp(max=n - 1); at = ((k >> 4) & 15).float() / 15; side = (k & 15).float() / 7.5 - 1
    rise = H[b] * (1.9 - 2 * droop[b] * at) / (L[b] / u)  # steepness along the blade
    dx, dy = vx[b], vy[b]; roll = side * 0.55 + (r[6][b] - 0.5) * 0.9
    lx = -dx * rise - dy * roll; ly = -dy * rise + dx * roll  # leaning in picture coordinates
    q = torch.sqrt(lx * lx + ly * ly); k = torch.tanh(q / 1.3) * 1.3 / q.clamp(min=1e-4)
    slope = torch.stack([lx * k, -ly * k], -1)
    return dict(hit=hit, h=h, b=b, at=at, slope=slope, y=y.long() % N, x=x.long() % N, r=r)


def leaves(N, u, seed, mask, density=6.0, size=(0.3, 0.7), height=(0.2, 0.9)):
    """Small round leaves: moss, clover, heath"""
    g = gen(seed); n = int(density * (N / u) ** 2)
    x = torch.rand(n, device=D, generator=g) * N; y = torch.rand(n, device=D, generator=g) * N
    keep = torch.rand(n, device=D, generator=g) < mask[y.long() % N, x.long() % N]; x, y = x[keep], y[keep]; n = len(x)
    r = torch.rand(8, n, device=D, generator=g); a = r[0] * 2 * math.pi; R = (size[0] + (size[1] - size[0]) * r[1]) * u; H = height[0] + (height[1] - height[0]) * r[2]
    tx, ty = (r[3] - 0.5) * 1.8, (r[4] - 0.5) * 1.8; c = Canvas(N); S = int(size[1] * u * 2.6) + 2
    s = (torch.arange(S, device=D) + 0.5) / S * 2 - 1; sy, sx = torch.meshgrid(s, s, indexing='ij'); step = max(1, 24_000_000 // (S * S))
    for i in range(0, n, step):
        j = slice(i, i + step); e = lambda v: v[j][:, None, None]
        ca, sa = torch.cos(e(a)), torch.sin(e(a)); wide = 0.55 + 0.4 * e(r[5]); px = (sx * ca - sy * wide * sa) * e(R); py = (sx * sa + sy * wide * ca) * e(R)
        inside = ((sx * sx + sy * sy) < 1).expand_as(px)
        z = e(H) + (px * e(tx) + py * e(ty)) / u * 0.7 - 0.05 * (sx * sx + sy * sy)
        c.put((px + e(x))[inside], (py + e(y))[inside], z[inside], torch.arange(i, min(i + step, n), device=D)[:, None, None].expand_as(px)[inside])
    hit, h, b = c.read(); b = b.clamp(max=max(n - 1, 0))
    return dict(hit=hit, h=h, b=b, at=torch.full_like(h, 0.6), slope=torch.stack([-tx[b] * 0.7, ty[b] * 0.7], -1), y=y.long() % N, x=x.long() % N, r=r)


def stones(N, u, seed, count, radius=(0.3, 1.0), flat=(0.45, 0.8), power=2.2, mask=None, at=None, sink=0.25, round_=0.35, base=None):
    """Broken stones: convex bodies out of random planes. Returns the height above the ground (0: no stone), the number of the stone, roots."""
    g = gen(seed)
    if at is None:
        x = torch.rand(count, device=D, generator=g) * N; y = torch.rand(count, device=D, generator=g) * N
        R = radius[0] * (radius[1] / radius[0]) ** (torch.rand(count, device=D, generator=g) ** power)
        if mask is not None:
            k = torch.rand(count, device=D, generator=g) < mask[y.long() % N, x.long() % N]; x, y, R = x[k], y[k], R[k]
    else: x, y, R = at
    n = len(x); o = torch.argsort(R); x, y, R = x[o], y[o], R[o]; r = torch.rand(6, n, device=D, generator=g); c = Canvas(N)
    K = 9; ang = torch.rand(n, K, device=D, generator=g) * 0.5 + torch.arange(K, device=D) / K; ang = (ang + r[0][:, None]) * 2 * math.pi
    up = torch.rand(n, K, device=D, generator=g) * 0.9 + 0.1; off = 0.62 + 0.38 * torch.rand(n, K, device=D, generator=g)
    F = flat[0] + (flat[1] - flat[0]) * r[1]; wide = 0.65 + 0.35 * r[2]; turn = r[3] * math.pi
    i = 0
    while i < n:
        S = 8
        m = min(n, i + 4096)
        S = int(R[m - 1].item() * u * 2.4) + 4; step = max(1, min(m - i, 60_000_000 // (S * S * K)))
        j = slice(i, i + step); e = lambda v: v[j][:, None, None]
        s = (torch.arange(S, device=D) + 0.5) / S * 2.4 - 1.2; sy, sx = torch.meshgrid(s, s, indexing='ij')
        ct, st = torch.cos(e(turn)), torch.sin(e(turn)); qx, qy = (sx * ct + sy * st), (-sx * st + sy * ct) / e(wide)
        z = torch.full((len(R[j]), S, S), 9.0, device=D)
        for k in range(K):
            c_, s_ = torch.cos(ang[j, k])[:, None, None], torch.sin(ang[j, k])[:, None, None]; tilt = up[j, k][:, None, None]
            z = torch.minimum(z, (off[j, k][:, None, None] - qx * c_ - qy * s_) / tilt)
        tx, ty = (e(r[4]) - 0.5) * 0.7, (e(r[5]) - 0.5) * 0.7
        z = torch.minimum(z, 0.8 + qx * tx + qy * ty)
        dome = torch.sqrt((1 - qx * qx - qy * qy).clamp(min=0)); z = z.clamp(min=-1) * (1 - round_) + dome * round_
        z = (z - sink) / (1 - sink); inside = (z > 0.02)
        zz = z * e(R) * e(F); px = sx * e(R) * u + e(x); py = sy * e(R) * u + e(y)
        c.put(px[inside], py[inside], zz[inside], torch.arange(i, i + len(R[j]), device=D)[:, None, None].expand_as(z)[inside])
        i += len(R[j])
    hit, h, b = c.read()
    if at is None or True:  # small holes between the points of big stones
        up_ = tf.max_pool2d(tf.pad(h[None, None], (1, 1, 1, 1), mode='circular'), 3, 1)[0, 0]
        count_ = tf.avg_pool2d(tf.pad(hit[None, None].float(), (1, 1, 1, 1), mode='circular'), 3, 1)[0, 0]
        hole = ~hit & (count_ > 0.6); h = torch.where(hole, up_, torch.where(hit, h, torch.zeros_like(h)))
        b = torch.where(hole, torch.roll(b, 1, 1), b); hit = hit | hole
    return dict(hit=hit, h=h, b=b.clamp(min=0, max=max(n - 1, 0)), y=y.long() % N, x=x.long() % N, R=R, r=r)


def cells(N, waves, seed, jitter=0.9, warp=0.0):
    """distance to the nearest and the second nearest of irregular points (in cells), and the number of the nearest: plates, cracks, paving"""
    g = gen(seed); w = int(waves); p = (torch.rand(w, w, 2, device=D, generator=g) - 0.5) * jitter + 0.5
    c = (torch.arange(N, device=D) + 0.5) / N * w; y, x = torch.meshgrid(c, c, indexing='ij')
    if warp > 0: x = x + noise(N, waves * 1.7, seed + 1, 3) * warp; y = y + noise(N, waves * 1.7, seed + 2, 3) * warp
    ix, iy = torch.floor(x).long(), torch.floor(y).long(); best = torch.full((N, N), 99.0, device=D); second = best.clone(); who = torch.zeros((N, N), dtype=torch.long, device=D)
    for oy in range(-2, 3):
        for ox in range(-2, 3):
            jx, jy = (ix + ox) % w, (iy + oy) % w; q = p[jy, jx]
            d = torch.sqrt((ix + ox + q[..., 0] - x) ** 2 + (iy + oy + q[..., 1] - y) ** 2); near = d < best
            second = torch.where(near, best, torch.minimum(second, d)); who = torch.where(near, jy * w + jx, who); best = torch.where(near, d, best)
    return best, second, who


def fracture(N, period, seed, sizes=(13, 5.5, 2.3, 0.9), wide=1.5, tilt=0.55, step=0.30, warp=0.22, gain=0.85):
    """Broken rock: irregular plates of several sizes, every one a plane with its own tilt, with ledges between them. sizes in units, wide: plates
    are longer in the x direction. Average 0; heights in units."""
    total = torch.zeros(N, N, device=D); c = (torch.arange(N, device=D) + 0.5) / N; yy, xx = torch.meshgrid(c, c, indexing='ij')
    for o, size in enumerate(sizes):
        g = gen(seed + 31 * o); wx, wy = max(2, round(period / size / math.sqrt(wide))), max(2, round(period / size * math.sqrt(wide)))
        p = (torch.rand(wy, wx, 2, device=D, generator=g) - 0.5) * 0.9 + 0.5; r = torch.rand(wy, wx, 3, device=D, generator=g) - 0.5
        x = xx * wx + noise(N, wx * 1.6, seed + 31 * o + 1, 4, 0.6) * warp; y = yy * wy + noise(N, wy * 1.6, seed + 31 * o + 2, 4, 0.6) * warp
        ix, iy = torch.floor(x).long(), torch.floor(y).long(); best = torch.full((N, N), 99.0, device=D); z = torch.zeros_like(best)
        for oy in range(-1, 2):
            for ox in range(-1, 2):
                jx, jy = (ix + ox) % wx, (iy + oy) % wy; q = p[jy, jx]; dx, dy = ix + ox + q[..., 0] - x, iy + oy + q[..., 1] - y; d = dx * dx + dy * dy; k = d < best
                t = r[jy, jx]; z = torch.where(k, -(t[..., 0] * dx + t[..., 1] * dy) * 2 * tilt + t[..., 2] * 2 * step, z); best = torch.where(k, d, best)
        total += z * size ** gain
    return total - total.mean()


# ---------------------------------------------------------------- light, for the preview and to keep the brightness of the original

SUNS = ((0.81, -0.38, 0.45), (-0.7, -0.5, 0.5), (0.3, 0.8, 0.55))


def skylight(n, s):
    """the sky is a little brighter on the side of the sun"""
    d = torch.stack([s[0] * 0.6, s[1] * 0.6, torch.ones_like(s[0])]); d = d / d.norm()
    return 0.6 + 0.4 * (n * d).sum(-1).clamp(min=0), 0.6 + 0.4 * d[2]


def shade(color, h01, slope, depth, u, sun=(0.81, -0.38, 0.45), sun_color=1.0, ambient=0.21, relief=1.0, steps=5, cast=False):
    """the same as reliefLight() and the shadows in the relief in D3D11Landscape.cpp; steps=0: without shadows, cast: in the shadow of a building"""
    s = torch.tensor(sun, device=D); s = s / s.norm(); n = torch.cat([slope * relief, torch.ones_like(slope[..., :1])], -1); n = n / n.norm(dim=-1, keepdim=True)
    open_ = 1 + (0.78 + 0.27 * smooth(0.0, 0.7, h01) - 1) * min(1.0, depth * 1.2); plain = ambient + sun_color * s[2]
    a, b = skylight(n, s); sky = open_ * a / b; total = ambient * sky + sun_color * (n * s).sum(-1).clamp(min=0) * (0.5 + 0.5 * open_)
    lit = min(plain, 1.0) * (total / plain).clamp(max=1.6); dark = torch.minimum(min(plain, 1.0) * 0.62 * sky, lit)
    way = (s[0] / s[2] * depth * u, -s[1] / s[2] * depth * u); N = h01.shape[0]; cover = torch.zeros_like(h01)
    for i in range(1, steps + 1):
        rise = i * 0.13; there = torch.roll(h01, (-int(round((way[1] * rise).item())), -int(round((way[0] * rise).item()))), (0, 1))
        cover = torch.maximum(cover, (there - h01 - rise) * 9)
    v = 1 - cover.clamp(0, 1) * (h01 < 0.8)
    if cast: v = v * 0
    return color * (dark + (lit - dark) * v)[..., None], plain


# ---------------------------------------------------------------- pictures for the graphics card

W4 = torch.tensor([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64], device=D)


def _blocks(im):
    h, w, c = im.shape; H, W = (h + 3) // 4 * 4, (w + 3) // 4 * 4
    if (H, W) != (h, w): im = im[torch.arange(H, device=D).clamp(max=h - 1)][:, torch.arange(W, device=D).clamp(max=w - 1)]
    return im.reshape(H // 4, 4, W // 4, 4, c).permute(0, 2, 1, 3, 4).reshape(-1, 16, c)


def _ends(e):  # 7 bits and one shared bit for every end
    best = None
    for p in (0, 1):
        q = ((e - p) / 2).round().clamp(0, 127); v = q * 2 + p; err = ((v - e) ** 2).sum(-1, keepdim=True)
        if best is None: best = (err, q, torch.full_like(err, p))
        else:
            k = err < best[0]; best = (torch.where(k, err, best[0]), torch.where(k, q, best[1]), torch.where(k, torch.full_like(err, p), best[2]))
    return best[1].long(), best[2].long()[..., 0]


def bc7(im, weight=(1.0, 1.0, 1.0, 1.0)):
    """BC7, mode 6. im: h, w, 4 with 0 .. 1"""
    b = _blocks(im.clamp(0, 1) * 255); wt = torch.tensor(weight, device=D); out = []
    for i in range(0, len(b), 1 << 17):
        x = b[i:i + (1 << 17)]; q = x * wt; m = q.mean(1, keepdim=True); z = q - m; cov = z.transpose(1, 2) @ z
        v = cov.sum(2, keepdim=True) + 1e-3
        v = torch.gather(cov, 2, cov.diagonal(dim1=1, dim2=2).argmax(1)[:, None, None].expand(-1, 4, 1)) + 1e-4
        for _ in range(8): v = cov @ v; v = v / v.norm(dim=1, keepdim=True).clamp(min=1e-9)
        t = (z @ v)[..., 0]; lo, hi = t.min(1, keepdim=True)[0], t.max(1, keepdim=True)[0]
        e0 = (m[:, 0] + lo * v[..., 0]) / wt; e1 = (m[:, 0] + hi * v[..., 0]) / wt
        for k in range(3):
            q0, p0 = _ends(e0.clamp(0, 255)); q1, p1 = _ends(e1.clamp(0, 255)); a, c = (q0 * 2 + p0[:, None]).float(), (q1 * 2 + p1[:, None]).float()
            d = (c - a) * wt; s = (((x - a[:, None]) * wt * d[:, None]).sum(-1) / (d * d).sum(-1, keepdim=True).clamp(min=1e-6)).clamp(0, 1)
            idx = (s[..., None] * 64 - W4).abs().argmin(-1)
            if k == 2: break
            f = W4[idx].float() / 64; g = 1 - f; aa, bb, ab = (g * g).sum(1), (f * f).sum(1), (f * g).sum(1); det = (aa * bb - ab * ab); ok = det > 1e-3
            ax, bx = (g[..., None] * x).sum(1), (f[..., None] * x).sum(1); dd = det.clamp(min=1e-3)[:, None]
            e0 = torch.where(ok[:, None], (ax * bb[:, None] - bx * ab[:, None]) / dd, e0); e1 = torch.where(ok[:, None], (bx * aa[:, None] - ax * ab[:, None]) / dd, e1)
        flip = idx[:, 0] >= 8; idx = torch.where(flip[:, None], 15 - idx, idx)
        A, B = torch.where(flip[:, None], q1, q0), torch.where(flip[:, None], q0, q1); P, Q = torch.where(flip, p1, p0), torch.where(flip, p0, p1)
        lo64 = torch.full((len(x),), 1 << 6, dtype=torch.int64, device=D); at = 7
        for ch in range(4): lo64 |= A[:, ch] << at; at += 7; lo64 |= B[:, ch] << at; at += 7
        lo64 |= P << 63; hi64 = Q | (idx[:, 0] << 1); at = 4
        for k in range(1, 16): hi64 |= idx[:, k] << at; at += 4
        out.append(torch.stack([lo64, hi64], 1).cpu().numpy())
    return np.concatenate(out).astype('<i8').tobytes()


def _bc4(x):  # blocks, 16 values 0 .. 255 -> int64
    hi = x.max(1, keepdim=True)[0].round(); lo = x.min(1, keepdim=True)[0].round(); same = hi == lo
    s = (hi - x) / (hi - lo).clamp(min=1); k = (s * 7).round().long(); code = torch.where(k == 0, 0, torch.where(k == 7, 1, k + 1)); code = torch.where(same, 0, code)
    r = hi[:, 0].long() | (lo[:, 0].long() << 8)
    for i in range(16): r |= code[:, i] << (16 + 3 * i)
    return r


def bc5(n):
    """h, w, 2 with -1 .. 1"""
    b = _blocks((n * 0.5 + 0.5).clamp(0, 1) * 255)
    return torch.stack([_bc4(b[..., 0]), _bc4(b[..., 1])], 1).cpu().numpy().astype('<i8').tobytes()


def dds(name, size, levels, fmt, data):
    head = struct.pack('<4s7I44x', b'DDS ', 124, 0xA1007, size, size, ((size + 3) // 4) ** 2 * 16, 0, levels)
    head += struct.pack('<2I4s5I', 32, 4, b'DX10', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x401008, 0, 0, 0, 0) + struct.pack('<5I', fmt, 3, 0, 1, 0)
    assert len(head) == 148, len(head)
    open(name, 'wb').write(head + data)


def half(x):
    ch = x.dim() == 3; y = (x.permute(2, 0, 1) if ch else x[None])[None]; y = tf.avg_pool2d(y, 2)
    return y[0].permute(1, 2, 0) if ch else y[0, 0]


def seen(color, h01, slope, depth, u, steps=0):
    """average brightness in full light, in several directions of the sun"""
    total = 0
    for sun in SUNS: c, plain = shade(color, h01, slope, depth, u, sun, steps=steps); total = total + lum(c).mean() / min(float(plain), 1.0) / len(SUNS)
    return total


def save_material(name, color, h01, slope, depth, u, size=1024):
    """name.dds (colour, height) and name_rel.dds (normals) with all levels. From far away the relief is averaged and takes away less light than
    near by: every level gets the brightness of the first one. Without the shadows in the relief, they only exist near by."""
    target = seen(color, h01, slope, depth, u)
    c = torch.cat([color.clamp(0, 1), h01.clamp(0, 1)[..., None]], -1); s = slope
    while c.shape[0] > size: c, s = half(c), half(s)
    a, b, n = b'', b'', 0; q = c
    while True:
        k = target / seen(q[..., :3], q[..., 3], s, depth, u * q.shape[0] / color.shape[0]).clamp(min=1e-4)
        a += bc7(torch.cat([q[..., :3] * k.clamp(0.7, 1.4), q[..., 3:]], -1), (1.0, 1.2, 0.8, 0.7)); z = torch.sqrt((s * s).sum(-1, keepdim=True) + 1); b += bc5(s / z); n += 1
        if q.shape[0] == 1: break
        q, s = half(q), half(s)
    dds(name + '.dds', size, n, 98, a); dds(name + '_rel.dds', size, n, 83, b)


def decode_check(im):  # error of the encoder, for tests
    data = np.frombuffer(bc7(im), '<i8').reshape(-1, 2); lo, hi = torch.tensor(data[:, 0].copy(), device=D), torch.tensor(data[:, 1].copy(), device=D)
    A = torch.stack([(lo >> (7 + 14 * c)) & 127 for c in range(4)], 1); B = torch.stack([(lo >> (14 + 14 * c)) & 127 for c in range(4)], 1)
    P, Q = (lo >> 63) & 1, hi & 1; A, B = A * 2 + P[:, None], B * 2 + Q[:, None]
    idx = torch.stack([(hi >> 1) & 7] + [(hi >> (4 * k)) & 15 for k in range(1, 16)], 1); w = W4[idx][..., None]
    v = ((64 - w) * A[:, None] + w * B[:, None] + 32) >> 6
    return (v.float() - _blocks(im.clamp(0, 1) * 255)).pow(2).mean((0, 1)).sqrt()


# ---------------------------------------------------------------- materials made from what they are, without the brush of the old picture

def unpainted(Y, Yl, u, light, keep, finest=0.30):
    """Factor for the brightness of every point. Only what the old picture really shows (it has 3.2 points per unit) counts, finer things came from enlarging it.
    What can be explained as painted light on a relief is left out, the relief itself gets its light in the game."""
    t = torch.log(blur(Y, finest * u).clamp(min=0.02) / Yl.clamp(min=0.02)); p = from_paint(torch.log(Y), u, light, 9.0, finest); n = math.hypot(*light)
    s = -((torch.roll(p, -1, 1) - torch.roll(p, 1, 1)) * light[0] + (torch.roll(p, -1, 0) - torch.roll(p, 1, 0)) * light[1]) / n
    a = (blur(t * s, 3 * u) / blur(s * s, 3 * u).clamp(min=1e-9)).clamp(min=0); rest = t - a * s
    return torch.exp((keep * (rest - blur(rest, 3 * u))).clamp(-0.35, 0.30))


def tones(N, period, size, seed, warp=0.25, wide=1.0):
    """irregular pieces, each with its own number -1 .. 1, and the distance to the border between them in units"""
    a, b, who = cells(N, max(2, round(period / size)), seed, warp=warp); r = torch.rand(int(who.max()) + 1, device=D, generator=gen(seed + 7)) * 2 - 1
    return r[who], (b - a) * size


def rock_colour(h, slope, period, u, seed, spots=0.35):
    """Factors for the colour of bare rock: blocks and layers are not of the same stone, fresh breaks and worn edges are lighter, dust and dirt lie in the hollows, grains and pores"""
    N = h.shape[0]; one, _ = tones(N, period, 6.5, seed, 0.3); two, _ = tones(N, period, 1.7, seed + 40, 0.35)
    edge = h - blur(h, 0.45 * u); edge = (edge / edge.std()).clamp(-2.2, 2.2); vein = noise(N, period / 5, seed + 80, 4, 0.6, (0.5, 2.0))
    grain = noise(N, period * 3.0, seed + 81, 2, 0.8); worn = smooth(0.4, 2.0, edge); low = smooth(0.3, 2.0, -edge)
    k = 1 + 0.055 * one + 0.045 * two + 0.045 * vein + 0.025 * grain + 0.04 * worn - 0.07 * low
    a, b, who = cells(N, round(period / 0.8), seed + 82); size = torch.rand(int(who.max()) + 1, device=D, generator=gen(seed + 83)) ** 4  # pores and chips
    pore = smooth(0.30 * size[who] + 0.02, 0.0, a) * smooth(-0.3, 1.0, noise(N, period / 7, seed + 84, 2)); k = k * (1 - 0.22 * pore)
    warm = 0.030 * one + 0.025 * vein + 0.03 * low; hue = torch.stack([1 + warm, torch.ones_like(warm), 1 - 1.4 * warm], -1)
    return k, hue, pore


def sand_colour(rough, period, u, seed):
    """Factors for the colour of sand: loose sand is even and a little lighter, where the wind has carried it away coarse grains and crust remain"""
    N = rough.shape[0]; grain = noise(N, period * 3.4, seed + 81, 2, 0.8); drift = noise(N, period / 11, seed + 82, 4, 0.55, (0.6, 1.5))
    dark = (torch.rand(N, N, device=D, generator=gen(seed + 83)) < 0.006 * (u / 12.8) ** -2 * 1.0).float(); dark = blur(dark, 0.055 * u); dark = (dark / dark.max().clamp(min=1e-6) * 1.6).clamp(0, 1)
    return 1 + 0.025 * drift + (0.018 + 0.035 * rough) * grain - 0.30 * dark * (0.15 + 0.85 * rough), drift
