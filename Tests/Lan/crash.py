# crash.py file.dmp [folder with ZHDefinitive.exe and .pdb] : shows where the game crashed (function, source line and the calls before it).
# Dumps are in the folder CrashDumps of the user data. The program and its .pdb must be from the same build as the dump. Needs only Windows and Python.
import ctypes as C, struct, sys, os
from ctypes import wintypes as W

def main(path, folder):
    data = open(path, 'rb').read()
    sig, ver, count, directory = struct.unpack_from('<4sIII', data)
    if sig != b'MDMP': raise SystemExit('no dump')
    streams = {}
    for i in range(count):
        kind, size, rva = struct.unpack_from('<III', data, directory + 12 * i)
        streams[kind] = (size, rva)
    memory = []  # start, size, position in the file
    if 5 in streams:
        rva = streams[5][1]; n, = struct.unpack_from('<I', data, rva)
        memory += [struct.unpack_from('<QII', data, rva + 4 + 16 * i) for i in range(n)]
    if 9 in streams:
        rva = streams[9][1]; n, pos = struct.unpack_from('<QQ', data, rva)
        for i in range(n):
            start, size = struct.unpack_from('<QQ', data, rva + 16 + 16 * i); memory.append((start, size, pos)); pos += size
    memory.sort()
    def read(address, size):
        size0 = size
        for start, length, pos in memory:
            if start <= address < start + length:
                size = min(size, start + length - address); return data[pos + address - start:pos + address - start + size]
        for base, size, name in modules:  # small dumps do not have the code, that comes from the file
            if base <= address < base + size:
                if base not in images:
                    images[base] = []; own = os.path.join(folder, os.path.basename(name)); own = own if os.path.exists(own) else name
                    if os.path.exists(own):
                        raw = open(own, 'rb').read(); pe, = struct.unpack_from('<I', raw, 60); n, = struct.unpack_from('<H', raw, pe + 6); opt, = struct.unpack_from('<H', raw, pe + 20)
                        images[base] = [struct.unpack_from('<IIII', raw, pe + 24 + opt + 40 * i + 8) + (raw,) for i in range(n)]
                for vsize, start, length, pos, raw in images[base]:
                    if start <= address - base < start + length: return raw[pos + address - base - start:][:size and min(size0, start + length - address + base)]
        return b''
    modules = []; images = {}
    rva = streams[4][1]; n, = struct.unpack_from('<I', data, rva)
    for i in range(n):
        base, size, check, stamp, name = struct.unpack_from('<QIIII', data, rva + 4 + 108 * i)
        length, = struct.unpack_from('<I', data, name); modules.append((base, size, data[name + 4:name + 4 + length].decode('utf-16le')))
    _, exc = streams[6]
    thread, _, code, flags, rec, address, numpar, _ = struct.unpack_from('<IIIIQQII', data, exc)
    pars = struct.unpack_from('<15Q', data, exc + 40); ctxsize, ctxrva = struct.unpack_from('<II', data, exc + 160)
    room = C.create_string_buffer(8192); context = (C.c_char * 4096).from_address(C.addressof(room) + 15 & ~15)  # must be aligned
    C.memmove(context, data[ctxrva:ctxrva + ctxsize], min(ctxsize, 4096))
    reg = lambda offset: struct.unpack_from('<Q', context.raw, offset)[0]
    print(f'{os.path.basename(path)}: exception {code:08X} at {address:X}' + (f', {"writes" if pars[0] == 1 else "runs" if pars[0] == 8 else "reads"} address {pars[1]:X}' if code == 0xC0000005 else ''))

    dbg = C.WinDLL('dbghelp'); proc = C.c_void_p(0x1234); Q = C.c_uint64
    dbg.SymSetOptions(0x10 | 0x2 | 0x4)
    dbg.SymInitializeW.argtypes = [C.c_void_p, C.c_wchar_p, W.BOOL]; dbg.SymInitializeW(proc, folder, False)
    dbg.SymLoadModuleExW.argtypes = [C.c_void_p, C.c_void_p, C.c_wchar_p, C.c_wchar_p, Q, W.DWORD, C.c_void_p, W.DWORD]; dbg.SymLoadModuleExW.restype = Q
    for base, size, name in modules:
        own = os.path.join(folder, os.path.basename(name)); image = own if os.path.exists(own) else name
        dbg.SymLoadModuleExW(proc, None, image, None, base, size, None, 0)
    class LINE(C.Structure): _fields_ = [('size', W.DWORD), ('key', C.c_void_p), ('number', W.DWORD), ('file', C.c_char_p), ('address', Q)]
    dbg.SymFromAddr.argtypes = [C.c_void_p, Q, C.POINTER(Q), C.c_void_p]; dbg.SymGetLineFromAddr64.argtypes = [C.c_void_p, Q, C.POINTER(W.DWORD), C.POINTER(LINE)]
    def name(a):
        buffer = C.create_string_buffer(88 + 1024); struct.pack_into('<I', buffer, 0, 88); struct.pack_into('<I', buffer, 80, 1000); d = Q()
        module = next((os.path.basename(m) for b, s, m in modules if b <= a < b + s), '?')
        text = module
        if dbg.SymFromAddr(proc, a, C.byref(d), buffer): text += '!' + buffer.raw[84:].split(b'\0')[0].decode('latin1') + f'+{d.value:X}'
        line = LINE(); line.size = C.sizeof(LINE); d2 = W.DWORD()
        if dbg.SymGetLineFromAddr64(proc, a, C.byref(d2), C.byref(line)): text += f'   {line.file.decode("latin1")}({line.number})'
        return text

    # goes from call to call with the tables in the program files (.pdata, x64)
    names = 'rax rcx rdx rbx rsp rbp rsi rdi r8 r9 r10 r11 r12 r13 r14 r15'.split()
    r = [reg(0x78 + 8 * i) for i in range(16)]; start = list(r); pc = reg(0xF8)
    word = lambda a: struct.unpack('<Q', (read(a, 8) + b'\0' * 8)[:8])[0]
    def entry(pc):
        for base, size, _ in modules:
            if base <= pc < base + size:
                rva, length = tables(base)
                low, high = 0, length // 12
                while low < high:
                    middle = (low + high) // 2; f = struct.unpack('<III', read(base + rva + 12 * middle, 12))
                    if pc - base < f[0]: high = middle
                    elif pc - base >= f[1]: low = middle + 1
                    else: return base, f
                return base, None
        return 0, None
    def tables(base):
        size, name = next((s, n) for b, s, n in modules if b == base); own = os.path.join(folder, os.path.basename(name)); own = own if os.path.exists(own) else name
        if not os.path.exists(own): return 0, 0
        raw = open(own, 'rb').read(4096); pe, = struct.unpack_from('<I', raw, 60); return struct.unpack_from('<II', raw, pe + 24 + 112 + 8 * 3)
    for i in range(40):
        print(f'{i:2} {name(pc - (i > 0))}')
        base, f = entry(pc)
        if not base and i == 0: pc = word(r[4]); r[4] += 8; continue  # a call to nowhere: go on with the caller
        if not base: break
        position = pc - base - f[0] if f else 0
        while f:
            info = read(base + f[2], 4); codes = read(base + f[2] + 4, 2 * info[2]); k = 0
            while k < info[2]:
                offset, op = codes[2 * k], codes[2 * k + 1]; op, arg = op & 15, op >> 4; more = struct.unpack_from('<H', codes, 2 * k + 2)[0] if k + 1 < info[2] else 0
                far = more | (struct.unpack_from('<H', codes, 2 * k + 4)[0] << 16 if k + 2 < info[2] else 0); done = position >= offset
                if op == 0: k += 1
                elif op == 1: k += 3 if arg else 2
                elif op in (4, 8): k += 2
                elif op in (5, 9): k += 3
                else: k += 1
                if not done: continue
                if op == 0: r[arg] = word(r[4]); r[4] += 8
                elif op == 1: r[4] += far if arg else 8 * more
                elif op == 2: r[4] += 8 * arg + 8
                elif op == 3: r[4] = r[info[3] & 15] - 16 * (info[3] >> 4)
                elif op == 4: r[arg] = word(r[4] + 8 * more)
                elif op == 5: r[arg] = word(r[4] + far)
            if not (info[0] >> 3) & 4: break
            f = struct.unpack('<III', read(base + f[2] + 4 + 2 * (info[2] + (info[2] & 1)), 12)); position = 1 << 30
        pc = word(r[4]); r[4] += 8
        if pc == 0: break
    print(' '.join(f'{n}={v:X}' for n, v in zip(names, start)))

if len(sys.argv) < 2: raise SystemExit('crash.py file.dmp [folder with ZHDefinitive.exe and .pdb]')
main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build', 'win64', 'Game'))
