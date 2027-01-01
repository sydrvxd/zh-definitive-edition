# python look.py <folder> <name> [out.png] : some frames of a sheet, lit from the upper left, on two backgrounds
import sys, numpy as np
from PIL import Image
def ramp(h): # colour of fire
    h = h[..., None]; return np.clip(np.concatenate([1.35*h**.55*(h > 0), 1.05*h**1.35, .75*h**3.2], -1), 0, 1.6)
def comp(f, sun=(-.55, .75, .35), col=(1, .95, .85), amb=.38, albedo=(.62, .60, .58), bg=(.42, .38, .30), glow=1.):
    r, l, u, d, fr, b, a, g = [f[i].astype(np.float32) for i in range(8)]; x, z, y = sun
    k = (r if x > 0 else l)*abs(x)**2+(u if z > 0 else d)*abs(z)**2+(fr if y > 0 else b)*abs(y)**2
    L = (k[..., None]*np.array(col)*1.05+amb*(.55+.45*u[..., None])*np.array([.85, .95, 1.1]))*np.array(albedo); a = np.clip(a, 0, 1)[..., None]
    return np.clip(L*a+np.array(bg)*(1-a)+ramp(np.clip(g, 0, 1.5))*glow, 0, 1)
if __name__ == '__main__':
    d, n = sys.argv[1:3]; z = np.load(f'{d}/{n}.npz'); f = z['f'].astype(np.float32); f[:, 7] /= max(np.percentile(f[:, 7], 99.8), 1e-6); N = len(f); c = 8; ids = np.linspace(0, N-1, 24).astype(int)
    rows = [np.concatenate([comp(f[i], albedo=(.62,.6,.58) if r < 2 else (.16,.15,.14), bg=(.42,.38,.30) if r != 1 else (.20,.26,.16)) for i in ids[r*c:r*c+c]], 1) for r in range(3)]
    im = Image.fromarray((np.concatenate(rows, 0)*255).astype(np.uint8)); im.save(sys.argv[3] if len(sys.argv) > 3 else f'{d}/{n}.png')
    m = z['m']; print(n, f.shape, 'cover', f[:, 6].mean((1, 2))[::12].round(2), 'edge', max(f[:, 6, :3].max(), f[:, 6, :, :3].max(), f[:, 6, -3:].max(), f[:, 6, :, -3:].max()), 'glow', f[:, 7].max().round(2), 'motion', np.abs(m).max((1, 2, 3))[::16].round(3))
