import torch,torch.nn as nn,torch.nn.functional as F,numpy as np,time,sys
torch.manual_seed(0); D='cuda'; T=float(sys.argv[1]) if __name__=='__main__' else 0
X=torch.from_numpy(np.load('F:/ZH-LAN-Build/sr/x2.npy')).permute(0,3,1,2)
class RDB(nn.Module):
    def __init__(s,c=40,g=20):
        super().__init__(); s.a=nn.Conv2d(c,g,3,1,1); s.b=nn.Conv2d(c+g,g,3,1,1); s.d=nn.Conv2d(c+2*g,c,3,1,1)
    def forward(s,x):
        a=F.leaky_relu(s.a(x),.2); b=F.leaky_relu(s.b(torch.cat((x,a),1)),.2); return x+.2*s.d(torch.cat((x,a,b),1))
class Net(nn.Module): # 4x
    def __init__(s,c=40,n=10):
        super().__init__(); s.h=nn.Conv2d(3,c,3,1,1); s.m=nn.Sequential(*[RDB(c) for _ in range(n)],nn.Conv2d(c,c,3,1,1)); s.u=nn.Conv2d(c,c*4,3,1,1); s.v=nn.Conv2d(c,c*4,3,1,1); s.t=nn.Sequential(nn.Conv2d(c,c,3,1,1),nn.LeakyReLU(.2),nn.Conv2d(c,3,3,1,1))
    def forward(s,x):
        f=s.h(x); f=f+s.m(f); f=F.leaky_relu(F.pixel_shuffle(s.u(f),2),.2); f=F.leaky_relu(F.pixel_shuffle(s.v(f),2),.2); return s.t(f)+F.interpolate(x,scale_factor=4,mode='bilinear',align_corners=False)
class Disc(nn.Module):
    def __init__(s,c=48):
        super().__init__(); sn=nn.utils.parametrizations.spectral_norm; L=[]; i=3
        for o,st in ((c,1),(c,2),(2*c,1),(2*c,2),(4*c,1),(4*c,2),(4*c,1)): L+=[sn(nn.Conv2d(i,o,3,st,1)),nn.LeakyReLU(.2)]; i=o
        s.n=nn.Sequential(*L,nn.Conv2d(i,1,3,1,1))
    def forward(s,x): return s.n(x)
def degrade(h): # what the artists did: reduce, sharpen; plus the 16 bit colors and compression of the textures
    B=h.shape[0]; k=np.random.rand()
    if k<.45: l=F.interpolate(h,scale_factor=.25,mode='bicubic',antialias=True,align_corners=False)
    elif k<.8: l=F.avg_pool2d(h,4)
    else: l=F.interpolate(F.avg_pool2d(h,2),scale_factor=.5,mode='bilinear',align_corners=False)
    b=F.avg_pool2d(F.pad(l,(1,1,1,1),mode='reflect'),3,1); l=l+(l-b)*torch.rand(B,1,1,1,device=D)*.45
    l=l+torch.randn_like(l)*torch.rand(B,1,1,1,device=D)*.025
    if np.random.rand()<.5: l=torch.round(l.clamp(0,1)*31)/31
    return l.clamp(0,1)
def batch(n=24,s=128):
    i=torch.randint(0,len(X),(n,)); y,x=np.random.randint(0,193-s,2); h=X[i][:,:,y:y+s,x:x+s].to(D,non_blocking=True).float()/255
    if np.random.rand()<.5: h=h.flip(3)
    if np.random.rand()<.5: h=h*(0.8+.4*torch.rand(n,3,1,1,device=D)); h=h.clamp(0,1)
    return h
def grad(a): return a[...,1:]-a[...,:-1],a[...,1:,:]-a[...,:-1,:]
if __name__=='__main__':
    G=Net().to(D,memory_format=torch.channels_last); C=Disc().to(D); og=torch.optim.AdamW(G.parameters(),4e-4,betas=(.9,.99)); oc=torch.optim.AdamW(C.parameters(),1e-4,betas=(.9,.99))
    ema={k:v.clone() for k,v in G.state_dict().items()}; t0=time.time(); n=0; part=.6
    while True:
        p=(time.time()-t0)/T
        if p>1: break
        for q in og.param_groups: q['lr']=4e-4 if p<part else 1.5e-4*(1-.8*(p-part)/(1-part))
        h=batch(); l=degrade(h)
        with torch.autocast('cuda',dtype=torch.bfloat16): s=G(l)
        s=s.float(); L=(s-h).abs().mean()+.5*sum((a-b).abs().mean() for a,b in zip(grad(s),grad(h)))
        if p>part:
            with torch.autocast('cuda',dtype=torch.bfloat16): r=C(h).float(); f=C(s).float()
            L=L+.006*F.softplus(-(f-r.mean().detach())).mean()
        og.zero_grad(); L.backward(); nn.utils.clip_grad_norm_(G.parameters(),1.); og.step()
        if p>part:
            with torch.autocast('cuda',dtype=torch.bfloat16): r=C(h).float(); f=C(s.detach()).float()
            LC=(F.softplus(-(r-f.mean()))+F.softplus(f-r.mean())).mean()/2; oc.zero_grad(); LC.backward(); oc.step()
        n+=1
        with torch.no_grad():
            for k,v in G.state_dict().items(): ema[k].lerp_(v,1-min(.999,(1+n)/(10+n)))
        if n%500==0: print(n,round(p,2),round(L.item(),4),flush=True)
        if n==1 or (p>part and not hasattr(G,'saved')):
            if p>part: G.saved=1; torch.save(ema,'smooth3.pt')
    torch.save(ema,'sharp3.pt'); print('ok',n,sum(v.numel() for v in G.parameters()))
