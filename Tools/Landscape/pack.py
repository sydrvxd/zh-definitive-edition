"""Definitive Edition: python pack.py GROUND TREES ROADS Landscape.pack   puts what ground.py, trees.py and roads.py have made into a pack (BIG file):
Art\\Ground\\<file>, Art\\Trees\\<file>, Art\\Textures\\<road>_nrm.dds"""
import os, struct, sys
ground, trees, roads, out = sys.argv[1:5]
entries = [('Art\\Ground\\' + n, os.path.join(ground, n)) for n in sorted(os.listdir(ground)) if n.endswith('.dds') or n == 'ground.txt']
entries += [('Art\\Trees\\' + n, os.path.join(trees, n)) for n in sorted(os.listdir(trees)) if n.endswith(('.dds', '.tre'))]
entries += [('Art\\Textures\\' + n, os.path.join(roads, n)) for n in sorted(os.listdir(roads)) if n.endswith('_nrm.dds')]
head = 16 + sum(8 + len(n) + 1 for n, _ in entries); at = head; table = b''
for n, p in entries: size = os.path.getsize(p); table += struct.pack('>II', at, size) + n.encode('latin1') + b'\0'; at += size
with open(out + '.new', 'wb') as f:
    f.write(b'BIGF' + struct.pack('<I', at) + struct.pack('>II', len(entries), head) + table)
    for _, p in entries: f.write(open(p, 'rb').read())
os.replace(out + '.new', out); print(len(entries), 'files', at >> 20, 'MB')
