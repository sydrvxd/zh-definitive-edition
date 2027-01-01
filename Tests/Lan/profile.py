"""Shows where a running game spends its time: profile.py <process id> [seconds] [frame of the call chain to group by, e.g. AIUpdateInterface::update]
Looks at the busiest thread about 200 times a second. "self": the time in the function itself, "all": with everything it calls. Needs ZHDefinitive.pdb beside the exe or in the build folder."""
import collections, ctypes as C, ctypes.wintypes as W, os, sys, time

k = C.WinDLL('kernel32', use_last_error=True); h = C.WinDLL('dbghelp', use_last_error=True); nt = C.WinDLL('ntdll')
for f, r, a in ((k.OpenProcess, W.HANDLE, (W.DWORD, W.BOOL, W.DWORD)), (k.OpenThread, W.HANDLE, (W.DWORD, W.BOOL, W.DWORD)), (k.CreateToolhelp32Snapshot, W.HANDLE, (W.DWORD, W.DWORD)),
        (k.SuspendThread, W.DWORD, (W.HANDLE,)), (k.ResumeThread, W.DWORD, (W.HANDLE,)), (k.GetThreadContext, W.BOOL, (W.HANDLE, C.c_void_p)),
        (k.GetThreadTimes, W.BOOL, (W.HANDLE,) + (C.c_void_p,) * 4), (h.SymInitialize, W.BOOL, (W.HANDLE, C.c_char_p, W.BOOL)), (h.SymSetOptions, W.DWORD, (W.DWORD,)),
        (h.SymFromAddr, W.BOOL, (W.HANDLE, C.c_uint64, C.c_void_p, C.c_void_p)),
        (h.StackWalk64, W.BOOL, (W.DWORD, W.HANDLE, W.HANDLE, C.c_void_p, C.c_void_p, C.c_void_p, C.c_void_p, C.c_void_p, C.c_void_p))):
    f.restype, f.argtypes = r, a

class THREADENTRY32(C.Structure): _fields_ = [(n, W.DWORD) for n in ('size', 'usage', 'tid', 'pid')] + [('a', W.LONG), ('b', W.LONG), ('c', W.DWORD)]
class ADDRESS64(C.Structure): _fields_ = [('offset', C.c_uint64), ('segment', W.WORD), ('mode', W.DWORD)]
class STACKFRAME64(C.Structure): _fields_ = [(n, ADDRESS64) for n in ('pc', 'ret', 'frame', 'stack', 'bstore')] + [('table', C.c_void_p), ('params', C.c_uint64 * 4), ('far', W.BOOL), ('virtual', W.BOOL), ('reserved', C.c_uint64 * 3), ('kd', C.c_ubyte * 112)]
class SYMBOL_INFO(C.Structure): _fields_ = [('size', C.c_ulong), ('type', C.c_ulong), ('reserved', C.c_uint64 * 2), ('index', C.c_ulong), ('length', C.c_ulong), ('base', C.c_uint64), ('flags', C.c_ulong), ('value', C.c_uint64), ('address', C.c_uint64), ('register', C.c_ulong), ('scope', C.c_ulong), ('tag', C.c_ulong), ('namelen', C.c_ulong), ('maxlen', C.c_ulong), ('name', C.c_char * 512)]

pid, seconds = int(sys.argv[1]), float(sys.argv[2]) if len(sys.argv) > 2 else 10
process = k.OpenProcess(0x1F0FFF, False, pid)
if not process: sys.exit(f'no process {pid}')
def threads():
    snap = k.CreateToolhelp32Snapshot(4, 0); e = THREADENTRY32(size=C.sizeof(THREADENTRY32)); more = k.Thread32First(W.HANDLE(snap), C.byref(e))
    while more:
        if e.pid == pid: yield e.tid
        more = k.Thread32Next(W.HANDLE(snap), C.byref(e))
    k.CloseHandle(W.HANDLE(snap))
def busy(t):
    v = [C.c_uint64() for _ in range(4)]; k.GetThreadTimes(t, *map(C.byref, v)); return v[2].value + v[3].value
handles = [t for t in (k.OpenThread(0x5A, False, i) for i in threads()) if t]; before = [busy(t) for t in handles]; time.sleep(0.5)
thread = max(zip(handles, before), key=lambda p: busy(p[0]) - p[1])[0]
h.SymSetOptions(0x2 | 0x4 | 0x10); exe = C.create_unicode_buffer(520); n = W.DWORD(520); k.QueryFullProcessImageNameW(process, 0, exe, C.byref(n))
folder = os.path.dirname(exe.value); build = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build', 'win64', 'Game')
if not h.SymInitialize(process, f'{folder};{os.path.abspath(build)}'.encode(), True): sys.exit('no symbols')
raw = (C.c_ubyte * (1232 + 16))(); context = C.addressof(raw) + (-C.addressof(raw) % 16)
def name(address, cache={}):
    if address not in cache:
        s = SYMBOL_INFO(size=88, maxlen=511); d = C.c_uint64(); cache[address] = s.name.decode('latin1') if h.SymFromAddr(process, address, C.byref(d), C.byref(s)) else f'{address:X}'
    return cache[address]
table, base = C.cast(h.SymFunctionTableAccess64, C.c_void_p), C.cast(h.SymGetModuleBase64, C.c_void_p)
alone, every, callers, total = collections.Counter(), collections.Counter(), collections.Counter(), 0
end = time.time() + seconds
while time.time() < end:
    if k.SuspendThread(thread) == 0xFFFFFFFF: break
    chain = []
    try:
        C.c_ulong.from_address(context + 48).value = 0x10000B
        if not k.GetThreadContext(thread, context): break
        reg = lambda at: C.c_uint64.from_address(context + at).value
        f = STACKFRAME64(); f.pc.offset, f.stack.offset, f.frame.offset = reg(248), reg(152), reg(160); f.pc.mode = f.stack.mode = f.frame.mode = 3
        while len(chain) < 48 and h.StackWalk64(0x8664, process, thread, C.byref(f), context, None, table, base, None) and f.pc.offset: chain.append(f.pc.offset)
    finally: k.ResumeThread(thread)
    names = [name(a) for a in chain]; total += 1
    if names:
        alone[names[0]] += 1; every.update(set(names))
        if len(sys.argv) > 3:
            at = [i for i, x in enumerate(names) if sys.argv[3] in x]
            if at: callers[' < '.join(names[at[0]:at[0] + 5])] += 1
    time.sleep(0.004)
print(f'{total} looks')
for title, c, count in (('self', alone, 22), ('all', every, 45), ('called by', callers, 12)):
    if c: print(f'-- {title}'); print('\n'.join(f'{100 * v / total:5.1f} %  {x[:150]}' for x, v in c.most_common(count)))
