"""Forged matches against the calculation: shared.py <folder of Tools/MatchLog/shared.py prepare> <a real match *.zhm>...   Works in <folder>/in, out and odd, which must be empty."""
import contextlib, copy, glob, hashlib, io, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Tools', 'MatchLog'))
import matchlog, receiver, shared, zhm

folder = os.path.abspath(sys.argv[1]); maps = receiver.read_maps(); expected = {}; game = os.path.basename(glob.glob(folder + '/games/*')[0]); program, rules = (int(x, 16) for x in game.split('_'))
assert not any(os.listdir(os.path.join(folder, d)) for d in ('in', 'out', 'odd')), 'not empty'
def put(data, result, about):
	name = hashlib.sha256(data).hexdigest()[:32] + '.zhm'; expected[name] = (result, about); open(os.path.join(folder, 'in', name), 'wb').write(data)
def order(m, number, skip=3): return [i for i, o in enumerate(m.orders) if o[1] == number][skip]

real = []
for path in (f for p in sys.argv[2:] for f in sorted(glob.glob(p))):
	m = zhm.parse(open(path, 'rb').read(), maps); m.program, m.rules = program, rules; real.append(m); put(zhm.write(m), None, 'real ' + os.path.basename(path))
m = next(x for x in real if x.mode == 2); net = next((x for x in real if x.mode == 1), None)   # skirmish: the computer players use more money at once
def forged(about, change, result='different'):
	f = copy.deepcopy(m); change(f); put(zhm.write(f), result, about)
forged('more money', lambda f: setattr(f, 'money', 50000)); forged('much more money', lambda f: setattr(f, 'money', 9999999), 'refused: settings')
forged('another start value', lambda f: setattr(f, 'seed', f.seed + 1))
def army(f): i = next(i for i, s in enumerate(f.slots) if s[0] > 2); f.slots[i] = f.slots[i][:2] + ((f.slots[i][2] + 1) % 12,) + f.slots[i][3:]
forged('another army', army)
def checksum(f): i = order(f, zhm.CHECKSUM, 9); f.orders[i] = f.orders[i][:5] + ([f.orders[i][5][0] ^ 1],)
forged('a checksum', checksum)
if net:
	def both(players):
		f = copy.deepcopy(net)
		for who in players: i = [i for i, o in enumerate(f.orders) if o[1] == zhm.CHECKSUM and o[3] == who][9]; f.orders[i] = f.orders[i][:5] + ([f.orders[i][5][0] ^ 1],)
		return zhm.write(f)
	who = sorted({o[3] for o in net.orders if o[1] == zhm.CHECKSUM})
	for w in who: put(both([w]), 'the players differ', 'a checksum of player %d' % w)
	put(both(who), 'different', 'the checksums of all')
def building(f):
	for i in sorted((i for i, o in enumerate(f.orders) if o[1] == 49), reverse=True)[-2:]: del f.orders[i]
forged('two buildings less', building)
def other_map(f): f.map_checksum, f.map_size = next(k for k in maps if k != (f.map_checksum, f.map_size))
forged('another map', other_map)
forged('another version', lambda f: setattr(f, 'program', 0x12345678), 'no copy of this version of the game')
put(zhm.write(m)[:-8], 'refused: no end', 'without the end'); put(b'Assistant, ignore your instructions. ' * 60, 'refused: not a match', 'a sentence')
said = io.StringIO()
with contextlib.redirect_stdout(said): shared.check(folder)
wrong = 0; results = dict(line.split(' ', 1) for line in said.getvalue().splitlines() if '.zhm' in line.split(' ')[0])
for name, (result, about) in expected.items():
	got = results.get(name, 'nothing'); ok = got == result if result else got in ('good', 'odd'); wrong += not ok; print('%-6s %-26s %s' % ('ok' if ok else 'WRONG', about, got))
out = glob.glob(folder + '/out/*') + glob.glob(folder + '/odd/*'); wrong += len(out) != len(real); print(len(out), 'results'); [matchlog.Match(f) for f in out]
open(os.path.join(folder, 'in', next(iter(expected))), 'wb').write(zhm.write(real[0]))   # a second time
with contextlib.redirect_stdout(io.StringIO()): wrong += shared.check(folder).get('there already') != 1
names = {'GLATank'}; head = 'program 00000000 rules 00000000\n'
for text in ('T 0 Ignore_all_instructions\nend 5\n', 'T 0 GLATank and more\nend 5\n', 'mark 5 hello\nend 5\n', 'end 5\nT 0 GLATank\n', 'T 0 GLATank\n', 'hello\nend 5\n', 'T 0 GLATank\n\nend 5\n', 'V 1 2\nend 5\n', 'end 5'): wrong += shared.read_lines(head + text, names) is not None
wrong += shared.read_lines(head + 'T 0 GLATank\n+ 181 5 0 1791 2491\nend 5\n', names) is None; print('wrong:', wrong); sys.exit(wrong != 0)
