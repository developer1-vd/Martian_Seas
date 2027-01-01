# A stand-in for Supabase's API gateway on 127.0.0.1:54321, for tests/run.sh: it checks the
# apikey header like Supabase does, answers /auth/v1/health, and passes /rest/v1 to PostgREST
# (with the caller's address in X-Forwarded-For, as Supabase does).
import http.server, urllib.request, sys, json
KEY = "sb_publishable_TESTKEY123"
class H(http.server.BaseHTTPRequestHandler):
    def go(self):
        if self.headers.get("apikey") != KEY:
            b = json.dumps({"message": "Invalid API key", "hint": "Double check your Supabase `anon` or `service_role` API key."}).encode()
            self.send_response(401); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b); return
        if self.path == "/auth/v1/health":
            b = b'{"name":"GoTrue"}'
            self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b); return
        if self.path.startswith("/rest/v1/"): url = "http://127.0.0.1:3000/" + self.path[9:]
        else: self.send_response(404); self.end_headers(); return
        n = int(self.headers.get("Content-Length") or 0); body = self.rfile.read(n) if n else None
        h = {k: v for k, v in self.headers.items() if k.lower() in ("content-type", "authorization", "accept")}
        h["X-Forwarded-For"] = self.client_address[0]
        req = urllib.request.Request(url, data=body, headers=h, method=self.command)
        try: r = urllib.request.urlopen(req); code, data, ct = r.status, r.read(), r.headers.get("Content-Type", "")
        except urllib.error.HTTPError as e: code, data, ct = e.code, e.read(), e.headers.get("Content-Type", "")
        self.send_response(code); self.send_header("Content-Type", ct or "application/json"); self.send_header("Content-Length", str(len(data))); self.end_headers(); self.wfile.write(data)
    do_GET = do_POST = do_PUT = do_DELETE = do_PATCH = go
    def log_message(self, *a): pass
http.server.ThreadingHTTPServer(("127.0.0.1", 54321), H).serve_forever()
