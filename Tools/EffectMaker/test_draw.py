# python test_draw.py <original game> <out.png> : only the drawn pictures, without graphics card
import sys, numpy as np, types
from PIL import Image
sys.modules['bc7'] = types.SimpleNamespace(D='cpu'); import sheets, draw; from orig import Originals
b = sheets.Book(Originals(sys.argv[1])); draw.stills(b); print('\n'.join(b.report)); im = np.concatenate([s[0][::2, ::2] for s in b.slices], 1); bg = np.float32([.42, .38, .30]); a = im[..., 3:]; Image.fromarray((np.clip(np.where(a > 0, im[..., :3]**2*a+bg*(1-a)*(a > 0), im[..., :3]**2), 0, 1)*255).astype(np.uint8)).save(sys.argv[2])
