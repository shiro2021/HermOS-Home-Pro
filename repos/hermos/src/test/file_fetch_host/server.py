import http.server, sys, time
def body(n): return bytes((i*7 + i//251) & 255 for i in range(n))
cuts = {}
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *a): pass
    def do_GET(s):
        p = s.path.strip('/').split('/'); k = p[0]; n = int(p[1]) if len(p) > 1 else 0
        def head(code, **h):
            s.send_response(code); [s.send_header(a.replace('_', '-'), str(b)) for a, b in h.items()]; s.send_header('Connection', 'close'); s.end_headers(); s.close_connection = True
        rng = s.headers.get('Range'); at = int(rng[6:].split('-')[0]) if rng else 0
        if k == 'file': d = body(n); head(206 if at else 200, Content_Length=n - at, Content_Type='video/mp4', **({'Content_Range': f'bytes {at}-{n-1}/{n}'} if at else {})); s.wfile.write(d[at:])
        elif k in ('cut', 'norange', 'always_cut'):
            c = cuts[k] = cuts.get(k, 0) + 1; d = body(n); a = at if k != 'norange' else 0
            head(206 if a else 200, Content_Length=n - a, Content_Type='video/mp4', **({'Content_Range': f'bytes {a}-{n-1}/{n}'} if a else {}))
            if k == 'always_cut': return
            s.wfile.write(d[a:a + 450000] if c < 4 and k == 'cut' or c < 2 else d[a:])
        elif k == 'nosize': head(200, Content_Type='audio/mpeg'); s.wfile.write(body(n))
        elif k == 'redirect': head(302, Location='/file/5000', Content_Length=0)
        elif k == 'page': head(200, Content_Type='text/html; charset=utf-8', Content_Length=5); s.wfile.write(b'hello')
        elif k == 'slow':
            head(200, Content_Type='video/mp4', Content_Length=10**8)
            try:
                for _ in range(200): s.wfile.write(b'x'*20000); time.sleep(.01)
            except OSError: pass
        else: head(404, Content_Length=3); s.wfile.write(b'no\n')
http.server.ThreadingHTTPServer(('127.0.0.1', int(sys.argv[1])), H).serve_forever()
