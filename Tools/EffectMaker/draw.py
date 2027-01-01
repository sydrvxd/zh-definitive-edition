# Pictures that are drawn instead of simulated: flares, rings, sparks, dirt, drops, stones, bubbles. Called by sheets.py.
import math, numpy as np
LOOP, STRAIGHT, ONCE, NO_MIRROR, PIECE = 4, 8, 1, 2, 4
LUM = np.float32([.3, .59, .11])

def grid(n): y, x = np.mgrid[:n, :n]; return (x+.5)/n*2-1, (y+.5)/n*2-1
def lerp_lut(lut, t): t = np.clip(t, 0, 1)*(len(lut)-1); i = np.minimum(t.astype(int), len(lut)-2); k = (t-i)[..., None]; return lut[i]*(1-k)+lut[i+1]*k
def soften(l, n=1): p = np.pad(l, ((n, n),)+((0, 0),)*(l.ndim-1), 'edge'); return sum(p[i:len(p)-2*n+i] for i in range(2*n+1))/(2*n+1)
def fractal(shape, seed, lo=2, hi=40, slope=-1.4, aspect=1.): # noise that repeats at the edges, mean 0, deviation 1; aspect: length of the last axis compared with the others
    r = np.random.default_rng(seed); f = np.fft.rfftn(r.standard_normal(shape)); k = np.sqrt(sum(q**2 for q in np.meshgrid(*[np.fft.fftfreq(n, 1/n)*aspect for n in shape[:-1]], np.fft.rfftfreq(shape[-1], 1/shape[-1]), indexing='ij')))
    f *= np.where((k >= lo) & (k <= hi), np.maximum(k, 1)**slope, 0); a = np.fft.irfftn(f, s=shape); return ((a-a.mean())/a.std()).astype(np.float32)
def report(b, name, o, n, alpha): # share of the light or cover in the whole picture
    want = (o[..., :3]*(o[..., 3:] if alpha else 1)).mean((0, 1)); have = (n[..., :3]*(n[..., 3:] if alpha else 1)).mean((0, 1)); t = want/np.maximum(have, 1e-6); b.report.append(f'{name:18s} light {want.round(3)} -> {have.round(3)} (corrected by {np.clip(t, .3, 3).round(2)})'); return np.clip(t, .3, 3)
def still(b, name, rgb, a, flags=0, alpha=False, **kw):
    o = b.orig(name); n = np.dstack([rgb, a]).astype(np.float32); t = report(b, name, o, n, alpha); peak = float(np.clip((rgb*t).max(), 1e-3, 1.))
    n[..., :3] = np.sqrt(np.clip(rgb*t/peak, 0, 1)); s, r = b.place(n); b.look(name, b.material(s, r, 1, 1, tint=(peak,)*3, flags=STRAIGHT if alpha else 0), 1, flags, speed=0., **kw)

def flare(b, name, seed, size=512):
    """Glow with fine rays: brightness and color at every distance as in the original, the rays are drawn anew."""
    o = b.orig(name)[..., :3]; h = len(o); l = o@LUM; x, y = grid(h); cx, cy = (x*l).sum()/l.sum(), (y*l).sum()/l.sum(); w = np.clip(l, 0, .5); q = float(np.clip(np.sqrt(((x-cx)**2*w).sum()/((y-cy)**2*w).sum()), .6, 1.8)); sx, sy = math.sqrt(q), 1/math.sqrt(q)
    d = np.hypot((x-cx)/sx, (y-cy)/sy); N = 128; i = np.minimum((np.sqrt(d/1.5)*N).astype(int), N-1).ravel(); c = np.bincount(i, minlength=N); lut = np.stack([np.bincount(i, o[..., k].ravel(), N)/np.maximum(c, 1) for k in range(3)], 1)
    ok = np.where(c > 0)[0]; lut = np.stack([np.interp(np.arange(N), ok, lut[ok, k]) for k in range(3)], 1); lut = soften(np.minimum.accumulate(soften(lut), 0), 2); lut -= lut[-6:].mean(0); lut = np.clip(lut, 0, None)
    row = o[int((cy+1)/2*h)-1:int((cy+1)/2*h)+2].max(0); u = (np.arange(h)+.5)/h*2-1; line = np.clip(row-lerp_lut(lut, np.sqrt(np.abs(u-cx)/sx/1.5)), 0, 1); line = soften(np.minimum(line, line[::-1]), 1) # the thin streak to both sides
    x, y = grid(size); x, y = x-cx, y-cy; d = np.hypot(x/sx, y/sy); base = lerp_lut(lut, np.sqrt(d/1.5)); g = np.random.default_rng(seed); th = np.arctan2(y, x); ray = np.zeros_like(d)
    for _ in range(150): a, w, s, r = g.uniform(-math.pi, math.pi), g.uniform(.006, .035), g.uniform(.2, 1), g.uniform(.12, .5); e = (th-a+math.pi) % (2*math.pi)-math.pi; ray += s*np.exp(-(e/(w*(1+.08/np.maximum(d, .01))))**2)*np.clip(d/.04, 0, 1)*np.exp(-(d/r)**2)
    m = (ray*(base@LUM)).sum()/(base@LUM).sum(); out = base*np.clip(1+.13*(ray-m), .7, 1.5)[..., None]; k = np.stack([np.interp(x+cx, u, line[:, i]) for i in range(3)], 2); out += k*(np.exp(-(y*h/2/.9)**2))[..., None]
    out = np.clip(out, 0, None)*np.clip((1-np.maximum(abs(x+cx), abs(y+cy)))/.04, 0, 1)[..., None]; still(b, name, out, np.zeros_like(d))

def ring(b, name, seed, size=512, rough=1., wave=0., lo=5):
    """Ring: brightness over the distance as in the original, structure along the ring drawn anew."""
    o = b.orig(name)[..., :3]; h = len(o); x, y = grid(h); d = np.hypot(x, y); N = h//2; i = np.minimum((d*N).astype(int), N-1).ravel(); c = np.maximum(np.bincount(i, minlength=N), 1); lut = np.stack([np.bincount(i, o[..., k].ravel(), N)/c for k in range(3)], 1); lut[-2:] = 0
    l = o@LUM; dev = np.sqrt(np.bincount(i, ((l.ravel()-(lut@LUM)[i])**2), N)/c)/np.maximum(lut@LUM, .01) # how spotted the original is
    x, y = grid(size); d = np.hypot(x, y); th = np.arctan2(y, x)/(2*math.pi) % 1; P = 2048; n = fractal((256, P), seed, lo, 260, -1.35, 6.3); n2 = fractal((256, P), seed+1, 24, 400, -1.5, 6.3)
    at = lambda q, d: q[(np.clip(d, 0, 1)*255).astype(int), (th*P).astype(int) % P]; v = at(n, d); edge = np.nonzero(lut@LUM > .25*(lut@LUM).max())[0].max()/N; d = d+wave*at(n2, d)*np.clip((edge-d)*9, 0, 1)*np.clip(d*3, 0, 1); e = lerp_lut(np.clip(dev, 0, 2.5)[:, None], d)[..., 0]*rough; base = lerp_lut(lut, (d*N-.5)/(N-1)); s = np.sqrt(np.log(1+e*e)); out = base*np.exp(s*np.clip(v, -2.5, 2.2)-s*s/2)[..., None]
    still(b, name, np.clip(out, 0, 1.5)*np.clip((1-d)/.02, 0, 1)[..., None], np.zeros_like(d), soft=.02)

def spots(a, least=.35): # single specks of a picture: position, area, color
    m = a[..., 3] > least if a[..., 3].min() < .9 else a[..., :3]@LUM > least; seen = np.zeros(m.shape, bool); out = []; h, w = m.shape
    for sy, sx in zip(*np.nonzero(m)):
        if seen[sy, sx]: continue
        st, p = [(sy, sx)], []; seen[sy, sx] = True
        while st:
            y, x = st.pop(); p.append((y, x))
            for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
                v, u = y+dy, x+dx
                if 0 <= v < h and 0 <= u < w and m[v, u] and not seen[v, u]: seen[v, u] = True; st.append((v, u))
        p = np.array(p); g = max(1, round(len(p)*(64/h)**2/2.6)) # a large patch is a heap of several specks
        for q in np.array_split(p[np.argsort(p[:, 0]*3+p[:, 1])], g): out.append(((q[:, 1].mean()+.5)/w, (q[:, 0].mean()+.5)/h, len(q)/(w*h), a[q[:, 0], q[:, 1], :3].mean(0)))
    return out

def rock(r, seed, kind, turn): # small body in rows [n, n] of cover, light; turn = angle of its rotation
    n = 2*r+3; g = np.random.default_rng(seed); ax = g.standard_normal(3); ax /= np.linalg.norm(ax); c, s = math.cos(turn), math.sin(turn); K = np.array([[0, -ax[2], ax[1]], [ax[2], 0, -ax[0]], [-ax[1], ax[0], 0]]); R = np.eye(3)+s*K+(1-c)*K@K
    y, x = (np.mgrid[:n*3, :n*3]+.5)/3-n/2; x, y = x/r, y/r; N = g.standard_normal((9, 3)); N /= np.linalg.norm(N, axis=1)[:, None]; o = g.uniform(.55, .95, 9) # cut off by nine planes
    N = N@R.T; top = np.full(x.shape, 9.); bot = np.full(x.shape, -9.); nx = np.zeros(x.shape+(3,))
    for p, q in zip(np.concatenate([N, -N[:4]]), np.concatenate([o, g.uniform(.6, .95, 4)])):
        z = (q-p[0]*x-p[1]*y)/(p[2] if abs(p[2]) > 1e-3 else 1e-3)
        if p[2] > 0: k = z < top; top = np.where(k, z, top); nx[k] = p
        else: bot = np.maximum(bot, z)
    inside = (top > bot) & (x*x+y*y < 1.6); L = np.clip(nx@np.array([-.45, -.6, .66]), 0, 1)*.85+.35; box = lambda a: a.reshape(n, 3, n, 3).mean((1, 3)); A = box(inside*1.); return A, box(inside*L)/np.maximum(A, 1e-3)

def splinter(r, seed, kind, turn): # bright speck: short glowing streak that flies away from the middle, dark one: thin shard that tumbles
    a, bright = kind; g = np.random.default_rng(seed)
    if bright: l = r*g.uniform(2., 3.2); w = max(.8*r*r/l, .7)
    else: a = g.uniform(0, 6.28)+turn; l = r*g.uniform(1.4, 2.2); w = max(1.1*r*r/l*(.45+.55*abs(math.cos(turn+g.uniform(0, 3)))), .8)
    n = 2*int(l+2)+1; y, x = (np.mgrid[:n*3, :n*3]+.5)/3-n/2; u = (x*math.cos(a)+y*math.sin(a))/l; v = (-x*math.sin(a)+y*math.cos(a))/w; box = lambda q: q.reshape(n, 3, n, 3).mean((1, 3))
    if bright: q = np.clip((u+1)/2, 0, 1); A = box(np.clip((1-np.abs(v)/np.clip(.25+.9*q, .05, 1))*2.2, 0, 1)*(np.abs(u) < 1)*np.clip((1-q)*7, 0, 1)*np.clip(q*1.6, 0, 1)); return A, np.full((n, n), 1.45)
    side = g.uniform(-.5, .5); A = box(((np.abs(v-side*u) < np.minimum((1-np.abs(u))*1.7, 1-.35*u)) & (np.abs(u) < 1))*1.); return A, box(np.where(v > side*u, .85, .42))*(.8+.35*math.cos(turn))

def drop(r, seed, kind, turn): # drop of water or snow: bright rim, highlight
    n = 2*r+3; y, x = np.mgrid[:n, :n]-(n-1)/2.; g = np.random.default_rng(seed); a = g.uniform(0, 6.28)+turn*(.2 if g.random() < .5 else -.2); e = g.uniform(1, 1.7); u = (x*math.cos(a)+y*math.sin(a))/r/e**.5; v = (-x*math.sin(a)+y*math.cos(a))/r*e**.5; d = np.hypot(u, v)
    A = np.clip((1.05-d)*r*.7, 0, 1); return A, .82+.12*np.clip(d, 0, 1)**2+.35*np.exp(-((x/r+.35)**2+(y/r+.4)**2)*7)

def low(a, n, times=2): # wide blur of a small picture
    k = np.ones(n)/n
    for _ in range(times): a = np.apply_along_axis(lambda q: np.convolve(np.pad(q, n//2, 'edge'), k, 'valid'), 0, np.apply_along_axis(lambda q: np.convolve(np.pad(q, n//2, 'edge'), k, 'valid'), 1, a))
    return a
def enlarge(a, size): # soft enlargement
    from PIL import Image; return np.asarray(Image.fromarray(a.astype(np.float32)).resize((size, size), Image.BICUBIC))

def ember(r, seed, kind, turn): # glowing spark
    n = 6*r+3; y, x = np.mgrid[:n, :n]-(n-1)/2.; d = np.hypot(x, y)/r; return np.clip(np.exp(-d*d*1.1)+.28*np.exp(-d*d*.28), 0, 1), np.ones_like(d)*(.9+.35*math.sin(turn))

def grains(b, name, seed, body, alpha=True, size=512, frames=16, spread=.012, big=1.25, mist=0., **kw):
    """Every speck of the original gets a body of its own at the same place, with the same area and color, and turns in the air."""
    o = b.orig(name); s = spots(o, kw.pop('least', .35)); g = np.random.default_rng(seed); f = np.zeros((frames, 4, size, size), np.float32)
    if mist > 0: # the haze between the specks
        c = o[..., 3] if alpha else o[..., :3]@LUM; h = len(c); m = low(np.minimum(c, np.percentile(c, 93)*.8), 5); m = np.clip(enlarge(m, size), 0, None); n = fractal((frames, size, size), seed+7, 3, 90, -2.3); w = np.exp(.42*n-.09); hue = (o[..., :3]*c[..., None]).sum((0, 1))/c.sum()
        for i in range(frames): a = np.clip(m*w[i]*mist, 0, 1)*np.clip((1-np.maximum(*map(np.abs, grid(size))))/.08, 0, 1); f[i, 3] = a; f[i, :3] = a*(hue if alpha else np.ones(3))[:, None, None]
    middle = float(np.median([q[3]@LUM for q in s]))
    for j, (px, py, area, color) in enumerate(s):
        kind = (math.atan2(py-.5, px-.5)+g.uniform(-.12, .12), color@LUM > middle)
        r = max(2, round(math.sqrt(area*big/math.pi)*size*g.uniform(.75, 1.4))); t0, dirs, ph = g.uniform(0, 6.28), g.choice((-1, 1)), g.uniform(0, 6.28); color = np.clip(color*g.uniform(.85, 1.15), 0, 1)
        for i in range(frames):
            q = i/frames*2*math.pi; A, L = body(r, seed*1000+j, kind, t0+dirs*q); n = A.shape[0]; X = int(px*size+spread*size*math.cos(q+ph)-n/2); Y = int(py*size+spread*size*math.sin(q*1+ph*1.7)-n/2)
            if X < 1 or Y < 1 or X+n > size-1 or Y+n > size-1: continue
            c = f[i, :, Y:Y+n, X:X+n]; c[:3] = c[:3]*(1-A)+(color[:, None, None]*L)*A; c[3] = c[3]*(1-A)+A # premultiplied
    rgb = f[:, :3]/np.maximum(f[:, 3:], 1e-3); mean = lambda q: (q[:, :3]*q[:, 3:]).mean((0, 2, 3)); F = np.concatenate([rgb, f[:, 3:]], 1); cov = float(np.clip(o[..., 3].mean()/max(f[:, 3].mean(), 1e-4), .5, 1.6)) if alpha else 1.
    want = (o[..., :3]*(o[..., 3:] if alpha else 1)).mean((0, 1)); t = np.clip(want/np.maximum(mean(F)*cov, 1e-6), .4, 2.5); near = np.where(f[:, 3:] > .02, rgb, 0)
    for _ in range(3): # colors reach beyond the edge, otherwise the small sizes get dark rims
        w = (near.sum(1, keepdims=True) > 0)*1.; e = sum(np.roll(near, d, a) for d, a in ((1, 2), (-1, 2), (1, 3), (-1, 3))); k = sum(np.roll(w, d, a) for d, a in ((1, 2), (-1, 2), (1, 3), (-1, 3))); near = np.where(w > 0, near, e/np.maximum(k, 1))
    if not alpha: near = near*f[:, 3:]
    F[:, :3] = np.sqrt(np.clip(near, 0, 1)); import torch; n, _ = b.film(torch.as_tensor(F)); b.report.append(f'{name:18s} {len(s)} specks, cover {o[..., 3].mean():.3f} -> {f[:, 3].mean()*cov:.3f}, color corrected by {t.round(2)}')
    m = b.material(n, (0, 0, .25, .25), 4, frames, tint=t, cover=cov, flags=LOOP | (STRAIGHT if alpha else 0)); names = kw.pop('names', (name,)); speed = kw.pop('speed', 9.)
    for q in names: b.look(q, m, 1, speed=speed, **kw)
    return m

def burst(b, names, seed, size=512):
    """Shower of sparks: fine glowing streaks from the middle."""
    o = b.orig(names[0]); g = np.random.default_rng(seed); K = 3; a = np.zeros((size, size), np.float32); x, y = grid(size); l0 = o[..., :3]@LUM; h = len(l0); X, Y = grid(h); far = np.sort(np.hypot(X, Y)[l0 > .25])[int((l0 > .25).sum()*.985)]
    for _ in range(95):
        t = g.uniform(0, 2*math.pi); L = far*g.beta(3.2, 1.5)*1.02; s0 = L*g.uniform(.0, .5); w = g.uniform(.005, .0135); bend = g.uniform(-.06, .06); u = x*math.cos(t)+y*math.sin(t); v = -x*math.sin(t)+y*math.cos(t)-bend*u*u; q = (u-s0)/(L-s0)
        e = (q > 0)*np.clip(q, 0, 1)**1.3*np.clip((1-q)*18, 0, 1); a += g.uniform(.35, 1.)*e*(1+.35*np.sin(u*g.uniform(60, 160)+t*9))*np.exp(-(v/(w*(1.4-.6*np.clip(q, 0, 1))))**2)+g.uniform(.3, 1)*np.exp(-(((u-L)/.018)**2+(v/.014)**2))
    a += .5*np.exp(-(np.hypot(x, y)/.10)**2); a = 1-np.exp(-1.5*a)
    for name in names:
        o = b.orig(name)[..., :3]; l = (o@LUM).ravel(); q = np.argsort(l); c = o.reshape(-1, 3)[q]; l = l[q]; lut = np.stack([c[np.clip(np.searchsorted(l, v)-20, 0, None):np.searchsorted(l, v)+20].mean(0) for v in np.linspace(.02, l[-40], 32)]); lut = soften(lut); lut[0] = 0; still(b, name, lerp_lut(lut, a)*np.clip(a*20, 0, 1)[..., None], np.zeros_like(a))

def stone(b, name, seed, size=128, frames=64):
    """A tumbling lump of earth or stone, turned in 64 steps."""
    import torch
    o = b.orig(name); al = o[..., 3]; r0 = math.sqrt(al.mean()*4/math.pi)*.88; q = (o[..., :3]@LUM)[al > .5]; col = o[..., :3][al > .5].mean(0); hi = np.percentile(q, 90)/max(q.mean(), .01); y, x = np.mgrid[:size*2, :size*2]; x = (x+.5)/size-1; y = (y+.5)/size-1; g = np.random.default_rng(seed)
    V = fractal((64, 64, 64), seed, 1, 14, -2.1); N = g.standard_normal((14, 3)); N /= np.linalg.norm(N, axis=1)[:, None]; off = g.uniform(.72, 1., 14); f = np.zeros((frames, 4, size, size), np.float32); ax = np.array([.5, .7, .5]); ax /= np.linalg.norm(ax); K = np.array([[0, -ax[2], ax[1]], [ax[2], 0, -ax[0]], [-ax[1], ax[0], 0]])
    def dist(p): # distance to the surface, body turned back into its own axes
        d = (p@N.T-off*r0*1.12).max(-1); i = ((p/r0*.35+.5)*64).astype(int) % 64; return np.maximum(d, np.linalg.norm(p, axis=-1)-r0*1.12)+V[i[..., 0], i[..., 1], i[..., 2]]*r0*.045
    for i in range(frames):
        t = i/frames*2*math.pi; R = np.eye(3)+math.sin(t)*K+(1-math.cos(t))*K@K; z = np.full(x.shape, 1.2)
        for _ in range(22): z -= np.clip(dist(np.stack([x, y, z], -1)@R), -.05, 1)*.75
        p = np.stack([x, y, z], -1); inside = z > -1; e = 2.2/size; n = np.stack([dist((p+np.eye(3)[k]*e)@R)-dist((p-np.eye(3)[k]*e)@R) for k in range(3)], -1); n /= np.linalg.norm(n, axis=-1, keepdims=True)+1e-9; w = (p@R)/r0; s = 1+.18*V[tuple(((w*.8+.5)*64).astype(int)[..., k] % 64 for k in range(3))]
        L = (np.clip(n@np.array([-.45, -.62, .64]), 0, 1)*hi*.95+.42)*s; A = inside*1.; b2 = lambda q: q.reshape(size, 2, size, 2).mean((1, 3)); c = b2(A); f[i, 3] = c; f[i, :3] = np.clip(col[:, None, None]*(b2(L*A)/np.maximum(c, 1e-3)), 0, 1)
    want = (o[..., :3]*al[..., None]).mean((0, 1)); t = np.clip(want/np.maximum((f[:, :3]*f[:, 3:]).mean((0, 2, 3)), 1e-6), .5, 2); f[:, :3] = np.sqrt(f[:, :3]); im = np.zeros((size*8, size*8, 4), np.float32)
    for i in range(frames): Y, X = i//8*size, i % 8*size; im[Y:Y+size, X:X+size] = f[i].transpose(1, 2, 0)
    s, r = b.place(im); b.look(name, b.material(s, (r[0], r[1], r[2]/8, r[3]/8), 8, frames, tint=t, flags=LOOP | STRAIGHT), 1, speed=40.); b.report.append(f'{name:18s} stone, cover {al.mean():.3f} -> {f[:, 3].mean():.3f}, color corrected by {t.round(2)}')

def bubbles(b, names, seed, size=512, frames=16):
    """Thin bubbles that swell and burst in a glowing haze, where the original has its blurred groups of bubbles."""
    import torch
    o = b.orig(next(iter(names))); l = o[..., :3]@LUM; h = len(l); k = np.ones(9)/9; low = np.apply_along_axis(lambda q: np.convolve(q, k, 'same'), 0, np.apply_along_axis(lambda q: np.convolve(q, k, 'same'), 1, l)); p = np.clip(low-low.max()*.12, 0, None).ravel(); p /= p.sum(); g = np.random.default_rng(seed); f = np.zeros((frames, size, size), np.float32); y, x = np.mgrid[:size, :size]
    order = [(*divmod(g.choice(h*h, p=p), h), g.choice((g.uniform(.010, .022), g.uniform(.026, .052)), p=(.55, .45)), g.uniform(0, frames), g.uniform(.7, 1)) for _ in range(420)]; order.sort(key=lambda q: q[2])
    for cy, cx, r, ph, br in order:
        cy, cx = (cy+g.random())/h*size, (cx+g.random())/h*size
        for i in range(frames):
            u = ((i+ph) % frames)/frames; R = r*size*(min(u/.7, 1)**.5 if u < .9 else 1+(u-.9)*3); fade = 1 if u < .9 else (1-u)*10
            if R < 1: continue
            a, c, d, e = [int(np.clip(v, 0, size)) for v in (cy-R-2, cy+R+3, cx-R-2, cx+R+3)]; Y, X = (y[a:c, d:e]-cy)/R, (x[a:c, d:e]-cx)/R; q = np.hypot(X, Y); z = np.sqrt(np.clip(1-q*q, 0, 1)); L = np.clip(-.42*X-.52*Y+.74*z, 0, 1)
            s = (.16+.22*L+.42*np.clip(q, 0, 1)**7+.40*np.exp(-((X+.34)**2+(Y+.42)**2)*9))*br; A = np.clip((1-q)*max(R*.18, .8), 0, 1)*fade*.8; t = f[i, a:c, d:e]; f[i, a:c, d:e] = t*(1-A)+s*A
    m = np.clip(enlarge(low, size), 0, None); n = fractal((frames, size, size), seed+7, 3, 60, -2.2); haze = m*np.exp(.34*n-.06); f = haze*(.58*l.mean()/haze.mean())+f*(.42*l.mean()/f.mean())
    f = np.clip(f/np.percentile(f, 99.8), 0, 1.2)*np.clip((1-np.maximum(*map(np.abs, grid(size))))/.03, 0, 1)
    for name, alpha in names.items():
        o = b.orig(name); A = np.clip(f*1.6, 0, 1); F = np.stack([np.sqrt(np.clip(f/1.2, 0, 1))]*3+[A], 1); want = (o[..., :3]*(o[..., 3:] if alpha else 1)).mean((0, 1)); have = float((f/1.2*(A if alpha else 1)).mean()); t = np.clip(want/have, .3, 3)
        if name == next(iter(names)): n, _ = b.film(torch.as_tensor(F.astype(np.float32)))
        b.look(name, b.material(n, (0, 0, .25, .25), 4, frames, tint=t, flags=LOOP | (STRAIGHT if alpha else 0)), 1, speed=7.); b.report.append(f'{name:18s} bubbles, light {want.round(3)} -> {(have*t).round(3)}')

def shell(b, name, size=256): # empty case of brass
    o = b.orig(name); x, y = grid(size); l = o[..., :3]; al = o[..., 3]; h = len(al); rows = np.nonzero(al.max(1) > .4)[0]; top, bot = rows[0]/h*2-1, (rows[-1]+1)/h*2-1; mid, R = (top+bot)/2, (bot-top)/2; cols = np.nonzero(al.max(0) > .4)[0]; x0, x1 = cols[0]/h*2-1, (cols[-1]+1)/h*2-1
    r = np.where(x < x0+.10, R*1.0, np.where(x < x0+.15, R*.84, np.where(x > x1-.2, R*(1-.42*np.clip((x-x1+.2)/.08, 0, 1)), R*.95))); v = (y-mid)/np.maximum(r, 1e-3); A = np.clip((1-np.abs(v))*r*size/2, 0, 1)*np.clip((x-x0)*size/2, 0, 1)*np.clip((x1-x)*size/2, 0, 1)
    row = np.stack([np.interp(v*R+mid, (np.arange(h)+.5)/h*2-1, np.where(al[:, h//4:h//2].mean(1) > .3, l[:, h//4:h//2, i].mean(1), 0)) for i in range(3)], 2); shine = 1+.25*np.exp(-((v+.05)/.12)**2)-.35*np.clip(np.abs(v)-.75, 0, 1)*4-.3*((x > x0+.10) & (x < x0+.13)); still(b, name, np.clip(row*shine[..., None], 0, 1)*A[..., None], A)

def cone(b, name, size=512): # light in the shape of a fan: brightness over the angle and over the distance as in the original, fine rays drawn anew
    o = b.orig(name)[..., :3]; h = len(o); l = o@LUM; hue = o.reshape(-1, 3).sum(0)/l.sum(); cy = np.nonzero(l.max(1) > .15)[0].max()/h*2-1+.05; x, y = grid(h); r = np.hypot(x, y-cy); th = np.arctan2(cy-y, x)/math.pi; k = (th > 0) & (r > .08); A, R = 64, 48
    i = np.minimum((np.clip(th, 0, 1)*A).astype(int), A-1); j = np.minimum((r/1.7*R).astype(int), R-1); table = np.bincount((j*A+i)[k], l[k], A*R).reshape(R, A)/np.maximum(np.bincount((j*A+i)[k], minlength=A*R).reshape(R, A), 1); angle = soften(table.sum(0)[:, None], 1)[:, 0]; far = soften(table.sum(1)[:, None], 1)[:, 0]; far[0] = max(far[:3].max(), far[0])
    x, y = grid(size); r = np.hypot(x, y-cy); th = np.arctan2(cy-y, x)/math.pi; v = np.interp(th, (np.arange(A)+.5)/A, angle)*np.interp(r/1.7, (np.arange(R)+.5)/R, far)/table.sum(); n = fractal((8, 4096), 5, 20, 1500, -.8)[0]; v = v*(1+.07*n[(np.clip(th, 0, 1)*4095).astype(int)])*np.clip((cy-y)/.06+.5, 0, 1)*np.clip((1-np.maximum(abs(x), abs(y)))/.06, 0, 1)
    still(b, name, np.clip(v, 0, None)[..., None]*hue*l.mean()/max(v.mean(), 1e-6), np.zeros((size, size)))

# Systems of the original where metal and glass fly apart, with the picture of earth and stones.
METAL = ('MammothTankExplosionDebris', 'BattleMasterTankExplosionDebris', 'OverlordExplosionDebris', 'TankStruckDebris', 'CarCrushDebris', 'BuggyNewExplosionDebris2', 'HumveeExplosionDebris', 'BarrelExplosionDebris', 'JetDebris',
         'DemoTrapDebris', 'ScudLauncherTransitionDebris', 'NukeCannonTransitionDebris', 'OverlordTransitionDebris', 'BattleMasterTransitionDebris', 'DragonTransitionDebris', 'airCarrierJetDebris1', 'airCarrierJetDebris2', 'airCarrierJetDebris3', 'MolotovGlassShatter')

def stills(b):
    for i, n in enumerate(('exlnzflar2', 'exlnzflar1', 'exlnzflar3', 'exlnzflar4', 'exlnzflar5', 'exlnzflar6', 'exlnzflar7')): flare(b, n, 30+i, 1024 if i == 0 else 512)
    ring(b, 'exshockwav', 50, 1024, rough=.75, lo=4); ring(b, 'exfirering', 52, wave=.03, lo=14); ring(b, 'exempring', 54, wave=.02, lo=14); cone(b, 'exexplo05')
    burst(b, ('exspark01', 'exspark02', 'exspark03'), 60)
    grains(b, 'exdrtexp01', 82, splinter, names=['#'+n for n in METAL]); grains(b, 'exdrtexp01', 70, rock); grains(b, 'exsmalldirtdebris', 71, rock); grains(b, 'exwater05', 72, drop); grains(b, 'exwater02', 73, drop)
    grains(b, 'exwater04', 74, drop, mist=1.); grains(b, 'exavalanche02', 75, drop, mist=1.); grains(b, 'exfireembr', 76, ember, alpha=False, big=.55, mist=1., spread=.02, speed=12.)
    grains(b, 'exsnowdebris', 77, rock, alpha=False); grains(b, 'exexplosionsparks', 78, ember, alpha=False, big=.6); flare(b, 'exfuzzydot', 79, 256); shell(b, 'exshell')
    stone(b, 'exdirtdebris', 80); stone(b, 'exdirtdebrissnow', 81); bubbles(b, {'expuddle': False, 'exoilslick': True}, 90)
