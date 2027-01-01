# Compresses pictures to BC7 (mode 6: four channels in one block) on the graphics card.
import numpy as np, torch
D = 'cuda' if torch.cuda.is_available() else 'cpu'
W = torch.tensor([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64], device=D, dtype=torch.float32)/64

def ends(e): # 7 bits and one shared bit per end
    best = None
    for p in (0, 1):
        q = ((e-p)/2+.5).floor().clamp(0, 127); er = ((q*2+p-e)**2).sum(1); best = (er, q, torch.full_like(er, p)) if best is None else tuple(torch.where((er < best[0]).view(-1, *[1]*(a.dim()-1)), a, b) for a, b in zip((er, q, torch.full_like(er, p)), best))
    return best[1], best[2]

def encode(im, weight=(1, 1, 1, 1)): # [h, w, 4] 0..1 -> bytes
    x = torch.as_tensor(im, device=D, dtype=torch.float32).clamp(0, 1)*255; h, w, _ = x.shape; K = torch.tensor(weight, device=D, dtype=torch.float32)
    b = x.reshape(h//4, 4, w//4, 4, 4).permute(0, 2, 1, 3, 4).reshape(-1, 16, 4); m = b.mean(1, keepdim=True); d = (b-m)*K
    C = d.transpose(1, 2)@d; v = C.diagonal(dim1=1, dim2=2).sqrt()+1e-3
    for _ in range(12): v = (C@v[..., None])[..., 0]; v = v/(v.norm(dim=1, keepdim=True)+1e-9)
    t = (d*v[:, None]).sum(2); lo, hi = t.amin(1), t.amax(1); e0 = m[:, 0]+v*lo[:, None]/K; e1 = m[:, 0]+v*hi[:, None]/K; best = None
    for _ in range(4):
        q0, p0 = ends(e0.clamp(0, 255)); q1, p1 = ends(e1.clamp(0, 255)); a = q0*2+p0[:, None]; c = q1*2+p1[:, None]; ax = (c-a)*K
        t = ((b-a[:, None])*K*ax[:, None]).sum(2)/(ax*ax).sum(1).clamp(min=1e-6)[:, None]; ix = (t.clamp(0, 1)[..., None]-W).abs().argmin(-1); f = W[ix][..., None]
        er = (((a[:, None]*(1-f)+c[:, None]*f-b)*K)**2).sum((1, 2)); now = (er, q0, q1, p0, p1, ix)
        best = now if best is None else tuple(torch.where((er < best[0]).view(-1, *[1]*(y.dim()-1)), y, z) for y, z in zip(now, best))
        f = f[..., 0]; u = 1-f; A, B, E = (u*u).sum(1), (u*f).sum(1), (f*f).sum(1); X = (u[..., None]*b).sum(1); Y = (f[..., None]*b).sum(1); z = A*E-B*B; ok = z.abs() > 1e-3; z = torch.where(ok, z, torch.ones_like(z))[:, None]
        e0 = torch.where(ok[:, None], (X*E[:, None]-Y*B[:, None])/z, e0); e1 = torch.where(ok[:, None], (Y*A[:, None]-X*B[:, None])/z, e1)
    _, q0, q1, p0, p1, ix = [t.long() for t in best]; s = ix[:, 0] > 7; S = s[:, None]
    q0, q1 = torch.where(S, q1, q0), torch.where(S, q0, q1); p0, p1 = torch.where(s, p1, p0), torch.where(s, p0, p1); ix = torch.where(S, 15-ix, ix)
    q0, q1, p0, p1, ix = [t.cpu().numpy().astype(np.uint64) for t in (q0, q1, p0, p1, ix)]; U = np.uint64
    l = np.full(len(q0), 64, U); pos = 7
    for i in range(4):
        for q in (q0, q1): l |= q[:, i] << U(pos); pos += 7
    l |= p0 << U(63); h = p1.copy(); pos = 1
    for i in range(16): h |= ix[:, i] << U(pos); pos += 3 if i == 0 else 4
    o = np.empty((len(l), 2), '<u8'); o[:, 0] = l; o[:, 1] = h; return o.tobytes()

def decode(data, w, h): # only what encode writes
    o = np.frombuffer(data, '<u8').reshape(-1, 2); U = np.uint64; l, g = o[:, 0], o[:, 1]; pos = 7; e = np.zeros((len(o), 2, 4))
    for i in range(4):
        for k in range(2): e[:, k, i] = ((l >> U(pos)) & U(127)).astype(float)*2; pos += 7
    e[:, 0] += ((l >> U(63)) & U(1)).astype(float)[:, None]; e[:, 1] += (g & U(1)).astype(float)[:, None]; pos = 1; ix = np.zeros((len(o), 16), int)
    for i in range(16): n = 3 if i == 0 else 4; ix[:, i] = ((g >> U(pos)) & U((1 << n)-1)).astype(int); pos += n
    f = W.cpu().numpy()[ix][..., None]; b = e[:, None, 0]*(1-f)+e[:, None, 1]*f; return (b.reshape(h//4, w//4, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(h, w, 4)/255).astype(np.float32)

if __name__ == '__main__':
    y, x = np.mgrid[:256, :256]/255.; t = np.stack([x, y, (x+y)/2, .5+.5*np.sin(x*9)*np.cos(y*7)], 2); print('error', np.abs(decode(encode(t), 256, 256)-t).mean()*255, 'of 255')
