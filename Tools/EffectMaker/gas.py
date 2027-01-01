# Simulated smoke, dust and fire: python gas.py <folder> [name ...]   writes <folder>/<name>.npz: frames [n, 8, h, w], motion [n, 2, h/4, w/4]
import sys, os, time, math, numpy as np, torch, torch.nn.functional as F
from fluid import *
S = 256

def fit(img, size=S): # the picture of the camera in the size of one frame
    return F.interpolate(img[None], (size, size), mode='bicubic', align_corners=False, antialias=True)[0].clamp(min=0) if img.shape[-1] != size else img

class Film:
    def __init__(s): s.f, s.m = [], []
    def shot(s, img, mv, dt): # mv: cells per time unit -> parts of the frame until the next frame
        w = img.shape[-1]; s.f.append(fit(img).half().cpu().numpy()); m = F.avg_pool2d(mv[None], max(1, w//64))[0]
        m = F.interpolate(m[None], (S//4, S//4), mode='bilinear', align_corners=False)[0]*torch.tensor([1., -1.], device=D).view(2, 1, 1)*dt/w; s.m.append(m.half().cpu().numpy())
    def save(s, path): np.savez(path, f=np.stack(s.f), m=np.stack(s.m))

def ball(R, r, w): return ((r-R)/w+.5).clamp(0, 1)**1.5 # 1 inside, soft edge

def roll(out, name, seed, frames=64, n=(256, 144, 256), r=.56, rough=.34, lump=(2, 14), soft=.30, feed=.015, speed=1.5, rise=.5, eps=.25, sigma=.05, light=.035, sub=2, warm=70):
    """Soft smoke that keeps rolling in itself and always has the same size: as much gas as gets lost at the edge grows again inside."""
    f = Fluid(n, seed); z, y, x = grid(n); R = torch.sqrt(x**2+(y*1.3)**2+z**2); keys = 2+frames//16; edge = ball(R, .84, .25)
    lumps = [noise(n, *lump, seed*100+i, -1.5) for i in range(keys)]
    push = [f.curl(noise(n, 1.6, 7, seed*100+60+i, -1.4, 3)*n[0]/30) for i in range(keys)]; push = [p/p.std() for p in push]
    mix = lambda q, u: q[int(u)]*math.cos((u % 1)*math.pi/2)+q[int(u)+1]*math.sin((u % 1)*math.pi/2)
    def shape(u): l = mix(lumps, u); return ((r-R+rough*l)/soft+.5).clamp(0, 1)*(.65+.45*l).clamp(.08, 1.8)
    f.q['d'] = shape(0.); film = Film(); f.v = speed*push[0]*edge; f.project(); total = warm+frames*sub
    up = torch.stack([x*0, y*0, rise*(torch.exp(-(x**2+y**2)*5)-.35)*edge])
    for k in range(total):
        u = k/total*(keys-1.02); now = f.v[:, R < .8].std()
        f.step(1., force=(mix(push, u)+up)*.16*speed*edge*(speed/now).clamp(.2, 2)-f.v*(.05+.5*(1-edge)), eps=eps)
        d = f.q['d']; f.q['d'] = ((d+feed*(shape(u)-d))*(.88+.12*edge)).clamp(0, 2)
        if k >= warm and (k-warm) % sub == 0:
            img, mv = camera(f.q['d']*edge, None, f.v, sigma=sigma, light=light); film.shot(img, mv, sub)
    film.save(f'{out}/{name}.npz')

def billow(out, name, seed, frames=64, n=(256, 160, 256), r=.60, rough=1.3, lump=(3, 22), seam=.35, churn=1.2, eps=.25, sigma=.06, light=.045, warm=12, dt=.8, heat=None, holes=0., drag=.02):
    """Dense smoke or burning gas with clear billows, slowly turning inside out. Only the early time, before everything is mixed."""
    f = Fluid(n, seed); z, y, x = grid(n); R = torch.sqrt(x**2+(y*1.25)**2+z**2); edge = ball(R, .88, .2)
    w = noise(n, *lump, seed+1, -1.7); w2 = noise(n, 2, 6, seed+2, -1.5); fine = noise(n, 4, 40, seed+4, -1.3)
    d = ((r*(1+seam*.33*w2)-R+.10*rough*w)/.10).clamp(0, 1)*(.75+.25*fine).clamp(.2, 1.6)
    if holes: d = d*(1-holes*(1.6*noise(n, 3, 24, seed+5, -1.4).abs()).clamp(0, 1))
    f.q['d'] = d
    if heat: f.q['h'] = (d*(1.1-R/r*.9+.35*noise(n, 2, 12, seed+6, -1.5)).clamp(0, 1.4))**heat
    swirl = f.curl(noise(n, 1.5, 4, seed+3, -1.2, 3)*n[0]/20); f.v = churn*swirl/swirl.std()*torch.exp(-(R/r/1.25)**4); f.project()
    stir = [f.curl(noise(n, 3, 10, seed+20+i, -1.5, 3)*n[0]/40) for i in range(5)]; stir = [q/q.std() for q in stir]; film = Film()
    for k in range(warm+frames):
        if k >= warm: img, mv = camera(f.q['d']*edge, f.q['h']*edge if heat else None, f.v, sigma=sigma, light=light); film.shot(img, mv, dt)
        u = k/(warm+frames)*3.999; j = int(u); a = u-j
        f.step(dt, force=(stir[j]*(1-a)+stir[j+1]*a)*.05*churn*edge-f.v*(drag+.6*(1-edge)), eps=eps)
    film.save(f'{out}/{name}.npz')

if __name__ == '__main__':
    out = sys.argv[1]; os.makedirs(out, exist_ok=True); want = sys.argv[2:]
    todo = dict(
        cloud=lambda: roll(out, 'cloud', 3), cloud2=lambda: roll(out, 'cloud2', 8, lump=(1.6, 12)),       # soft smoke and dust, the most frequent picture
        haze=lambda: roll(out, 'haze', 4, r=.60, rough=.2, soft=.5, sigma=.03, light=.02, eps=.12),
        puff=lambda: billow(out, 'puff', 11), puff2=lambda: billow(out, 'puff2', 47),                    # dense, with clear billows
        fire=lambda: billow(out, 'fire', 71, heat=1.6, churn=1.5, seam=.45), fire2=lambda: billow(out, 'fire2', 83, heat=1.6, churn=1.5, seam=.45),
        web=lambda: billow(out, 'web', 12, r=.62, heat=1.4, holes=.95, churn=1.8, eps=.4, rough=2., sigma=.04, lump=(3, 18), warm=22))
    for k, f in todo.items():
        if not want or k in want: t = time.time(); f(); torch.cuda.empty_cache(); print(k, round(time.time()-t, 1), 's', round(torch.cuda.max_memory_allocated()/2**30, 1), 'GB', flush=True)
