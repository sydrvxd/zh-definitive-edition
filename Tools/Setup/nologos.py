# Takes the logos of EA and of the original game out of a copy of Pictures.pack: python nologos.py <Pictures.pack> <new file>
# With --check <Pictures.pack> it only looks whether they are gone.
# The rules of EA for mods allow its pictures in a mod, but not its logos and trademarks. The game shows its own logo, these parts of the sheets are not used.
import shutil, struct, sys

# sheet: rectangles in pixels of the sheet with 2048 x 2048
LOGOS = {
    'scshelluserinterface512_001.tga': [(40, 1600, 672, 1812)],
    'scshelluserinterface512_006.dds': [(1592, 328, 1872, 608)],
    'scsmshelluserinterface512_001.tga': [(88, 0, 1400, 484)],
}

def entries(file):
    head = file.read(16)
    count, size = struct.unpack('>II', head[8:16])
    data, at = file.read(size), 0
    for _ in range(count):
        offset, length = struct.unpack('>II', data[at:at + 8])
        end = data.index(b'\0', at + 8)
        yield data[at + 8:end].decode('latin1').replace('/', '\\').split('\\')[-1].lower(), offset, length
        at = end + 1

def unpack_lines(data, at, count, pixel):
    out = bytearray()
    while len(out) < count * pixel:
        kind = data[at]
        at += 1
        if kind & 0x80:
            out += data[at:at + pixel] * (kind - 127)
            at += pixel
        else:
            out += data[at:at + (kind + 1) * pixel]
            at += (kind + 1) * pixel
    return out

def pack_line(line, pixel):
    out, pixels, at = bytearray(), [line[i:i + pixel] for i in range(0, len(line), pixel)], 0
    while at < len(pixels):
        run = 1
        while at + run < len(pixels) and run < 128 and pixels[at + run] == pixels[at]:
            run += 1
        if run > 1:
            out.append(127 + run)
            out += pixels[at]
        else:
            while at + run < len(pixels) and run < 128 and (at + run + 1 >= len(pixels) or pixels[at + run] != pixels[at + run + 1]):
                run += 1
            out.append(run - 1)
            out += b''.join(pixels[at:at + run])
        at += run
    return out

def clear_tga(data, areas):
    width, height, bits = struct.unpack('<HHB', data[12:17])
    assert data[2] in (2, 10) and (width, height) == (2048, 2048), 'not a picture of 2048 x 2048'
    start, pixel, top_down = 18 + data[0], bits // 8, data[17] & 0x20
    raw = unpack_lines(data, start, width * height, pixel) if data[2] == 10 else data[start:start + width * height * pixel]
    for left, top, right, bottom in areas:
        for y in range(top, bottom):
            line = (y if top_down else height - 1 - y) * width * pixel
            raw[line + left * pixel:line + right * pixel] = bytes((right - left) * pixel)
    if data[2] == 10:
        raw = b''.join(pack_line(bytes(raw[i:i + width * pixel]), pixel) for i in range(0, len(raw), width * pixel))
    assert start + len(raw) <= len(data), 'the picture became longer'
    data[start:] = raw + bytes(len(data) - start - len(raw)) # same length, so that nothing else in the pack moves

def clear_dds(data, areas):
    height, width = struct.unpack('<II', data[12:20])
    levels = struct.unpack('<I', data[28:32])[0]
    assert data[84:88] == b'DXT5' and (width, height) == (2048, 2048), 'not a DXT5 picture of 2048 x 2048'
    start = 128
    for level in range(levels):
        columns, rows = max(1, (width >> level) + 3 >> 2), max(1, (height >> level) + 3 >> 2)
        for area in areas:
            left, top, right, bottom = ((v >> level) >> 2 for v in area)
            for y in range(top, min(rows, max(bottom, top + 1))):
                line = start + y * columns * 16
                data[line + left * 16:line + max(right, left + 1) * 16] = bytes((max(right, left + 1) - left) * 16)
        start += columns * rows * 16

def clear(name, data):
    (clear_tga if name.endswith('.tga') else clear_dds)(data, LOGOS[name])
    return data

def main():
    check = sys.argv[1] == '--check'
    source, target = (sys.argv[2], sys.argv[2]) if check else sys.argv[1:]
    if not check:
        shutil.copyfile(source, target)
    found, logos = set(), []
    with open(target, 'rb' if check else 'r+b') as file:
        for name, offset, length in list(entries(file)):
            if name not in LOGOS:
                continue
            found.add(name)
            file.seek(offset)
            data = file.read(length)
            clean = bytes(clear(name, bytearray(data)))
            if clean != data:
                logos.append(name)
                if not check:
                    file.seek(offset)
                    file.write(clean)
    if found != set(LOGOS):
        sys.exit('These sheets were not found: ' + ', '.join(set(LOGOS) - found))
    if check and logos:
        sys.exit('There are still logos in ' + ', '.join(logos))
    print('no logos' if check else 'logos removed from %d sheets' % len(logos))

main()
