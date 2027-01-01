# Small gas simulation on the graphics card (PyTorch) and the camera that turns it into animated pictures.
# Axes of all fields: [z up, y depth (away from the camera), x right], cell size 1, speeds in cells per time unit.
import math, torch, torch.nn.functional as F
D = 'cuda' if torch.cuda.is_available() else 'cpu'

def noise(n, lo, hi, seed, slope=-1.8, comps=1):
    """Smooth random field, wave lengths between n/hi and n/lo cells, mean 0, deviation 1."""
    g = torch.Generator(D).manual_seed(seed); out = []
    kz, ky, kx = torch.meshgrid(torch.fft.fftfreq(n[0], 1/n[0], device=D), torch.fft.fftfreq(n[1], 1/n[1], device=D)*n[0]/n[1], torch.fft.rfftfreq(n[2], 1/n[2], device=D)*n[0]/n[2], indexing='ij')
    k = torch.sqrt(kx**2+ky**2+kz**2); w = torch.where((k >= lo) & (k <= hi), k.clamp(min=1e-3)**slope, torch.zeros_like(k))
    for _ in range(comps):
        f = torch.fft.irfftn(torch.fft.rfftn(torch.randn(n, device=D, generator=g))*w, s=n); out.append((f-f.mean())/f.std())
    return torch.stack(out) if comps > 1 else out[0]

def grid(n): # coordinates from -1 to 1 along the height, the other axes in the same unit
    return torch.meshgrid(*[(torch.arange(m, device=D)+.5-m/2)/(n[0]/2) for m in n], indexing='ij')

class Fluid:
    def __init__(s, n, seed=1, visc=0.):
        s.n, s.seed, s.t = tuple(n), seed, 0.
        s.v = torch.zeros((3,)+s.n, device=D); s.q = {} # v: x, y, z; q: carried quantities
        kz, ky, kx = torch.meshgrid(torch.fft.fftfreq(n[0], device=D), torch.fft.fftfreq(n[1], device=D), torch.fft.rfftfreq(n[2], device=D), indexing='ij')
        s.k = torch.stack([torch.where(q.abs() >= .4999, torch.zeros_like(q), q*2*math.pi) for q in (kx, ky, kz)]); s.k2 = (s.k**2).sum(0); s.k2[s.k2 < 1e-12] = 1
        s.base = torch.stack(torch.meshgrid(*[torch.arange(m, device=D, dtype=torch.float32) for m in s.n], indexing='ij')[::-1])
        z, y, x = grid(s.n); e = torch.stack([(x.abs()-(n[2]/n[0]-.12)), (y.abs()-(n[1]/n[0]-.12)), (z.abs()-.88)]).amax(0); s.wall = (1-e.clamp(min=0)/.12).clamp(0, 1)
        s.scale = torch.tensor([2/n[2], 2/n[1], 2/n[0]], device=D).view(3, 1, 1, 1)
    def sample(s, q, p): # q: [c, z, y, x], p: positions in cells
        g = ((p+.5)*s.scale-1).permute(1, 2, 3, 0)[None]
        return F.grid_sample(q[None], g, mode='bilinear', padding_mode='border', align_corners=False)[0]
    def advect(s, dt):
        p = s.base-dt*s.sample(s.v, s.base-.5*dt*s.v)
        names = list(s.q); a = torch.cat([s.v]+[s.q[k][None] for k in names])
        f = s.sample(a, p); b = s.sample(f, s.base+dt*s.v); r = f+.5*(a-b) # MacCormack, limited to the cells around the origin
        i = p.floor().clamp(min=0); lo = hi = None
        for c in range(8):
            o = torch.tensor([c & 1, c >> 1 & 1, c >> 2], device=D).view(3, 1, 1, 1); j = i+o
            ix = (j[2].long().clamp(max=s.n[0]-1)*s.n[1]+j[1].long().clamp(max=s.n[1]-1))*s.n[2]+j[0].long().clamp(max=s.n[2]-1)
            w = a.reshape(a.shape[0], -1)[:, ix.reshape(-1)].reshape(a.shape); lo = w if lo is None else torch.minimum(lo, w); hi = w if hi is None else torch.maximum(hi, w)
        r = torch.where((r < lo) | (r > hi), f, r)
        s.v = r[:3]; s.q = {k: r[3+i] for i, k in enumerate(names)}
    def curl(s, v):
        d = lambda q, a: (torch.roll(q, -1, a)-torch.roll(q, 1, a))*.5
        return torch.stack([d(v[2], 1)-d(v[1], 0), d(v[0], 0)-d(v[2], 2), d(v[1], 2)-d(v[0], 1)])
    def confine(s, eps, dt):
        w = s.curl(s.v); m = torch.sqrt((w**2).sum(0)+1e-9); d = lambda q, a: (torch.roll(q, -1, a)-torch.roll(q, 1, a))*.5
        g = torch.stack([d(m, 2), d(m, 1), d(m, 0)]); g = g/torch.sqrt((g**2).sum(0)+1e-6)
        s.v = s.v+dt*eps*torch.cross(g, w, dim=0)
    def project(s, div=None):
        h = torch.fft.rfftn(s.v, dim=(1, 2, 3)); d = (s.k*h).sum(0)
        if div is not None: d = d+1j*torch.fft.rfftn(div)  # wanted divergence: gas that expands
        s.v = torch.fft.irfftn(h-s.k*(d/s.k2), s=s.n, dim=(1, 2, 3))*s.wall
    def step(s, dt, force=None, eps=0., div=None):
        s.advect(dt)
        if force is not None: s.v = s.v+dt*force
        if eps: s.confine(eps, dt)
        s.project(div); s.t += dt
        s.q = {k: (q*s.wall if k != 'keep' else q) for k, q in s.q.items()}

def scatter(tau): # several bounces of the light inside of the cloud, in three steps
    return (torch.exp(-tau)+.55*torch.exp(-.35*tau)+.3*torch.exp(-.1*tau))/1.85

def camera(dens, heat=None, vel=None, sigma=.06, light=.05, soot=1., bright=1.):
    """Looks along +y. Returns [8, z, x]: light that arrives from right, left, top, bottom, front, back; cover; glow, and the mean speed (x, z)."""
    a = 1-torch.exp(-sigma*dens*soot); T = torch.cumprod(torch.cat([torch.ones_like(a[:, :1]), 1-a[:, :-1]], 1), 1); w = T*a; A = w.sum(1)
    cs = lambda d, flip: (torch.flip(torch.cumsum(torch.flip(dens, (d,)), d), (d,)) if flip else torch.cumsum(dens, d))-.5*dens
    L = [(w*scatter(light*cs(d, f))).sum(1)/(A+1e-4) for d, f in ((2, 1), (2, 0), (0, 1), (0, 0), (1, 0), (1, 1))]
    G = (T*heat).sum(1)*bright if heat is not None else torch.zeros_like(A)
    out = torch.stack(L+[A, G]); m = None
    if vel is not None:
        W = w+(T*heat*.05 if heat is not None else 0)+1e-6; m = torch.stack([(W*vel[0]).sum(1)/W.sum(1), (W*vel[2]).sum(1)/W.sum(1)])
    return torch.flip(out, (1,)), (torch.flip(m, (1,)) if m is not None else None) # picture rows from top to bottom
