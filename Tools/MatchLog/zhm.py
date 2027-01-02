"""A match as numbers only (*.zhm), the form in which the game sends a match that a player shares.

Nobody can be kept from sending something else to a public address, so this form has no place for it: no text, no names, no file name, no compression.
Every order has a fixed form and every number a fixed range, maps and levels are numbers from fixed lists, and there must be nothing left at the end.
What a player wrote on a beacon and the camera are left out by the game. Both the server (receiver.py) and the computer that calculates the match again
(shared.py) read a match only through parse(). The game writes this form in MatchShare.cpp, pack() here is the same in Python for the tests.

  4 bytes "ZHM1", then all numbers with the lowest byte first
  I program, I rules       checksums of the program and of its rules
  I map checksum, I map size
  i start value of the random numbers, I frames between two checksums, I limit for superweapons, I money at the start
  B flags (1 statistics, 2 only the old armies, 4 the recording stops before the end of the match), B mode (1 LAN, 2 skirmish, 5 online), b slot of the recording player, B difficulty, I rank points, I frames per second
  8 slots: B kind (0 closed, 1 open, 2 person, AI), b color, h army, b start, b team
  orders until the end: I frame, B order (number in the game less 1000, 255: end of the match), B form (place in FORMS), B player, B objects, then the numbers
"""
import math, struct

MAGIC = b'ZHM1'
LARGEST = 1 << 20          # bytes, twelve minutes are about 13000
LONGEST = 30 * 3600 * 6    # frames
SHORTEST = 1800
AI = {3: 'E', 4: 'M', 5: 'H', 6: 'X', 7: 'F'}   # easy, medium, hard, Maverick Hard, Maverick
MODES = {1: 'lan', 2: 'skirmish', 5: 'online'}
MONEY = {5000, 10000, 20000, 50000}   # what the menu offers, a change of it is not always seen in the checksums
HEAD = struct.Struct('<4sIIIIiIIIBBbBII')
SLOT = struct.Struct('<Bbhbb')
ORDER = struct.Struct('<IBBBB')
END, CHECKSUM = 255, 95

# i number, I number with flags, C checksum, f number with a fraction, b yes or no, o object, O any number of objects, L place
FORMS = {END: ('',), 1: ('bO',), 2: ('bO',), 3: ('',), 4: ('O',), 37: ('iI', 'i'), 38: ('iLIo',), 39: ('ioI',), 40: ('iIo',), 41: ('iLfoIo',), 42: ('ioIo',), 43: ('oL',),
	44: ('i',), 45: ('oi',), 46: ('i',), 47: ('ii',), 48: ('i',), 49: ('iLf',), 50: ('iLfL',), 51: ('',), 52: ('',), 53: ('o',), 54: ('', 'L'), 55: ('',), 56: ('Lo', 'L'), 57: ('o',),
	59: ('o',), 60: ('o',), 61: ('L',), 62: ('o',), 63: ('o',), 64: ('o',), 65: ('o',), 66: ('oo',), 67: ('o',), 68: ('L',), 69: ('L',), 70: ('L',), 71: ('L',), 72: ('Li',), 73: ('oi',),
	74: ('',), 75: ('',), 76: ('',), 77: ('',), 78: ('',), 79: ('i',), 80: ('o',), 81: ('o',), 82: ('o',), 83: ('o',), 84: ('o',), 85: ('o',), 86: ('LIo',), 87: ('L',), 88: ('',),
	89: ('L',), 90: ('',), 93: ('b',), 94: ('',), CHECKSUM: ('C',), 96: ('',), 97: ('b', 'ib')}
FORMS.update({n: ('O',) for n in range(6, 16)})   # the units of a number key
FORMS.update({n: ('',) for n in range(16, 36)})   # choose them
LEFT_OUT = {91, 92}                               # the text of a beacon, the camera
CODES = {'i': 'i', 'I': 'I', 'C': 'I', 'f': 'f', 'b': 'B', 'o': 'I', 'L': '3f'}
KINDS = {'i': 0, 'I': 0, 'C': 0, 'f': 1, 'b': 2, 'o': 3, 'O': 3, 'L': 6}   # in the recording


class Refused(ValueError):
	"""The reason is one of our own words, never something from the data."""


def need(condition, reason):
	if not condition:
		raise Refused(reason)


def is_allowed(code, v):
	if code == 'i':
		return -100000 <= v <= 1000000
	if code == 'I':
		return v < 1 << 24 or v == 0x7fffffff
	if code == 'o':
		return v <= 10000000
	if code == 'b':
		return v <= 1
	if code in 'fL':
		return math.isfinite(v) and abs(v) <= 100000
	return True  # a checksum can have every value


class Match:
	"""What parse() found, numbers only."""


def parse(data, maps=None):
	"""Reads a match and raises Refused for everything that is not exactly in this form. maps: {(checksum, size): name}"""
	need(len(data) <= LARGEST, 'too large')
	need(len(data) >= HEAD.size + 8 * SLOT.size + 8 and data[:4] == MAGIC, 'not a match')
	m = Match()
	_, m.program, m.rules, m.map_checksum, m.map_size, m.seed, m.interval, m.limit, m.money, m.flags, m.mode, m.local, m.difficulty, m.rank, m.fps = HEAD.unpack_from(data)
	need(maps is None or (m.map_checksum, m.map_size) in maps, 'unknown map')
	need(1 <= m.interval <= 1000 and m.limit <= 1 and m.money in MONEY, 'settings')
	need(m.flags <= 7 and m.mode in MODES and 0 <= m.local < 8 and m.difficulty <= 3 and m.rank <= 1000 and m.fps <= 1000, 'settings')
	m.slots, at = [], HEAD.size
	for _ in range(8):
		kind, color, army, start, team = SLOT.unpack_from(data, at)
		at += SLOT.size
		if kind < 2:
			need((color, army, start, team) == (0, 0, 0, 0), 'slot')
		else:
			need((kind == 2 or kind in AI) and -1 <= color < 32 and -2 <= army < 64 and -1 <= start < 8 and -1 <= team < 8, 'slot')
		m.slots.append((kind, color, army, start, team))
	need(m.slots[m.local][0] == 2 and sum(s[0] >= 2 for s in m.slots) >= 2, 'slot')

	m.orders, last, checksums = [], 0, 0
	while at < len(data):
		need(len(data) - at >= ORDER.size, 'cut off')
		frame, order, form, player, count = ORDER.unpack_from(data, at)
		at += ORDER.size
		need(last <= frame <= LONGEST, 'time')
		need(order in FORMS and form < len(FORMS[order]) and player < 16, 'order')
		code = FORMS[order][form]
		need('O' in code or count == 0, 'order')
		values = []
		for c in code:
			if c == 'O':
				c, number = 'o', count
			else:
				number = 1
			s = struct.Struct('<%s' % CODES[c])
			need(len(data) - at >= s.size * number, 'cut off')
			for _ in range(number):
				v = s.unpack_from(data, at)
				at += s.size
				need(all(is_allowed(c, x) for x in v), 'value')
				values.append(v if c == 'L' else v[0])
		m.orders.append((frame, order, form, player, count, values))
		last = frame
		checksums += order == CHECKSUM
		if order == END:
			need(at == len(data), 'something after the end')
	need(m.orders and m.orders[-1][1] == END, 'no end')
	need(last >= SHORTEST, 'too short')
	need(checksums >= last // m.interval - 2, 'checksums are missing')
	m.frames = last
	need(write(m) == data, 'not in the usual form')
	return m


def players_agree(m):
	"""In a network match everybody sends checksums, and the game compares only those of the player who recorded it. They must all be the same."""
	lists = {}
	for _, order, _, player, _, values in m.orders:
		if order == CHECKSUM:
			lists.setdefault(player, []).append(values[0])
	return all(len(set(x)) == 1 for x in zip(*lists.values()))


def write(m):
	out = [HEAD.pack(MAGIC, m.program, m.rules, m.map_checksum, m.map_size, m.seed, m.interval, m.limit, m.money, m.flags, m.mode, m.local, m.difficulty, m.rank, m.fps)]
	out += [SLOT.pack(*s) for s in m.slots]
	for frame, order, form, player, count, values in m.orders:
		out.append(ORDER.pack(frame, order, form, player, count))
		code = FORMS[order][form].replace('O', 'o' * count)
		for c, v in zip(code, values):
			out.append(struct.pack('<%s' % CODES[c], *(v if c == 'L' else (v,))))
	return b''.join(out)


def recording(m, maps):
	"""The recording for the game, written anew from the numbers. The only texts in it are ours and the name of the map from our list."""
	def text(s):
		return s.encode('utf-16-le') + b'\0\0'
	slots = []
	for i, (kind, color, army, start, team) in enumerate(m.slots):
		if kind < 2:
			slots.append('XO'[kind])
		elif kind == 2:
			number = sum(s[0] == 2 for s in m.slots[:i + 1])
			slots.append('HPlayer%d,%X,0,TT,%d,%d,%d,%d,1' % (number, number, color, army, start, team))
		else:
			slots.append('C%s,%d,%d,%d,%d' % (AI[kind], color, army, start, team))
	options = 'US=%d;M=03%s;MC=%X;MS=%d;SD=%d;C=%d;SR=%d;SC=%d;O=%s;S=%s:;' % (m.flags & 1, maps[m.map_checksum, m.map_size], m.map_checksum, m.map_size, m.seed, m.interval, m.limit, m.money,
		'NY'[m.flags >> 1 & 1], ':'.join(slots))
	out = [b'GENREP', struct.pack('<IIIBB8x', 0, m.frames // 30, m.frames, 0, 0), text('Shared'), bytes(16), text('Version 0'), text(''), struct.pack('<III', 0, m.program, m.rules),
		options.encode('ascii') + b'\0', b'%d\0' % m.local, struct.pack('<Iiii', m.difficulty, m.mode, m.rank, m.fps)]
	for frame, order, form, player, count, values in m.orders:
		code = FORMS[order][form]
		groups = []  # one after another of the same kind are written together
		for c in code:
			kind, number = KINDS[c], count if c == 'O' else 1
			if groups and groups[-1][0] == kind:
				groups[-1][1] += number
			elif number:
				groups.append([kind, number])
		# a group has 255 values at most
		out.append(struct.pack('<IiiB', frame, 27 if order == END else 1000 + order, player, len(groups)) + bytes(x for g in groups for x in g))
		for c, v in zip(code.replace('O', 'o' * count), values):
			out.append(struct.pack('<%s' % CODES[c], *(v if c == 'L' else (v,))))
	return b''.join(out)


def pack(data):
	"""A recording of the game as numbers, like MatchShare.cpp. Only for our own recordings in the tests: this does not expect bad data."""
	m, at = Match(), 6
	_, _, _, _, _ = struct.unpack_from('<IIIBB', data, at)
	at += 22
	def skip():
		nonlocal at
		while data[at:at + 2] != b'\0\0':
			at += 2
		at += 2
	skip()
	at += 16
	skip()
	skip()
	_, m.program, m.rules = struct.unpack_from('<III', data, at)
	at += 12
	end = data.index(b'\0', at)
	options = dict(x.split('=', 1) for x in data[at:end].decode('latin1').split(';') if x)
	at = end + 1
	end = data.index(b'\0', at)
	m.local = int(data[at:end])
	m.difficulty, m.mode, m.rank, m.fps = struct.unpack_from('<Iiii', data, end + 1)
	at = end + 17
	m.map_checksum, m.map_size, m.seed, m.interval = int(options['MC'], 16), int(options['MS']), int(options['SD']), int(options['C'])
	m.limit, m.money, m.flags = int(options['SR']), int(options['SC']), int(options['US'] != '0') + 2 * (options['O'] == 'Y')
	m.slots = []
	for s in options['S'].split(':')[:8]:
		if s[0] in 'XO':
			m.slots.append(('XO'.index(s[0]), 0, 0, 0, 0))
			continue
		color, army, start, team = (int(x) for x in (s.split(',')[4:8] if s[0] == 'H' else s.split(',')[1:5]))
		m.slots.append((2 if s[0] == 'H' else {v: k for k, v in AI.items()}[s[1]], color, army, start, team))
	m.orders, unpack = [], {0: 'i', 1: 'f', 2: 'B', 3: 'I', 4: 'I', 5: 'I', 6: '3f', 7: '2i', 8: '4i', 9: 'I', 10: 'H'}
	while at < len(data):
		frame, kind, player, groups = struct.unpack_from('<IiiB', data, at)
		at += 13
		kinds = [data[at + 2 * i] for i in range(groups) for _ in range(data[at + 2 * i + 1])]
		at += 2 * groups
		values = []
		for k in kinds:
			v = struct.unpack_from('<' + unpack[k], data, at)
			at += struct.calcsize('<' + unpack[k])
			values.append(v if len(v) > 1 else v[0])
		order = END if kind == 27 else kind - 1000
		if order in LEFT_OUT:
			continue
		for form, code in enumerate(FORMS.get(order, ())):
			fixed = [KINDS[c] for c in code if c != 'O']
			count = len(kinds) - len(fixed)
			if kinds[:len(fixed)] == fixed and (count == 0 or 'O' in code and count > 0 and set(kinds[len(fixed):]) == {3}):
				values = [v & 0xffffffff if c in 'IC' else v for c, v in zip(code.replace('O', 'o' * count), values)]
				m.orders.append((frame, order, form, player, count, values))
				break
		else:
			raise Refused('no form for the order %d with %s' % (kind, kinds))
	m.frames = m.orders[-1][0]
	if m.orders[-1][1] != END:
		m.flags |= 4
		m.orders.append((m.frames, END, 0, max(0, m.local), 0, []))
	return write(m)
