"""Compares the bones of the models in packs with those of the original game: bones.py <folder of the original game> <file.pack>...
The simulation reads places from the models (docks, exits, muzzles). A player with a pack and one without it have different places if a bone is
missing or somewhere else, and then the match is not the same for both. Exit code: number of models with such bones."""
import glob, os, re, struct, sys

# names that the code or the ini files of the game use for places in the simulation
LOGIC = re.compile(r'^(DOCK|EXIT|SPAWN|WEAPON|FIRE|TURRET|MUZZLE|BARREL|LAUNCH|ROPE|PARA|DROP|RALLY|DOOR|HEAL|RUNWAY|PARK|HANGAR|PREP|TAXI|FX|SMOKE|BONE|STATION|FLARE|GARRISON|MISSILE)', re.I)

def archive(path):
    with open(path, 'rb') as f: data = f.read()
    files = {}
    if data[:4] not in (b'BIGF', b'BIG4'): return files
    at = 16
    for _ in range(struct.unpack('>I', data[8:12])[0]):
        start, size = struct.unpack('>II', data[at:at + 8]); end = data.index(b'\0', at + 8)
        files[data[at + 8:end].decode('latin1').lower().replace('/', '\\')] = (path, start, size); at = end + 1
    return files

def read(entry):
    with open(entry[0], 'rb') as f: f.seek(entry[1]); return f.read(entry[2])

def chunks(data, at=0, end=None):
    end = len(data) if end is None else end
    while at + 8 <= end:
        kind, size = struct.unpack('<II', data[at:at + 8]); size &= 0x7FFFFFFF
        yield kind, at + 8, min(at + 8 + size, end); at += 8 + size

def text(raw): return raw.split(b'\0')[0].decode('latin1').upper()

def model(data):
    """(own skeleton {name: (parent, translation, rotation)}, name of the skeleton, sub objects {name: bone number}, animations)"""
    bones, order, skeleton, objects, animations = None, [], None, {}, []
    for kind, a, b in chunks(data):
        if kind == 0x100: # HIERARCHY
            bones = {}
            for k, c, d in chunks(data, a, b):
                if k == 0x101: skeleton = text(data[c + 4:c + 20])
                elif k == 0x102:
                    for i in range(c, d - 59, 60):
                        name = text(data[i:i + 16]); parent, = struct.unpack('<I', data[i + 16:i + 20]); v = struct.unpack('<10f', data[i + 20:i + 60])
                        order.append(name); bones.setdefault(name, (order[parent] if parent < len(order) else '', v[:3], v[6:10]))
        elif kind == 0x700: # HLOD
            for k, c, d in chunks(data, a, b):
                if k == 0x701: skeleton = text(data[c + 24:c + 40])
                elif k == 0x702:
                    for k2, e, f in chunks(data, c, d):
                        if k2 == 0x704: number, = struct.unpack('<I', data[e:e + 4]); objects[text(data[e + 4:e + 36]).split('.')[-1]] = number
        elif kind in (0x200, 0x280): animations.append(kind)
    return bones, skeleton, objects, animations

def main():
    root, packs = sys.argv[1], sys.argv[2:]
    original = {}
    for path in sorted(glob.glob(root + '/**/*.big', recursive=True), key=lambda p: ('ZH' in os.path.basename(p).upper(), p)): # those of Zero Hour win
        original.update({k: v for k, v in archive(path).items() if k.endswith('.w3d')})
    bad = 0
    for pack in packs:
        models = {k: v for k, v in archive(pack).items() if k.endswith('.w3d')}
        print(f'{os.path.basename(pack)}: {len(models)} models')
        for name, entry in sorted(models.items()):
            if name not in original: print(f'  {os.path.basename(name)}: new name'); continue
            new, old = model(read(entry)), model(read(original[name])); lines = []
            if new[1] != old[1]: lines.append(f'skeleton {old[1]} -> {new[1]}')
            if (new[0] is None) != (old[0] is None): lines.append(f'own skeleton: {old[0] is not None} -> {new[0] is not None}')
            if new[3] != old[3]: lines.append(f'animations {len(old[3])} -> {len(new[3])}')
            if new[0] is not None and old[0] is not None:
                for bone, (parent, place, turn) in old[0].items():
                    mark = '!' if LOGIC.match(bone) else ' '
                    if bone not in new[0]: lines.append(f'{mark} {bone} is missing'); continue
                    p, t, r = new[0][bone]; far = max(abs(x - y) for x, y in zip(place, t)); turned = min(max(abs(x - y) for x, y in zip(turn, r)), max(abs(x + y) for x, y in zip(turn, r)))
                    if far != 0 or turned != 0 or p != parent: lines.append(f'{mark} {bone} moved {far:.5f} turned {turned:.5f}' + (f' parent {parent} -> {p}' if p != parent else ''))
                more = [b for b in new[0] if b not in old[0]]
                lines += [f"{'!' if LOGIC.match(b) else ' '} {b} is new" for b in more]
            if lines: bad += 1; print(f'  {os.path.basename(name)} ({len(old[0] or ())} bones)'); print('\n'.join('      ' + l for l in lines[:40]))
            else: print(f'  {os.path.basename(name)}: {len(old[0] or ())} bones, the same')
    print(f'{bad} models with other bones'); return bad

sys.exit(min(main(), 255))
