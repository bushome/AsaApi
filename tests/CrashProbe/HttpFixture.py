"""Loopback-only HTTP fixture for the ASA test server. Stop with Ctrl+C."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from threading import Lock
from time import sleep

lock = Lock()
active = 0
peak = 0
completed = 0

class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        global active, peak, completed
        with lock:
            active += 1
            peak = max(peak, active)
        try:
            sleep(0.5)
            status = 503 if self.path == "/fail" else 200 if self.path == "/ok" else 404
            body = b"probe ok" if status == 200 else b"probe failure"
            self.send_response(status)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        finally:
            with lock:
                active -= 1
                completed += 1
                print(f"completed={completed} active={active} peak={peak}", flush=True)

if __name__ == "__main__":
    print("Listening on http://127.0.0.1:18765 (test server only)", flush=True)
    with ThreadingHTTPServer(("127.0.0.1", 18765), Handler) as server:
        server.serve_forever()
