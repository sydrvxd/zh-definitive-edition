# Makes Data\Effects\Effects.bin: all new effect pictures, fitted to those of the original, and how each one gets drawn.
#   python sheets.py <folder of the original game> <folder with the simulated gas from gas.py> <output folder> [name ...: only a preview of these looks]
# Every picture of the original is measured: how much it covers at which distance from the middle, its colors, its brightness. The new picture gets
# the same values, only its details are new. So each effect stays as large, as dense, as bright and as colored as it was.
import sys, os, math, struct, zlib, time, numpy as np, torch, torch.nn.functional as F
from concurrent.futures import ThreadPoolExecutor
from orig import Originals
import bc7, draw, ground
W, FR, SM = 2048, 256, 512   # width of a slice, of a frame, of the motion picture
LIT, HEAT, LOOP, STRAIGHT = 1, 2, 4, 8
ONCE, NO_MIRROR, PIECE = 1, 2, 4
D = bc7.D

def smooth(a, n): # box blur along the last axis, three times
    for _ in range(3): a = np.convolve(np.pad(a, n, 'edge'), np.ones(2*n+1)/(2*n+1), 'valid')
    return a
def blur(a, s): # gauss for [..., h, w] tensors
    n = int(s*3)+1; k = torch.exp(-torch.arange(-n, n+1, device=a.device, dtype=a.dtype)**2/(2*s*s)); k = k/k.sum(); b = a.reshape(-1, 1, *a.shape[-2:])
    return F.conv2d(F.conv2d(F.pad(b, (n, n, n, n), mode='replicate'), k.view(1, 1, -1, 1)), k.view(1, 1, 1, -1)).reshape(a.shape)
def radius(h, w): y, x = np.mgrid[:h, :w]; return np.hypot((x+.5)/w*2-1, (y+.5)/h*2-1)
LUM = np.array([.3, .59, .11])
def profile(a, bins=64, top=1.42): # average over all directions
    r = np.broadcast_to(radius(*a.shape[-2:]), a.shape).ravel(); i = np.minimum((r/top*bins).astype(int), bins-1); return np.bincount(i, a.ravel(), bins)/np.maximum(np.bincount(i, minlength=bins), 1)

class Book:
    """Collects slices, materials and looks."""
    def __init__(s, orig): s.orig, s.slices, s.mats, s.looks, s.free, s.report = orig, [], [], [], None, []
    def film(s, f, motion=None): # [n, 4, h, w] -> number of the slice
        f = f.float().clamp(0, 1); n, _, h, w = f.shape; c = W//w; im = torch.zeros((W, W, 4)); m = np.zeros((SM, SM, 2), np.float32)
        for i in range(n): y, x = i//c*h, i % c*w; im[y:y+h, x:x+w] = f[i].permute(1, 2, 0).cpu()
        if motion is not None:
            q = SM//c; k = np.abs(motion).max()+1e-6; mo = F.interpolate(torch.as_tensor(motion/k).float(), (q, q), mode='bilinear', align_corners=False).numpy()
            for i in range(n): y, x = i//c*q, i % c*q; m[y:y+q, x:x+q] = mo[i].transpose(1, 2, 0)
        else: k = 0.
        s.slices.append((im.numpy(), m)); return len(s.slices)-1, k
    def place(s, a): # [h, w, 4] into a shared slice, returns slice and rectangle
        h, w = a.shape[:2]
        if s.free is None or not s.free[1].fit(h, w): s.slices.append((np.zeros((W, W, 4), np.float32), np.zeros((SM, SM, 2), np.float32))); s.free = (len(s.slices)-1, Shelves()); s.free[1].fit(h, w)
        x, y = s.free[1].at; s.slices[s.free[0]][0][y:y+h, x:x+w] = a; return s.free[0], (x/W, y/W, w/W, h/W)
    def material(s, slice, rect=(0, 0, FR/W, FR/W), columns=8, frames=64, motion=0., tint=(1, 1, 1), contrast=1., glow=((0,)*3,)*3, mean=(.5,)*6, cover=1., bright=1., edge=(1., 1.), flags=0):
        s.mats.append(struct.pack('<36f', *rect, slice, columns, frames, motion, *tint, contrast, *glow[0], edge[0], *glow[1], edge[1], *glow[2], 0, *mean, cover, bright, 0, 0, 0, 0)[:128]+struct.pack('<I3f', flags, 0, 0, 0)); return len(s.mats)-1
    def look(s, name, first, variants=1, flags=0, speed=10., size=1., soft=.22, light=0., heat=0., wind=0., wear=0.):
        s.looks.append(struct.pack('<32s4B7f', name.encode(), first, variants, flags, 0, speed, size, soft, light, heat, wind, wear))

class Shelves:
    def __init__(s): s.x = s.y = s.h = 0
    def fit(s, h, w):
        if s.x+w > W: s.x, s.y, s.h = 0, s.y+s.h, 0
        if s.y+h > W: return False
        s.at = (s.x, s.y); s.x += w; s.h = max(s.h, h); return True

# ---- smoke and dust: light from six directions -------------------------------------------------------------------------------------------------

class Gas:
    """Simulated smoke whose cover follows the one of an original picture."""
    def __init__(s, book, files, like):
        s.book, s.first = book, []; o = book.orig(like); s.goal = smooth(profile(o[..., 3]), 1); s.age = []
        for file in files:
            z = np.load(file); f = torch.as_tensor(z['f'].astype(np.float32), device=D); A = f[:, 6].clamp(0, .999); r = torch.as_tensor(radius(FR, FR), device=D, dtype=torch.float32)
            t = -torch.log(1-A); g = np.ones(64); i = (r/1.42*64).long().clamp(max=63)
            for _ in range(14): # how much thicker or thinner the smoke has to be at each distance from the middle
                a = 1-torch.exp(-t*torch.as_tensor(np.interp(np.arange(6400)/100, np.arange(64)+.5, g), device=D, dtype=torch.float32)[(r/1.42*6400).long().clamp(max=6399)])
                g = np.clip(smooth(g*np.clip((s.goal+.004)/(profile(a.mean(0).cpu().numpy())+.004), .5, 2), 1), .02, 8)
            a = a*((1-r)/.06).clamp(0, 1); w = a+1e-4; L = f[:, :6]; low = blur(L*w[:, None], 6)/blur(w, 6)[:, None]; k = (a/.06).clamp(0, 1)[:, None]; L = L*k+low*(1-k)
            t = (L*a[:, None]).sum((2, 3))/a.sum((1, 2))[:, None]; m = [float((L[:, c]*a).sum()/a.sum()) for c in range(6)]; s.age.append((t[:, 2]/m[2]).cpu().numpy()[::8].round(2)) # the original stays equally bright while it grows older
            L = L*(torch.tensor(m, device=D)[None]/t).clamp(.6, 1.6)[..., None, None]; m = [float((L[:, c]*a).sum()/a.sum()) for c in range(6)]; book.report.append(f'{like:18s} light by age before the correction {s.age[-1]}'); x = torch.stack([L[:, 0], L[:, 1], L[:, 2], a], 1); y = torch.stack([L[:, 3], L[:, 5], L[:, 0]*0, L[:, 4]], 1)
            n, k = book.film(x, z['m'].astype(np.float32)); book.film(y); s.first.append((n, k, m)); s.frames = x; s.back = y; s.have = profile(a.mean(0).cpu().numpy()); s.cover = a[::8].reshape(-1)[::37].cpu().numpy()
    def look(s, name, contrast=1., flags=0, extra=(), films=slice(None), **kw):
        o = s.book.orig(name); P = smooth(profile(o[..., 3]), 1); r = np.arange(64)+.5; best = (1e9, 1, 1)
        for size in np.arange(.7, 1.5, .02):
            q = np.interp(r/size, r, s.have, right=0); c = float(np.clip((q*P*r).sum()/((q*q*r).sum()+1e-9), .2, 2.)); e = float(((np.minimum(q*c, 1)-P)**2*r).sum())
            if e < best[0]: best = (e, size, c)
        tint = (o[..., :3]*o[..., 3:]).sum((0, 1))/o[..., 3].sum(); q = np.minimum(np.interp(r/best[1], r, s.have, right=0)*best[2], 1)
        A = o[..., 3]; V = o[..., :3]@LUM; w = A**.5; e = np.linalg.lstsq(np.stack([1-A, A], -1).reshape(-1, 2)*w.reshape(-1, 1), (V/(tint@LUM)*w).reshape(-1), rcond=None)[0].clip(0, 2) # the thin edges of the original are darker than its middle, that divides a heap of puffs into billows
        c = np.minimum(s.cover*best[2], 1); e = e/((c*(e[0]+(e[1]-e[0])*c)).sum()/c.sum())
        first = [s.book.material(n, motion=k, tint=tint, contrast=contrast, edge=e, mean=(m[0], m[1], m[2], m[3], m[4], m[5]), cover=best[2], flags=LIT) for n, k, m in s.first[films]][0]
        s.book.look(name, first, len(s.first[films]), flags, size=best[1], **kw)
        for e in extra: s.book.look(e, first, len(s.first[films]), flags, size=best[1], **kw)
        s.book.report.append(f'{name:18s} size {best[1]:.2f} cover {best[2]:.2f}  covered area {(P*r).sum():.1f} -> {(q*r).sum():.1f}  color {tint.round(2)}  brightness at the edge {e[0]:.2f} inside {e[1]:.2f}')

# ---- fire: colors of the original, structure of the simulation ----------------------------------------------------------------------------------

def features(lum, mask, axis): # place within the picture (0..1 along the axis or from the middle outwards) and weight
    h, w = lum.shape[-2:]; y, x = np.mgrid[:h, :w]; x = (x+.5)/w*2-1; y = (y+.5)/h*2-1; m = mask.mean(0) if mask.ndim == 3 else mask; cx, cy = (x*m).sum()/m.sum(), (y*m).sum()/m.sum()
    u = np.hypot(x-cx, y-cy) if axis == 'radial' else (x-cx)*axis[0]+(y-cy)*axis[1]; s = u[m > .3]; lo, hi = (0, np.percentile(s, 97)) if axis == 'radial' else np.percentile(s, (3, 97)); return np.clip((u-lo)/(hi-lo), 0, 1)

def exemplar(book, name, file, s_of, axis=(.6, .8), bins=6, additive=True, edge=.45, detail=1.):
    """Gives the gas the colors of the original picture: in each region the same share of dark and bright places with the same colors."""
    o = book.orig(name); rgb = o[..., :3]; lum = rgb@np.float32([.3, .59, .11]); mask = np.clip(lum/.10, 0, 1) if additive else o[..., 3]; u = features(lum, mask, axis); R = 128; lut = np.zeros((bins, R, 3))
    for b in range(bins):
        d = np.abs(u*(bins-1)-b) < .75; m = d & (mask > .5); c = rgb[m]; q = np.argsort(lum[m]); c = c[q]
        if len(c) < 40: c = rgb[mask > .5][np.argsort(lum[mask > .5])]
        for i in range(R): a = int(i/R*len(c)); e = max(a+1, int((i+1)/R*len(c))); lut[b, i] = c[max(0, a-len(c)//60):e+len(c)//60].mean(0)
    z = np.load(file); f = torch.as_tensor(z['f'].astype(np.float32), device=D); f[:, 7] /= torch.quantile(f[::8, 7].reshape(-1)[::7], .995)+1e-6; A = f[:, 6]; S = s_of(f); S = S+detail*(S-blur(S, 3))
    M = (A/edge).clamp(0, 1); M = M*M*(3-2*M); us = torch.as_tensor(features(M.mean(0).cpu().numpy(), M.cpu().numpy(), axis), device=D, dtype=torch.float32)*(bins-1); L = torch.as_tensor(lut, device=D, dtype=torch.float32); out = 0
    ranks = []
    for b in range(bins): # rank of each place among all places of the same region
        d = (us-b).abs() < .75; v = S[:, d][M[:, d] > .5]; v = v[torch.randint(len(v), (60000,), device=D)].sort()[0]; ranks.append(torch.searchsorted(v, S.reshape(-1)).reshape(S.shape).float()/60000)
    for b in range(bins): w = (1-(us-b).abs()).clamp(0, 1); t = ranks[b]*(R-1.001); i = t.long(); k = (t-i)[..., None]; out = out+(L[b][i]*(1-k)+L[b][(i+1).clamp(max=R-1)]*k)*w[None, ..., None]
    rim = ((1-torch.as_tensor(radius(FR, FR), device=D, dtype=torch.float32))/.06).clamp(0, 1); M = M*rim
    goal = torch.as_tensor(lum if additive else o[..., 3], device=D, dtype=torch.float32)[None, None]; goal = blur(F.interpolate(goal, (FR, FR), mode='bilinear', align_corners=False)[0], FR/11)+.004
    for _ in range(3): # the bright core and the dark sides lie where they are in the original, in every frame
        now = (out@torch.tensor([.3, .59, .11], device=D, dtype=torch.float32)).clamp(0, 1)*M if additive else M; G = (goal/(blur(now, FR/11)+.004)).clamp(.4, 2.5)**.75
        if additive: out = out*G[..., None]
        else: M = (M*G).clamp(0, 1)*rim
    new = (out*M[..., None]) if additive else out; want = (rgb if additive else rgb*o[..., 3:]).mean((0, 1)); have = ((new if additive else new*M[..., None]).mean((0, 1, 2))).cpu().numpy()
    size = float(np.clip(math.sqrt(want.sum()/have.sum()), .75, 1.3)); tint = want/np.maximum(have*size*size, 1e-6); x = torch.cat([new.clamp(0, 1).sqrt(), M[..., None]], 3).permute(0, 3, 1, 2)
    n, k = book.film(x, z['m'].astype(np.float32)); book.report.append(f'{name:18s} size {size:.2f}  light {want.round(3)} -> {(have*size*size*tint).round(3)} (corrected by {tint.round(2)})'); return book.material(n, motion=k, frames=48, tint=tint, flags=0 if additive else STRAIGHT), size # later it is mixed and round

def rank(a): v = a[::6].reshape(-1); v = v[torch.randint(len(v), (100000,), device=D)].sort()[0]; return torch.searchsorted(v, a.reshape(-1).contiguous()).reshape(a.shape).float()/100000

# ---- the book -----------------------------------------------------------------------------------------------------------------------------------

def make(orig, gas, out):
    b = Book(orig); g = lambda n: os.path.join(gas, n+'.npz')
    cloud = Gas(b, [g('cloud'), g('cloud2')], 'excloud01')
    cloud.look('excloud01', wind=1., wear=.25); cloud.look('excloud02', wind=1., wear=.25);
    puff = Gas(b, [g('puff'), g('puff2')], 'exsmokepuf07')
    for n in ('exsmokepuf07', 'exsmokepuf01', 'exsmokepuf02', 'exsmoknew2', 'exavalanchecloud1', 'exhydrant'): puff.look(n, speed=14., wind=.8, wear=.3)
    puff.look('exsmokepuff', contrast=1.3, wind=.6, wear=.2); puff.look('exfthrowersmoke01', contrast=1.3, wind=.6, wear=.2)
    puff.look('exsmoknew1', contrast=1.7, films=slice(1, 2), speed=14., wind=1., wear=.3) # small and dark, without strong lumps only a spot
    fire = lambda n, file, s, light=1., **kw: (lambda m, size: b.look(n, m, 1, speed=16., size=size, soft=.15, light=light, heat=1.))(*exemplar(b, n, g(file), s, **kw))
    billows = lambda f: .55*rank(f[:, 0]*.5+f[:, 3]*.5+f[:, 5]*.2)+.45*rank(f[:, 7])   # lit from behind below, as in the original
    m1, size = exemplar(b, 'exexplo03', g('fire'), billows); m2, _ = exemplar(b, 'exexplo03', g('fire2'), billows); b.look('exexplo03', m1, 2, speed=16., size=size, soft=.15, light=1., heat=1.)
    hot = lambda f: rank(f[:, 7])*.75+.25*rank(f[:, 2])
    fire('exfthrower02', 'fire', hot, axis='radial'); fire('exexplo01', 'fire2', hot, axis='radial'); fire('exfire01', 'web', lambda f: rank(f[:, 7]), axis='radial', bins=8, edge=.6)
    fire('exfireball04', 'fire2', hot, additive=False, axis='radial', bins=3); b.look('exfireball03', len(b.mats)-1, 1, speed=16., soft=.15, light=1., heat=1.)
    fire('exsmolderingfire', 'fire', hot, additive=False, axis='radial', bins=3); fire('exfthrower05', 'fire2', hot, additive=False, axis='radial', bins=3)
    fire('exfthrower01', 'fire', hot, axis='radial'); fire('exfthrower06', 'fire2', hot, axis='radial')
    m, size = exemplar(b, 'exwater01', g('web'), lambda f: rank(f[:, 2])*.5+.5*rank(f[:, 7]), axis='radial', bins=4, additive=False, edge=.6); b.look('exwater01', m, 1, speed=16., size=size, soft=.2)
    draw.stills(b)
    return b

def billows(n=64, seed=5): # cube that repeats itself: round lumps in three sizes. Density with evenly spread values and its slope, so that the light can fall on them
    g = torch.Generator().manual_seed(seed); q = (torch.arange(n, device=D)+.5)/n; z, y, x = torch.meshgrid(q, q, q, indexing='ij'); p = torch.stack([x, y, z], -1).reshape(-1, 3); h = 0
    for cells, weight in ((4, 1.), (8, .42), (16, .16)):
        c = torch.stack(torch.meshgrid(*[torch.arange(cells)]*3, indexing='ij'), -1).reshape(-1, 3); c = ((c+torch.rand(c.shape, generator=g)*.9+.05)/cells).to(D); k = 26*cells*cells; s = torch.zeros(len(p), device=D)
        for i in range(0, len(c), 256): d = p[:, None]-c[None, i:i+256]; d = d-d.round(); s += torch.exp(-k*(d*d).sum(-1)*.5).sum(1)
        v = -torch.log(s+1e-12)/k*cells*cells; h = h-weight*(v-v.mean())/v.std()
    h = h.reshape(n, n, n); s = torch.stack([(h.roll(-1, a)-h.roll(1, a))/2 for a in (2, 1, 0)], -1); s = s/torch.quantile(s.norm(dim=-1).reshape(-1)[::3], .9); r = h.reshape(-1).argsort().argsort().reshape(h.shape).float()/(h.numel()-1)
    return (torch.cat([s*.5+.5, r[..., None]], -1).clamp(0, 1)*255+.5).byte().cpu().numpy()

def save(b, path):
    n = len(b.slices); print(n, 'slices', len(b.mats), 'materials', len(b.looks), 'looks'); mips = 7; parts = []; raw = []
    for im, m in b.slices:
        t = torch.as_tensor(im, device=D).permute(2, 0, 1)[None]; data = b''
        for i in range(mips):
            data += bc7.encode(t[0].permute(1, 2, 0))
            a = t[:, 3:].clamp(min=1/512); t = torch.cat([F.avg_pool2d(t[:, :3]*a, 2)/F.avg_pool2d(a, 2), F.avg_pool2d(t[:, 3:], 2)], 1)
        raw.append(data+(np.clip(m, -1, 1)*127).round().astype(np.int8).tobytes())
    lumps = billows(); raw.append(lumps.tobytes())
    with ThreadPoolExecutor(8) as p: parts = list(p.map(lambda d: zlib.compress(d, 9), raw))
    with open(path, 'wb') as f:
        f.write(struct.pack('<4s8I', b'ZHFX', 2, W, n, mips, SM, len(b.mats), len(b.looks), len(lumps))+b''.join(b.mats)+b''.join(b.looks)+struct.pack(f'<{n+1}I', *map(len, parts))+b''.join(parts))
    print(path, os.path.getsize(path)>>20, 'MB, on the graphics card', sum(map(len, raw))>>20, 'MB')

def pack(files, path): # archive as the game reads it
    names = [n.encode() for n in files]; at = 16+sum(len(n)+9 for n in names); head = b''
    for n, d in zip(names, files.values()): head += struct.pack('>II', at, len(d))+n+b'\0'; at += len(d)
    with open(path, 'wb') as f: f.write(b'BIGF'+struct.pack('<I', at)+struct.pack('>II', len(files), 16+len(head))+head+b''.join(files.values()))

if __name__ == '__main__':
    t = time.time(); game, gas, out = sys.argv[1:4]; os.makedirs(out, exist_ok=True); b = make(Originals(game), gas, out); print('\n'.join(b.report)); save(b, os.path.join(out, 'Effects.bin'))
    files = {'Data\\Effects\\Effects.bin': open(os.path.join(out, 'Effects.bin'), 'rb').read()}; files.update({f'Art\\Textures\\{n}.dds': ground.dds(a) for n, a in ground.files(Originals(game)).items()}); pack(files, os.path.join(out, 'Effects.pack')); np.savez(os.path.join(out, 'preview.npz'), *[im[::2, ::2] for im, _ in b.slices]); print(round(time.time()-t), 's')
