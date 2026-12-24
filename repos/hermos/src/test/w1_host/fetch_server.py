"""Badly behaving web server for fetch.cc"""
import gzip, http.server, sys

class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, code, body=b"", **headers):
        self.send_response(code)
        for k, v in headers.items(): self.send_header(k.replace("_", "-"), v)
        self.end_headers()
        try: self.wfile.write(body)
        except OSError: pass
    def do_GET(self):
        p = self.path
        html = dict(Content_Type="text/html; charset=windows-1251")
        if   p == "/ok":        self.send(200, b"<title>x</title><p>hello</p>", **html)
        elif p == "/redirect":  self.send(302, Location="/ok")
        elif p == "/loop":      self.send(302, Location="/loop")
        elif p == "/file":      self.send(302, Location="file:///etc/passwd")
        elif p == "/big":       self.send(200, b"x" * (5 << 20), **html)
        elif p == "/gzip":      self.send(200, gzip.compress(b"<p>unpacked</p>"), Content_Encoding="gzip", **html)
        elif p == "/bomb":      self.send(200, gzip.compress(b"\0" * (50 << 20)), Content_Encoding="gzip", **html)
        elif p == "/forbidden": self.send(403, b"<p>Are you a robot?</p>", **html)
        elif p == "/image":     self.send(200, b"\x89PNG", Content_Type="image/png")
        else:                   self.send(404, b"nope", **html)

http.server.ThreadingHTTPServer(("127.0.0.1", 8099), H).serve_forever()
