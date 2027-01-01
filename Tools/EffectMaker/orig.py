# Reads the particle pictures of the installed original game, only to measure them: how much they cover, how bright they are, which colors they have.
import glob, os, struct, io, sys, numpy as np
from PIL import Image

def archives(folder):
    out = {}
    for path in sorted(glob.glob(os.path.join(folder, '**', '*.big'), recursive=True), key=lambda p: (os.path.basename(p).lower().endswith('zh.big'), p)):
        with open(path, 'rb') as f:
            if f.read(4) not in (b'BIGF', b'BIG4'): continue
            f.read(4); n, _ = struct.unpack('>II', f.read(8))
            for _ in range(n):
                o, s = struct.unpack('>II', f.read(8)); name = b''
                while (c := f.read(1)) not in (b'\0', b''): name += c
                name = name.decode('latin-1').lower()
                if name.startswith('art\\textures\\ex'): out.setdefault(name, (path, o, s)) if not os.path.basename(path).lower().endswith('zh.big') else out.__setitem__(name, (path, o, s))
    return out

class Originals:
    def __init__(s, folder): s.files = archives(folder)
    def __call__(s, name): # rgba 0..1
        for e in ('.dds', '.tga'):
            if (k := 'art\\textures\\'+name+e) in s.files:
                p, o, n = s.files[k]
                with open(p, 'rb') as f: f.seek(o); im = Image.open(io.BytesIO(f.read(n)))
                return np.asarray(im.convert('RGBA')).astype(np.float32)/255
        raise KeyError(name)
