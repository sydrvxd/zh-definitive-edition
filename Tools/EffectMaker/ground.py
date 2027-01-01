# Marks on the ground: tracks of chains and wheels, burnt places, cracks; and the thin trails behind missiles and planes. Width, cover and color are measured from the original pictures, everything that one sees is drawn anew.
import io, struct, sys, numpy as np
from PIL import Image
from draw import fractal, grid, enlarge
from orig import Originals

def dds(im): # rgba 0..1 -> DXT5 with all smaller sizes; colors are averaged by cover, so that the edges stay clean
    im = im.astype(np.float32); h, w, _ = im.shape; out, n = b'', 0; s = im
    while True:
        p = np.pad(s, ((0, max(0, 4-s.shape[0])), (0, max(0, 4-s.shape[1])), (0, 0)), 'wrap'); f = io.BytesIO(); Image.fromarray((np.clip(p, 0, 1)*255+.5).astype(np.uint8)).save(f, 'DDS', pixel_format='DXT5'); out += f.getvalue()[128:]; n += 1
        if max(s.shape[:2]) == 1: break
        k = np.dstack([s[..., :3]*(s[..., 3:]+1e-4), s[..., 3:]+1e-4]); k = k.reshape(max(1, s.shape[0]//2), -1, max(1, s.shape[1]//2), 2, 4).mean((1, 3)); s = np.dstack([k[..., :3]/k[..., 3:], k[..., 3]-1e-4])
    return b'DDS '+struct.pack('<7I', 124, 0xA1007, h, w, w*h, 0, n)+bytes(44)+struct.pack('<2I4s5I', 32, 4, b'DXT5', 0, 0, 0, 0, 0)+struct.pack('<5I', 0x401008, 0, 0, 0, 0)+out

def bands(want, x): return np.interp(x*len(want)-.5, np.arange(len(want)), want) # value of a column of the original at x in 0..1
def step(a, b, x): t = np.clip((x-a)/(b-a), 0, 1); return t*t*(3-2*t)

def match(rgb, a, o, axis): # every strip of the picture covers as much and is as dark as the same strip of the original
    n = o.shape[1]; k = a.shape[1]//n; w = a.reshape(a.shape[0], n, k).mean((0, 2)); t = o[..., 3].mean(0)/np.maximum(w, 1e-4); t = np.where(w < .004, 1, np.clip(t, 0, 2.5)); a = np.clip(a*bands(t, (np.arange(a.shape[1])+.5)/a.shape[1]), 0, 1); a = np.clip(a*o[..., 3].mean()/a.mean(), 0, 1)
    want = (o[..., :3]*o[..., 3:]).sum((0, 1))/o[..., 3].sum(); have = (rgb*a[..., None]).sum((0, 1))/a.sum(); return np.dstack([np.clip(rgb*(want/have), 0, 1), a]).astype(np.float32)

def chain(o, seed, size=256): # pressed bars of the chain links, soil is pushed up beside them
    y, x = (np.mgrid[:size, :size]+.5)/size; bars = o[1::2, :, 3].mean(0); gaps = o[::2, :, 3].mean(0); fine, mid, wide = fractal((size, size), seed, 20, 110, -.6), fractal((size, size), seed+1, 6, 40, -1.), fractal((size, size), seed+2, 1, 8, -1.2)
    v = (y*8+.02*mid+.03*wide-.75) % 1; v = np.minimum(v, 1-v); hard = 1-step(.20, .29, v+.018*fine); u = x+.004*mid+.0025*fine; on, off = bands(bars, u), bands(gaps, u); on = on*step(.03, .22, on); inside = step(.10, .24, on)
    link = 1-.22*step(.42, .5, np.abs((u*16-.0) % 4-2)/2)*hard; a = (off*(1-hard)+on*hard*link)*np.clip(1+.16*mid+.16*fine+.12*wide, .3, 1.8)
    d = np.roll(hard, 4, 0)-np.roll(hard, -4, 0); rgb = np.ones((size, size, 3))*(1+.20*d*inside+.10*mid+.12*fine)[..., None]; return match(np.clip(rgb*.4, .02, 1), a, o, 0)

def wheel(o, seed, size=256, wide=False): # fine blocks of a tyre in crumbly soil
    y, x = (np.mgrid[:size, :size]+.5)/size; cover = o[..., 3].mean(0); n = len(cover); cover = np.convolve(np.pad(cover, 1, 'edge'), [.25, .5, .25], 'valid')
    fine, mid, big = fractal((size, size), seed, 30, 120, -.4), fractal((size, size), seed+1, 10, 45, -.8), fractal((size, size), seed+2, 1, 10, -1.); u = x+.005*mid+.003*fine; base = bands(cover, u)
    m = [(a, b) for a, b in ((0, .5), (.5, 1), (.25, .75)) if cover[int(a*n):int(b*n)].sum() > .1]; tread = np.zeros_like(x)
    if len(m) == 3: m = m[:2]
    for a, b in m:
        s = (x >= a) & (x < b); c = (cover*(np.arange(n)+.5)/n)[int(a*n):int(b*n)].sum()/cover[int(a*n):int(b*n)].sum(); q = np.abs(u-c)/.11; z = (y*20+q*1.3) % 1; z = np.minimum(z, 1-z)*2; groove = step(.30, .55, z+.12*mid)*step(.08, .2, q+.03*fine); tread = np.where(s, groove, tread)
    crumb = np.clip(.5+.55*fine+.45*mid, 0, 2.2); a = base*(.42+.34*tread+.55*crumb)*np.clip(1+.22*big, .4, 1.6); tint = fractal((size, size), seed+4, 20, 80, -.5)
    rgb = np.clip(.34*(1+.30*fine-.22*tread+.12*big), .03, .9)[..., None]*(1+np.float32([.05, 0, -.06])*tint[..., None]); return match(rgb, a, o, 0)

def polar(a, r, w): # cover over the distance (16 steps) and the direction (12 steps)
    out = np.zeros((16, 12)); x, y = grid(len(a)); q = np.minimum((np.hypot(x, y)/1.42*16).astype(int), 15); t = ((np.arctan2(y, x)/(2*np.pi) % 1)*12).astype(int) % 12
    np.add.at(out, (q, t), a); n = np.zeros_like(out); np.add.at(n, (q, t), 1); mean = out.sum(1, keepdims=True)/np.maximum(n.sum(1, keepdims=True), 1); return np.where(n > 0, out/np.maximum(n, 1), mean)
def unpolar(p, x, y):
    r = np.clip(np.hypot(x, y)/1.42*16-.5, 0, 14.999); t = (np.arctan2(y, x)/(2*np.pi) % 1)*12-.5; i, j = r.astype(int), np.floor(t).astype(int); f, g = r-i, t-j; f = f*f*(3-2*f); g = g*g*(3-2*g)
    return (p[i, j % 12]*(1-f)+p[i+1, j % 12]*f)*(1-g)+(p[i, (j+1) % 12]*(1-f)+p[i+1, (j+1) % 12]*f)*g

def burnt(o, seed, size, soft=False): # soot, thrown outwards in rays, with crumbs and ash
    x, y = grid(size); want = polar(o[..., 3], 16, 12); target = unpolar(want, x, y); r = np.hypot(x, y); th = np.arctan2(y, x)
    warp = [fractal((size, size), seed+7+i, 2, 12, -1.6) for i in (0, 1)]; rays = fractal((512, 256), seed+3, 5, 90, -1., .18); rays = enlarge(rays, 512); ix = ((th/(2*np.pi) % 1)*512+4*warp[0]).astype(int) % 512; iy = np.clip(r/1.42*511+3*warp[1], 0, 511).astype(int); ray = rays[ix, iy]
    lumps, mid, fine = fractal((size, size), seed, 4, 24, -1.3), fractal((size, size), seed+1, 16, 90, -.9), fractal((size, size), seed+2, 60, 250, -.5)
    if soft: a = target*np.clip(1+.10*lumps+.10*mid+.08*fine, 0, 2); tone = .10*mid+.10*fine
    else:
        n = .50*lumps+.42*mid+.30*fine+.42*ray*step(.15, .7, r); n = n/n.std(); a = target.copy()
        for _ in range(4): # the noise decides where the soot lies, the mean stays
            lo = np.log(np.clip(target, 1e-3, .985)/(1-np.clip(target, 1e-3, .985))); a = 1/(1+np.exp(-(lo*1.25+1.15*n))); have = polar(a, 16, 12); target = np.clip(target*unpolar(np.clip((want+.004)/(have+.004), .5, 2), x, y), 0, .985)
        a = .72*a+.28*unpolar(want, x, y)*np.clip(1+.25*mid+.2*lumps, 0, 2); a *= step(0, .02, unpolar(want, x, y)); tone = .16*mid+.20*fine-.12*lumps
    a *= 1-step(.93, 1., np.maximum(np.abs(x), np.abs(y))); w = o[..., 3]; edges = np.linspace(0, 1, 7); mean = (o[..., :3]*w[..., None]).sum((0, 1))/w.sum(); lut = []
    for i in range(6): s = (w >= edges[i]) & (w <= edges[i+1]) & (w > .02); lut.append((o[..., :3][s]*w[s][:, None]).sum(0)/w[s].sum() if s.sum() > 12 else lut[-1] if lut else mean)
    rgb = np.stack([np.interp(a, edges[:-1]+1/12, np.array(lut)[:, c]) for c in range(3)], -1)*np.clip(1+tone, .3, 2)[..., None]; t = mean/np.maximum((rgb*a[..., None]).sum((0, 1))/a.sum(), 1e-4); return np.dstack([np.clip(rgb*np.clip(t, .3, 3), 0, 1), a]).astype(np.float32)

def cracks(o, seed, size): # split ground: edges between irregular cells, some of them end
    x, y = grid(size); rng = np.random.default_rng(seed); wx, wy, tw = *[fractal((size, size), seed+i, 3, 60, -1.9) for i in (0, 1)], fractal((size, size), seed+2, 2, 9, -1.); X, Y = x+.03*wx, y+.03*wy
    g = np.stack(np.meshgrid(np.arange(-4, 5), np.arange(-4, 5)), -1).reshape(-1, 2)*.33+rng.uniform(-.15, .15, (81, 2)); D = np.stack([np.hypot(X-p[0], Y-p[1]) for p in g], 0); D.partition(2, 0); gap = D[1]-D[0]; r = np.hypot(x, y); w = polar(o[..., 3], 16, 12).mean(1)
    width = .020*np.clip(1.15-.45*r+.35*tw, .0, 2)*(1-step(.72, 1.0, r+.12*tw)); line = lambda k: step(0, .6, 1-gap/np.maximum(width*k, 1e-5)); lo, hi = .2, 6.; want = o[..., 3].mean()
    for _ in range(14): k = (lo*hi)**.5; lo, hi = (k, hi) if line(k).mean() < want else (lo, k)
    a = line(k); a = a*(1-step(.93, 1., np.maximum(np.abs(x), np.abs(y)))); return np.dstack([np.zeros((size, size, 3)), a]).astype(np.float32)

def scorch(o, size=2048): # nine fields, every one with a wide border
    k = size//4; s = o.shape[0]//4; im = np.zeros((size, size, 4), np.float32); im[..., :3] = .08
    for i in range(6):
        q = o[(i//3)*s*3//2:, (i % 3)*s*3//2:][:s, :s]; n = cracks(q, 60, k) if i == 5 else burnt(q, 900+20*i, k, i == 4); Y, X = (i//3)*k*3//2, (i % 3)*k*3//2; im[Y:Y+k, X:X+k] = n; print(f'scorch {i}  cover {q[..., 3].mean():.3f} -> {n[..., 3].mean():.3f}')
    return im

def trail(o, seed, w=128, h=512): # fine threads of smoke or light, side by side as in a real trail
    y, x = np.mgrid[:h, :w].astype(np.float32); y = (y+.5)/h; x = (x+.5)/w; thread = .75*fractal((h, w), seed, 5, 40, -1.1, 1.6)+.5*fractal((h, w), seed+1, 3, 16, -1., .5); bend = fractal((h, w), seed+2, 1, 7, -1.4, .5); out = []
    for q in (o[..., 3], o[..., :3].mean(2)): # cover and light: the same across and along
        if q.std() < .01: out.append(np.full((h, w), q.mean())); continue
        across = q.mean(0); along = bands(q.mean(1)/q.mean(), y); u = x+.022*bend; edge = np.clip(1-bands(across, u)/across.max(), 0, 1); a = bands(across, u)*along*np.clip(1+(.10+.38*edge)*thread, 0, 2); a *= step(0, .05, x)*step(0, .05, 1-x)
        for _ in range(4): a = np.clip(a*q.mean()/a.mean(), 0, 1)
        out.append(a)
    print(f'trail cover {o[..., 3].mean():.3f} -> {out[0].mean():.3f}  light {o[..., :3].mean():.3f} -> {out[1].mean():.3f}'); return np.dstack([out[1]]*3+[out[0]]).astype(np.float32)

def files(orig):
    out = {'extnktrack': chain(orig('extnktrack'), 1), 'extiretrack': wheel(orig('extiretrack'), 11), 'extiretrack2': wheel(orig('extiretrack2'), 21), 'extiretrack03': wheel(orig('extiretrack03'), 31), 'exscorch01': scorch(orig('exscorch01'))}
    out['excontrail'] = trail(orig('excontrail'), 41); out['exjetsmoke'] = trail(orig('exjetsmoke'), 45)
    for n, a in list(out.items())[:4]: o = orig(n); print(f'{n:14s} cover {o[..., 3].mean():.3f} -> {a[..., 3].mean():.3f}  color {((o[..., :3]*o[..., 3:]).sum((0, 1))/o[..., 3].sum()).round(3)} -> {((a[..., :3]*a[..., 3:]).sum((0, 1))/a[..., 3].sum()).round(3)}')
    return out

if __name__ == '__main__': # python ground.py <folder of the original game> <picture> : the new pictures beside the old ones
    orig = Originals(sys.argv[1]); new = files(orig); bg = np.float32([.55, .42, .30]); im = Image.new('RGB', (4*420, 3*420)); flat = lambda a: Image.fromarray((np.clip(a[..., :3]*a[..., 3:]+bg*(1-a[..., 3:]), 0, 1)*255).astype(np.uint8))
    for i, n in enumerate(('extnktrack', 'extiretrack', 'extiretrack2', 'extiretrack03')): im.paste(flat(orig(n)).resize((416, 416), Image.BICUBIC), (i*420, 0)); im.paste(flat(new[n]).resize((416, 416), Image.LANCZOS), (i*420, 420))
    im.paste(flat(orig('exscorch01')).crop((0, 0, 256, 164)).resize((648, 416), Image.BICUBIC), (0, 840)); im.paste(flat(new['exscorch01']).crop((0, 0, 2048, 1312)).resize((648, 416), Image.LANCZOS), (700, 840)); [im.paste(Image.fromarray((np.clip(a[..., 3 if i % 2 else 0]*255, 0, 255)).astype(np.uint8)).resize((78, 416), Image.BICUBIC), (1352+i*80, 840)) for i, a in enumerate((orig('excontrail'), orig('exjetsmoke'), new['excontrail'], new['exjetsmoke']))]; im.save(sys.argv[2]); flat(new['exscorch01']).crop((0, 0, 2048, 1312)).resize((1536, 984), Image.LANCZOS).save(sys.argv[2].replace('.png', '_big.png'))
