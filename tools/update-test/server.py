# HTTPS server of the update test: DIR/latest/download/hermos-update.txt, DIR/download/<file>; with ranges
import http.server, ssl, sys, os, re
root, crt, key = sys.argv[1:4]
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def do_GET(s):
        p = os.path.normpath(root + s.path)
        if not p.startswith(root) or not os.path.isfile(p): s.send_response(404); s.send_header('Content-Length', '0'); s.end_headers(); return
        n = os.path.getsize(p); m = re.match(r'bytes=(\d+)-$', s.headers.get('Range') or ''); a = int(m.group(1)) if m else 0
        s.send_response(206 if m else 200); s.send_header('Content-Length', str(n - a))
        if m: s.send_header('Content-Range', f'bytes {a}-{n-1}/{n}')
        s.end_headers(); f = open(p, 'rb'); f.seek(a)
        while b := f.read(1 << 20): s.wfile.write(b)
c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(crt, key)
h = http.server.ThreadingHTTPServer(('127.0.0.1', 8443), H); h.socket = c.wrap_socket(h.socket, server_side=True); h.serve_forever()
