"""Shared matches: fetches them from the server and calculates every one again, on a computer that is not the server.

  shared.py prepare <folder> <program folder> <original game> <recording *.rep>...   once for every version of the game: an own small copy for the box
  shared.py fetch <folder> <user@server> <folder on the server>                      new matches into <folder>/in, then removes these from the server
  shared.py check <folder>                                                           every match in <folder>/in, the good ones become <folder>/out/*.zhmatch for matchlog.py

Nothing in the result comes from the sender as it is. The match is read as numbers once more (zhm.py), the recording is written anew from them, the game plays it in a box without
network and without files of the user (Box.cs), and only when every checksum is right, the game itself writes down what every player had, built, and lost. These lines are
checked too: numbers, and names from the list of this version of the game.
"""
import concurrent.futures, glob, hashlib, io, json, os, re, shutil, struct, subprocess, sys, tarfile, tempfile, time

import receiver, zhm

HERE = os.path.dirname(os.path.abspath(__file__))
AT_ONCE, MEMORY = 3, 3000                     # matches at the same time, megabytes for each
FILE = re.compile(r'[0-9a-f]{32}\.zhm')
WITHOUT = re.compile(r'(speech|audio|music|textures|.*german)', re.I)   # files of the original that are not needed to calculate
NAME = r'([A-Za-z0-9_\-]{1,64})'
LINES = {'T': re.compile(r'T \d{1,5} ' + NAME), 'P': re.compile(r'P \d\d? \d (?:human|[EMHXF]) ' + NAME + r' -?\d -?\d(?: local)?'), 'science': re.compile(r'science \d{1,7} \d\d? ' + NAME),
         'upgrade': re.compile(r'upgrade \d{1,7} \d\d? ' + NAME), 'V': re.compile(r'V(?: -?\d{1,10}){18}'), '+': re.compile(r'\+(?: -?\d{1,7}){5}'), '-': re.compile(r'-(?: -?\d{1,7}){5}'),
         'c': re.compile(r'c(?: -?\d{1,7}){5}'), 'x': re.compile(r'x(?: -?\d{1,7}){6}'), 'out': re.compile(r'out \d{1,7} \d\d?'), 'end': re.compile(r'end \d{1,7}')}
COMPILER = os.path.expandvars(r'%windir%\Microsoft.NET\Framework64\v4.0.30319\csc.exe')


def play(folder, game, recording, seconds):
	"""Lets the game calculate a recording in the box. Returns (what the game said, its lines)."""
	work = tempfile.mkdtemp(dir=os.path.join(folder, 'work'))
	try:
		os.makedirs(os.path.join(work, 'Replays'))
		rep, values = os.path.join(work, 'match.rep'), os.path.join(work, 'values.txt')
		with open(rep, 'wb') as file:
			file.write(recording)
		own = {k: v for k, v in os.environ.items() if not k.startswith('DEFINITIVE_')}
		run = subprocess.run([os.path.join(folder, 'Box.exe'), work, str(seconds), str(MEMORY), os.path.join(game, 'program', 'ZHDefinitive.exe'), '-headless', '-noaudio', '-quickstart', '-replay', rep],
			capture_output=True, env=dict(own, DEFINITIVE_OFFSCREEN='1', DEFINITIVE_USER_DATA=work, DEFINITIVE_REPLAY_VALUES=values))
		if run.returncode in (124, 125):
			return ('too slow' if run.returncode == 124 else 'the box did not start'), ''
		def read(path):
			if not os.path.isfile(path) or os.path.islink(path):
				return ''
			with open(path, 'rb') as file:
				return file.read(32 << 20).decode('latin1')
		found = re.findall(r'REPLAY_CRC_(NOT_VERIFIED|VERIFIED|MISMATCH)', read(os.path.join(work, 'box.log')))
		good = run.returncode == 0 and found[-1:] == ['VERIFIED']
		return ('good' if good else 'different' if found else 'no result'), read(values) if good else ''
	finally:
		shutil.rmtree(work, ignore_errors=True)


def read_lines(text, names):
	"""The lines of the game, or None when one is not as it must be."""
	head, _, rest = text.partition('\n')
	if not re.fullmatch(r'program [0-9A-F]{8} rules [0-9A-F]{8}', head) or not rest.endswith('\n'):
		return None
	lines = rest[:-1].split('\n')
	for line in lines:
		form = LINES.get(line.partition(' ')[0])
		found = form and form.fullmatch(line)
		if not found or form.groups and found[1] not in names:
			return None
	return lines if lines[-1].startswith('end ') and sum(line.startswith('end ') for line in lines) == 1 else None


def get_names(paths):
	"""The names of all objects, armies, sciences and upgrades in the files of the game."""
	names = set()
	def add(data):
		names.update(x.decode('ascii', 'replace') for x in re.findall(rb'(?m)^[ \t]*(?:Object|ChildObject|ObjectReskin|PlayerTemplate|Science|Upgrade)[ \t]+([A-Za-z0-9_\-]{1,64})[ \t\r]*(?:;.*|[A-Za-z0-9_\-]+[ \t\r]*)?$', data))
	for path in paths:
		with open(path, 'rb') as file:
			if not path.lower().endswith(('.big', '.pack')):
				add(file.read())
				continue
			head = file.read(16)
			if head[:4] != b'BIGF':
				continue
			table = file.read(struct.unpack('>I', head[12:16])[0] - 16)
			at = 0
			for _ in range(struct.unpack('>I', head[8:12])[0]):
				start, size = struct.unpack_from('>II', table, at)
				end = table.index(b'\0', at + 8)
				if table[at + 8:end].lower().endswith(b'.ini'):
					file.seek(start)
					add(file.read(size))
				at = end + 1
	return names


def prepare(folder, program, original, recordings):
	for name in ('in', 'out', 'odd', 'work', 'games'):
		os.makedirs(os.path.join(folder, name), exist_ok=True)
	new = tempfile.mkdtemp(dir=os.path.join(folder, 'work'))
	def copy(source, target, without=None):   # real copies: the box gets a permission for these files
		os.makedirs(target, exist_ok=True)
		for entry in os.scandir(source):
			if entry.is_file() and not (without and without.match(entry.name)):
				shutil.copyfile(entry.path, os.path.join(target, entry.name))
	def copy_if(source, target, ending):
		copy(source, target, re.compile(r'(?!.*\.(?:%s)$)' % ending, re.I))
	copy_if(program, new + '/program', 'exe|dll')
	copy(program + '/fonts', new + '/program/fonts')
	copy_if(program + '/Packs', new + '/program/Packs', 'none')
	shutil.copyfile(program + '/Packs/Core.pack', new + '/program/Packs/Core.pack')
	for inside in ('', '/ZH_Generals'):
		copy(original + inside, new + '/original' + inside, re.compile(WITHOUT.pattern + r'|(?!.*\.big$)', re.I))
	for source, _, _ in os.walk(original + '/Data'):
		if not re.search(r'[\\/](Movies|German|Cursors)', source, re.I):
			copy(source, new + '/original/' + os.path.relpath(source, original))
	box = os.path.join(folder, 'Box.exe')
	subprocess.run([COMPILER, '/nologo', '/warnaserror', '/platform:x64', '/out:' + os.path.abspath(box), os.path.join(HERE, 'Box.cs')], check=True)
	subprocess.run([box, 'allow', new], check=True)
	def settings(at):
		with open(new + '/program/ZHDefinitive.ini', 'w', newline='\r\n') as file:
			file.write('[Paths]\nAssetPath=%s\\original\nGeneralsAssetPath=%s\\original\\ZH_Generals\n' % (at, at))
	settings(os.path.abspath(new))
	head = None
	for path in recordings:   # our own ones: is the copy complete?
		with open(path, 'rb') as file:
			result, text = play(folder, new, file.read(), 120)
		print(os.path.basename(path), result)
		if result != 'good':
			sys.exit('this copy does not calculate like the game, nothing was kept but ' + new)
		head = re.match(r'program ([0-9A-F]{8}) rules ([0-9A-F]{8})\n', text)
	names = get_names([f for f in glob.glob(new + '/**/*', recursive=True) if f.lower().endswith(('.big', '.pack', '.ini'))])
	target = os.path.join(folder, 'games', head[1] + '_' + head[2])
	if os.path.exists(target):
		shutil.rmtree(target)
	os.rename(new, target)
	new = target
	settings(os.path.abspath(target))
	with open(target + '/names.json', 'w') as file:
		json.dump(sorted(names), file)
	print(target, len(names), 'names')


def fetch(folder, server, place):
	if not re.fullmatch(r'[\w./~-]+', place):
		sys.exit('folder on the server?')
	ssh = ['ssh', '-o', 'BatchMode=yes', server]
	got = subprocess.run(ssh + [f"cd {place} && find . -maxdepth 1 -type f -name '*.zhm' -size -1025k | head -n 3000 | tar -cf - -T -"], stdout=subprocess.PIPE, check=True).stdout
	names = []
	with tarfile.open(fileobj=io.BytesIO(got)) as tar:
		for member in tar:   # never unpacked as files: only the bytes, under a name of exactly this form
			name = member.name.removeprefix('./')
			if not member.isfile() or not FILE.fullmatch(name) or member.size > zhm.LARGEST:
				continue
			data = tar.extractfile(member).read()
			names.append(name)
			if hashlib.sha256(data).hexdigest()[:32] + '.zhm' != name:
				continue
			path = os.path.join(folder, 'in', name)
			with open(path, 'wb') as file:
				file.write(data)
			os.utime(path, (member.mtime, member.mtime))
	for i in range(0, len(names), 200):
		subprocess.run(ssh + [f'cd {place} && rm -f -- ' + ' '.join(names[i:i + 200])], check=True)
	print(len(names), 'matches')


def is_odd(m):
	"""A match in which the sending player did nothing, or more than a person can."""
	own = [o for o in m.orders if o[1] not in (zhm.CHECKSUM, 97, zhm.END)]
	minutes = m.frames / 1800
	return not 2 <= len(own) / minutes / sum(s[0] == 2 for s in m.slots) <= 600


def check(folder):
	maps, known, jobs, count = receiver.read_maps(), set(), [], {}
	state = os.path.join(folder, 'known.json')
	if os.path.exists(state):
		with open(state) as file:
			known = set(json.load(file))
	games = {os.path.basename(g): g for g in glob.glob(os.path.join(glob.escape(folder), 'games', '*')) if os.path.exists(g + '/names.json')}
	def note(name, result):
		count[result] = count.get(result, 0) + 1
		print(name, result)
	for path in glob.glob(os.path.join(glob.escape(folder), 'in', '*.zhm')):
		name = os.path.basename(path)
		if not FILE.fullmatch(name):
			continue
		with open(path, 'rb') as file:
			data = file.read(zhm.LARGEST + 1)
		try:
			m = zhm.parse(data, maps)
		except zhm.Refused as reason:
			os.remove(path)
			note(name, 'refused: %s' % reason)
			continue
		if not zhm.players_agree(m):
			os.remove(path)
			note(name, 'the players differ')
			continue
		game = games.get('%08X_%08X' % (m.program, m.rules))
		if not game:
			note(name, 'no copy of this version of the game')   # stays, prepare can come later
			continue
		jobs.append((path, name, m, game))
	jobs.sort(key=lambda job: -job[2].frames)   # every player of a match can send it: the longest one counts
	def one(job):
		path, name, m, game = job
		return job, *play(folder, game, zhm.recording(m, maps), 60 + m.frames // 300)
	def key(m):
		return hashlib.sha256(repr((m.program, m.map_checksum, m.seed, m.slots, [o for o in m.orders if o[1] == zhm.CHECKSUM][:20])).encode()).hexdigest()
	todo = []
	for job in jobs:
		if key(job[2]) in known:
			os.remove(job[0])
			note(job[1], 'there already')
		else:
			todo.append(job)
	lists = {g: set(json.load(open(g + '/names.json'))) for g in {job[3] for job in todo}}
	with concurrent.futures.ThreadPoolExecutor(AT_ONCE) as pool:
		for (path, name, m, game), result, text in pool.map(one, todo):
			if result == 'the box did not start':
				note(name, result)   # our fault, stays
				continue
			lines = read_lines(text, lists[game]) if result == 'good' else None
			if result == 'good' and lines is None:
				result = 'unexpected lines'
			if result == 'good' and key(m) in known:
				result = 'there already'
			if result == 'good':
				odd = is_odd(m)
				write(os.path.join(folder, 'odd' if odd else 'out', name[:-4] + '.zhmatch'), m, maps, lines, time.strftime('%Y-%m-%d', time.gmtime(os.path.getmtime(path))))
				known.add(key(m))
				result = 'odd' if odd else 'good'
			os.remove(path)
			note(name, result)
	with open(state, 'w') as file:
		json.dump(sorted(known), file)
	print(count)
	return count


def write(path, m, maps, lines, day):
	"""The form that matchlog.py reads."""
	import zlib
	recording = zhm.recording(m, maps)
	options = recording[recording.index(b'US='):]
	options = options[:options.index(b'\0')].decode('ascii')
	lines = [line + ' local' if line.startswith('P ') and line.split(' ')[2] == str(m.local) else line for line in lines]
	text = f'ZHMATCH 1\ngame shared {m.program:08X} exe={m.program:08X}\nrules {m.rules:08X}\ndate {day}\nmode {zhm.MODES[m.mode]}\noptions {options}\n' + '\n'.join(lines) + f'\nREPLAY {len(recording)}\n'
	with open(path, 'wb') as file:
		file.write(zlib.compress(text.encode('ascii') + recording, 9))


if __name__ == '__main__':
	command, rest = (sys.argv[1], sys.argv[2:]) if len(sys.argv) > 2 else ('', [])
	if command == 'prepare' and len(rest) > 3:
		prepare(os.path.abspath(rest[0]), rest[1], rest[2], [f for p in rest[3:] for f in glob.glob(p)])
	elif command == 'fetch' and len(rest) == 3:
		fetch(*rest)
	elif command == 'check' and len(rest) == 1:
		check(os.path.abspath(rest[0]))
	else:
		sys.exit(__doc__)
