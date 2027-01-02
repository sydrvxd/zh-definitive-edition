# A small web server for net.ps1, only for this computer: python server.py <folder> <file for the port>
# It sends files in parts as GitHub does and first sends the setup on to another address. /update.txt?... is the file of that name, see update.ps1. /control?mode=... sets what goes wrong,
# /control?count returns how many bytes of files were sent since the last mode.
import http.server, os, re, sys, threading, time, urllib.parse
folder, mode, sent, asked, lock = sys.argv[1], 'ok', 0, 0, threading.Lock()

class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *a): pass
    def answer(self, code, text=b'', **headers):
        self.send_response(code)
        for k, v in headers.items(): self.send_header(k.replace('_', '-'), v)
        self.send_header('Content-Length', str(len(text))); self.end_headers(); self.wfile.write(text)
    def do_GET(self):
        global mode, sent, asked
        u = urllib.parse.urlparse(self.path); name = os.path.basename(urllib.parse.unquote(u.path))
        if u.path == '/control':
            with lock:
                if u.query.startswith('mode='): mode, sent, asked = u.query[5:], 0, 0
                text = ('%d %d' % (sent, asked)).encode()
            return self.answer(200, text)
        if mode == 'gone' and not name.endswith('.txt'): return self.answer(404)
        if u.path.startswith('/release/'): return self.answer(302, Location='/files/%s?valid=%d' % (urllib.parse.quote(name), time.time()))
        file = os.path.join(folder, name); wanted = self.headers.get('Range', 'bytes=0-'); r = re.match(r'bytes=(\d+)-(\d*)$', wanted)
        if not os.path.isfile(file) or not r: return self.answer(404)
        if name.endswith('.txt'):
            with lock: asked += 1
            return self.answer(200, open(file, 'rb').read())
        if mode == 'expired' and time.time() - int(u.query[6:]) > 1: return self.answer(403)
        a, b = int(r[1]), min(int(r[2] or 1 << 60), os.path.getsize(file) - 1); size = b - a + 1
        with lock: asked += size > 1; number = asked
        self.send_response(206 if 'Range' in self.headers else 200); self.send_header('Content-Range', 'bytes %d-%d/%d' % (a, b, os.path.getsize(file))); self.send_header('Content-Length', str(size)); self.end_headers()
        with open(file, 'rb') as f:
            f.seek(a); left = size
            while left:
                data = f.read(min(left, 1 << 18))
                if size > 1:
                    if mode == 'cut' and number % 2 and left <= size // 2: self.close_connection = True; self.connection.close(); return   # every second answer ends in the middle
                    if mode.startswith('stop') and sent > int(mode[4:]) * 1000000: self.close_connection = True; self.connection.close(); return   # the line is dead after so many MB
                    if mode == 'hang' and number == 2 and left <= size // 2: time.sleep(7); self.close_connection = True; self.connection.close(); return   # the first answer after the text stands still
                    if mode == 'wrong' and number < 3 and left == size: data = bytes([data[0] ^ 1]) + data[1:]
                    if mode == 'bad' and left == size: data = bytes([data[0] ^ 1]) + data[1:]
                    if mode.startswith('slow'): time.sleep(len(data) / 1e6 / int(mode[4:]))
                    with lock: sent += len(data)
                self.wfile.write(data); left -= len(data)

class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True
    def handle_error(self, *a): pass
s = Server(('127.0.0.1', 0), Handler)
with open(sys.argv[2] + '.new', 'w') as f: f.write(str(s.server_address[1]))
os.replace(sys.argv[2] + '.new', sys.argv[2]); s.serve_forever()
