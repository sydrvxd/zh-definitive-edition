"""Packs the own menus, effects and pictures into Core.pack: make_core_pack.py <assets folder> <output>. Needs Pillow."""
import os, struct, sys
from PIL import Image

assets, out = sys.argv[1:3]
files = {}
core = os.path.join(assets, 'core')
for folder, _, names in os.walk(core):
    for name in names:
        path = os.path.join(folder, name)
        with open(path, 'rb') as f:
            files[os.path.relpath(path, core).replace('/', '\\')] = f.read()

# Textures need sides that are a power of two; the pictures lie in the upper left part.
for name in sorted(os.listdir(os.path.join(assets, 'pictures'))):
    image = Image.open(os.path.join(assets, 'pictures', name))
    has_alpha = image.mode == 'RGBA'
    side = lambda n: 1 << (n - 1).bit_length()
    full = Image.new(image.mode, (side(image.width), side(image.height)))
    full.paste(image, (0, 0))
    bands = full.split()
    pixels = Image.merge(image.mode, (bands[2], bands[1], bands[0]) + bands[3:]).transpose(Image.FLIP_TOP_BOTTOM).tobytes()
    header = struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, full.width, full.height, 32 if has_alpha else 24, 8 if has_alpha else 0)
    files['Art\\Textures\\Own' + os.path.splitext(name)[0] + '.tga'] = header + pixels

entries = sorted(files.items(), key=lambda x: x[0].lower())
start = 16 + sum(9 + len(name) for name, _ in entries)
index, position = b'', start
for name, data in entries:
    index += struct.pack('>II', position, len(data)) + name.encode('ascii') + b'\0'
    position += len(data)
with open(out, 'wb') as f:
    f.write(b'BIGF' + struct.pack('<I', position) + struct.pack('>II', len(entries), start) + index)
    for _, data in entries:
        f.write(data)
