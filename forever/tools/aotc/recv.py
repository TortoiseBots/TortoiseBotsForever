import http.server, os, re, sys, time

def run_dir(base, stamp=None):
    """A fresh directory for one receiver session.

    A capture the scraper refused leaves no file behind, and a receiver started later cannot add to or overwrite an
    earlier session's dumps, so a convert of one run never mixes in a dump from another.
    """
    stem = 'run-' + (stamp or time.strftime('%Y%m%d-%H%M%S', time.gmtime()))
    path, n = os.path.join(base, stem), 1
    while True:
        try:
            os.makedirs(path)
            return path
        except FileExistsError:
            n += 1
            path = os.path.join(base, '%s-%d' % (stem, n))

OUT = None

class H(http.server.BaseHTTPRequestHandler):
    def cors(self):
        self.send_header('Access-Control-Allow-Origin', '*')
        self.send_header('Access-Control-Allow-Headers', '*')
        self.send_header('Access-Control-Allow-Methods', 'POST, OPTIONS')
        self.send_header('Access-Control-Allow-Private-Network', 'true')
    def do_OPTIONS(self):
        self.send_response(204); self.cors(); self.end_headers()
    def do_POST(self):
        n = int(self.headers.get('Content-Length', 0)); body = self.rfile.read(n)
        name = re.sub(r'[^a-z0-9_-]', '_', self.path.strip('/').lower()) or 'dump'
        tmp = os.path.join(OUT, name + '.json.part')
        with open(tmp, 'wb') as f: f.write(body)
        os.replace(tmp, os.path.join(OUT, name + '.json'))
        self.send_response(200); self.cors(); self.end_headers(); self.wfile.write(b'ok')
    def log_message(self, *a): pass

def main():
    global OUT
    OUT = run_dir(sys.argv[1])
    print('saving dumps into ' + OUT, flush=True)
    http.server.HTTPServer(('127.0.0.1', 8799), H).serve_forever()

if __name__ == '__main__':
    main()
