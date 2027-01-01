"""Shared loopback transport for local research UIs, with no directory serving."""
from http.server import BaseHTTPRequestHandler, HTTPServer
from contextlib import contextmanager, redirect_stderr, redirect_stdout
import json
import secrets
import traceback
from urllib.parse import parse_qs, urlparse

MAX_BODY = 2_000_000


@contextmanager
def console_log(path):
    if path is None:
        yield
        return
    with path.open('a',encoding='utf-8',buffering=1) as stream, redirect_stdout(stream), redirect_stderr(stream):
        try:
            yield
        except BaseException:
            traceback.print_exc()
            raise


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, value, code=200):
        if isinstance(value, tuple):
            body, kind, headers = value
        else:
            body, kind, headers = json.dumps(value, ensure_ascii=False, allow_nan=False).encode(), "application/json", {}
        self.send_response(code)
        for name, text in {"Content-Type":kind,"Content-Length":str(len(body)),
                "Cache-Control":"no-store","X-Content-Type-Options":"nosniff",
                "Content-Security-Policy":"default-src 'self'; img-src 'self' blob:; style-src 'self'; connect-src 'self'; frame-ancestors 'none'",
                **headers}.items():
            self.send_header(name, text)
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass  # A superseded browser request may have been cancelled.

    def authorized(self):
        origin = self.headers.get("Origin")
        return (secrets.compare_digest(self.headers.get("X-IPR-Token", ""), self.server.token)
                and origin in {None, f"http://127.0.0.1:{self.server.server_port}"})

    def do_GET(self):
        parsed = urlparse(self.path)
        static = {"/":("index.html","text/html; charset=utf-8"),
            "/app.js":("app.js","text/javascript; charset=utf-8"),
            "/style.css":("style.css","text/css; charset=utf-8")}
        if parsed.path in static:
            name, kind = static[parsed.path]
            return self.send(((self.server.ui/name).read_bytes(),kind,{}))
        if not self.authorized():
            return self.send({"error":"Accès local non autorisé"},403)
        self.dispatch(lambda:self.server.get_api(parsed.path,parse_qs(parsed.query)))

    def do_POST(self):
        if not self.authorized() or self.headers.get("Content-Type") != "application/json":
            return self.send({"error":"Accès local non autorisé"},403)
        def invoke():
            length = int(self.headers.get("Content-Length", "0"))
            if not 0 < length <= MAX_BODY:
                raise ValueError("Requête trop grande ou vide")
            self.connection.settimeout(10)
            return self.server.post_api(self.path,json.loads(self.rfile.read(length)))
        self.dispatch(invoke)

    def dispatch(self, callback):
        try:
            result = callback()
            if result is None:
                return self.send({"error":"Chemin inconnu"},404)
            self.send(result)
        except (KeyError,ValueError,TypeError,OSError) as error:
            self.send({"error":str(error)},400)
        except (RuntimeError,MemoryError) as error:
            self.send({"error":str(error)},503)


def create_server(ui, get_api, post_api, port=0):
    server = HTTPServer(("127.0.0.1",port),Handler)
    server.token=secrets.token_urlsafe(32)
    server.ui,server.get_api,server.post_api=ui,get_api,post_api
    return server,server.token
