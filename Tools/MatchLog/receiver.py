"""The place on the website where the game sends a shared match: POST /api/match, the body is one match as numbers (see zhm.py).

It can only take in. There is nothing to read, to list, to change or to delete, no account and no key, and the answer is one fixed word. What does not fit the form
exactly is gone before anything is written. What fits is stored under a name that we make from it, as the same numbers, and nobody can get it from outside.

  receiver.py <folder> [port]        behind the web server of the site, which does the encryption and passes only this one address on
  The web server must set X-Real-IP itself. The address is used in the memory to limit how much one sender can send, it is never written anywhere.

Everybody can send. When that is misused: with a file codes.txt next to this one only those who have a code can, one line for each code with its SHA-256. The game sends the
code of the line "ShareCode = ..." in Options.ini.
"""
import hashlib, http.server, os, re, secrets, shutil, socket, sys, threading, time

import zhm

PATH = '/api/match'
PER_SENDER, PER_HOUR = 30, 600       # matches in an hour from one address, and from all together
MOST_FILES, MOST_BYTES, FREE = 50000, 1 << 30, 10 << 30   # then nothing more is taken until somebody fetches them, and so much of the disk stays free
AT_ONCE, PATIENCE, LONGEST = 8, 5, 20   # requests at the same time, seconds without a byte, seconds for a whole request


class Limits:
	"""How much was sent in this hour. Only in the memory and only a mixed value of the address, with a key that is new in every hour."""
	def __init__(self):
		self.lock = threading.Lock()
		self.hour, self.key, self.senders, self.all = None, b'', {}, 0

	def take(self, address):
		with self.lock:
			hour = int(time.time() // 3600)
			if hour != self.hour:
				self.hour, self.key, self.senders, self.all = hour, secrets.token_bytes(16), {}, 0
			sender = hashlib.blake2b(address.encode(), key=self.key, digest_size=8).digest()
			if self.all >= PER_HOUR or self.senders.get(sender, 0) >= PER_SENDER:
				return False
			self.senders[sender] = self.senders.get(sender, 0) + 1
			self.all += 1
			return True


HERE = os.path.dirname(os.path.abspath(__file__))


def may_send(code, path=os.path.join(HERE, 'codes.txt')):
	if not os.path.exists(path):
		return True
	with open(path, encoding='ascii') as file:
		return bool(re.fullmatch('[A-Za-z0-9]{8,32}', code)) and hashlib.sha256(code.encode()).hexdigest() in file.read().split()


def read_maps(path=os.path.join(HERE, 'maps.txt')):
	with open(path, encoding='ascii') as file:
		lines = [line.rstrip('\n').split(' ', 2) for line in file if not line.startswith('#')]
	return {(int(checksum, 16), int(size)): name for checksum, size, name in lines}


class Store:
	def __init__(self, folder):
		self.folder, self.lock, self.counted = folder, threading.Lock(), 0
		os.makedirs(folder, exist_ok=True)
		for name in os.listdir(folder):
			if name.endswith('.new'):
				os.remove(os.path.join(folder, name))

	def has_room(self):
		with self.lock:
			if time.time() - self.counted > 60:   # somebody else takes them away
				sizes = [entry.stat().st_size for entry in os.scandir(self.folder)]
				self.files, self.bytes, self.counted = len(sizes), sum(sizes), time.time()
			return self.files < MOST_FILES and self.bytes < MOST_BYTES and shutil.disk_usage(self.folder).free > FREE

	def put(self, data):
		name = '%s.zhm' % hashlib.sha256(data).hexdigest()[:32]
		path = os.path.join(self.folder, name)
		with self.lock:
			if not os.path.exists(path):
				with open(path + '.new', 'xb') as file:
					file.write(data)
				os.replace(path + '.new', path)
				self.files, self.bytes = self.files + 1, self.bytes + len(data)


class Handler(http.server.BaseHTTPRequestHandler):
	timeout = PATIENCE
	protocol_version = 'HTTP/1.0'   # one request for a connection
	server_version, sys_version = 'matches', ''

	def answer(self, status, word):
		body = word.encode('ascii')
		self.send_response_only(status)
		for name, value in (('Content-Type', 'text/plain'), ('Content-Length', str(len(body))), ('Cache-Control', 'no-store'), ('X-Content-Type-Options', 'nosniff')):
			self.send_header(name, value)
		self.end_headers()
		self.wfile.write(body)
		self.server.count(word)

	def do_POST(self):
		if self.path != PATH:
			return self.answer(404, 'nothing here')
		length = self.headers.get('Content-Length', '')
		if not (length.isascii() and length.isdigit() and len(length) < 9) or 'Transfer-Encoding' in self.headers:
			return self.answer(400, 'refused')
		if int(length) > zhm.LARGEST:
			return self.answer(413, 'too large')
		if not self.server.limits.take(self.headers.get('X-Real-IP', self.client_address[0])):
			return self.answer(429, 'later')
		if not may_send(self.headers.get('X-Code', '')):
			return self.answer(403, 'refused')
		data = self.rfile.read(int(length))
		try:
			match = zhm.parse(data, self.server.maps)
		except zhm.Refused:
			return self.answer(400, 'refused')
		if not self.server.store.has_room():
			return self.answer(503, 'full')
		self.server.store.put(zhm.write(match))   # our own writing of it, not what was sent
		self.answer(200, 'accepted')

	def send_error(self, code, message=None, explain=None):   # everything that is not a good request, without repeating a part of it
		try:
			self.answer(405 if code == 501 else 400, 'refused')
		except OSError:
			pass

	def log_message(self, *args):
		pass


class Server(http.server.ThreadingHTTPServer):
	daemon_threads, request_queue_size = True, 32

	def __init__(self, folder, port, host='0.0.0.0'):
		self.limits, self.store, self.maps = Limits(), Store(folder), read_maps()
		self.places, self.counts, self.lock, self.said = threading.Semaphore(AT_ONCE), {}, threading.Lock(), time.time()
		super().__init__((host, port), Handler)

	def process_request(self, request, address):
		if not self.places.acquire(timeout=2):
			return self.shutdown_request(request)
		try:
			super().process_request(request, address)
		except BaseException:
			self.places.release()
			raise

	def process_request_thread(self, request, address):
		def stop():
			try:
				request.shutdown(socket.SHUT_RDWR)
			except OSError:
				pass
		clock = threading.Timer(LONGEST, stop)   # somebody who sends one byte after another must not keep a place
		clock.daemon = True
		clock.start()
		try:
			super().process_request_thread(request, address)
		finally:
			clock.cancel()
			self.places.release()

	def handle_error(self, request, address):   # a broken connection, or a fault of ours: only what kind, never the data
		self.count(type(sys.exc_info()[1]).__name__)

	def count(self, word):
		"""The log has only how often what happened, once in an hour."""
		with self.lock:
			self.counts[word] = self.counts.get(word, 0) + 1
			if time.time() - self.said > 3600:
				print(time.strftime('%Y-%m-%d %H:%M'), self.counts, flush=True)
				self.counts, self.said = {}, time.time()


if __name__ == '__main__':
	if len(sys.argv) < 2:
		sys.exit(__doc__)
	Server(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 8080).serve_forever()
