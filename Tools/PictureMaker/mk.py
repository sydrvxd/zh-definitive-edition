# weights and names for the program: python mk.py weights.pt
import torch,sys,struct,numpy as np
g=torch.load(sys.argv[1],map_location='cpu'); o=b''
for k,v in g.items(): # order of the layers = order of use: h, blocks, tail, u, v, t
    a=v.float().numpy().ravel(); s=float(np.abs(a).max())/32767; o+=struct.pack('<if',a.size,s)+np.round(a/s).astype('<i2').tobytes()
open('weights.bin','wb').write(o); print(list(g)[:4],list(g)[-10:],len(o))
N=[x for x in open('../sr/names.txt').read().split('\n') if x.lower()!='sctempdefaultcommand']
open('names.h','w').write('static const char* const NAMES[] = {\n'+''.join('\t"%s",\n'%x for x in N)+'};\n'); print(len(N))
open('pictures.rc','w').write('WEIGHTS RCDATA "weights.bin"\n')
