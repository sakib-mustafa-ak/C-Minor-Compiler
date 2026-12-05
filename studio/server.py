"""Loopback-only HTTP adapter for CMinor Studio."""

import argparse
import csv
from collections import Counter
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import socket
from threading import Lock
from urllib.parse import urlsplit

from compiler.driver import VERSION
from compiler.llvm_backend import TARGET
from compiler.toolchain import BackendError, llvm_version
from .pipeline import ROOT, STAGES, compile_source, examples

STATIC = Path(__file__).with_name("static")
SOURCE_LIMIT = 48 * 1024
BODY_LIMIT = 6 * SOURCE_LIMIT + 4096
FILES = {"/": ("index.html", "text/html"), "/studio.css": ("studio.css", "text/css"),
         "/studio.js": ("studio.js", "text/javascript")}
DOCS = {"guide": "STUDIO.md", "language": "LANGUAGE.md", "ir": "IR_REFERENCE.md",
        "llvm": "LLVM_LOWERING.md", "review": "M6_REVIEW.md"}


def verification():
    evidence = ROOT / "evidence" / "m6"
    acceptance = json.loads((evidence / "acceptance.json").read_text())
    robustness = json.loads((evidence / "robustness.json").read_text())
    with (ROOT / "docs" / "traceability.csv").open(newline="") as stream:
        ledger = list(csv.DictReader(stream))
    log = (evidence / "clean-copy.txt").read_text().splitlines()
    regression = next((line for line in log if line.startswith("Ran ") and " tests in " in line), None)
    return {
        "acceptance": {key: acceptance[key] for key in ("total", "positive", "negative", "passed")},
        "robustness": {key: robustness[key] for key in ("total", "failures", "crashes", "timeouts")},
        "regression": regression,
        "requirements": dict(Counter(row["Status"] for row in ledger)),
        "open": [{"id": row["Requirement ID"], "issue": row["Outstanding issue"]}
                 for row in ledger if row["Status"] != "PASS"],
        "evidence": "evidence/m6/acceptance.json · robustness.json · clean-copy.txt · docs/traceability.csv",
        "date": datetime.fromtimestamp((evidence / "acceptance.json").stat().st_mtime, timezone.utc).isoformat(),
    }


class Handler(BaseHTTPRequestHandler):
    server_version = "CMinorStudio"

    def setup(self):
        super().setup()
        self.connection.settimeout(5)

    def local_request(self):
        port = self.server.server_port
        hosts = {f"127.0.0.1:{port}", f"localhost:{port}"}
        host = self.headers.get("Host")
        origin = self.headers.get("Origin")
        return host in hosts and (origin is None or origin == f"http://{host}")

    def response_headers(self, status, mime, length=None):
        self.send_response(status)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Security-Policy",
                         "default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; "
                         "connect-src 'self'; frame-ancestors 'none'; base-uri 'none'")
        if length is not None:
            self.send_header("Content-Length", str(length))
        self.end_headers()

    def send_bytes(self, mime, data, status=200):
        self.response_headers(status, mime, len(data))
        self.wfile.write(data)

    def send_json(self, data, status=200):
        self.send_bytes("application/json", json.dumps(data).encode("utf-8"), status)

    def do_GET(self):
        if not self.local_request():
            self.send_json({"error": "Studio accepts local same-origin requests only."}, 403)
            return
        path = urlsplit(self.path).path
        if path in FILES:
            asset, mime = FILES[path]
            self.send_bytes(mime, (STATIC / asset).read_bytes())
        elif path == "/api/workspace":
            self.send_json({"examples": list(self.server.examples.values()), "compiler": VERSION,
                            "target": TARGET, "llvm": self.server.llvm, "sourceLimit": SOURCE_LIMIT})
        elif path == "/api/verification":
            try:
                self.send_json(verification())
            except (OSError, ValueError, KeyError):
                self.send_json({"error": "Verification reports are missing or unreadable."}, 503)
        elif path.startswith("/docs/") and path[6:] in DOCS:
            self.send_bytes("text/plain", (ROOT / "docs" / DOCS[path[6:]]).read_bytes())
        else:
            self.send_json({"error": "Unknown resource."}, 404)

    def do_POST(self):
        if not self.local_request():
            self.send_json({"error": "Studio accepts local same-origin requests only."}, 403)
            return
        if self.path != "/api/compile":
            self.send_json({"error": "Unknown resource."}, 404)
            return
        if self.headers.get_content_type() != "application/json" or self.headers.get("Transfer-Encoding"):
            self.send_json({"error": "Expected a JSON request with Content-Length."}, 415)
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if not 0 < length <= BODY_LIMIT:
                self.send_json({"error": "Request exceeds the Studio body limit."}, 413)
                return
            payload = json.loads(self.rfile.read(length))
            if not isinstance(payload, dict):
                raise ValueError
            action, source = payload["action"], payload["source"]
            key = payload.get("example")
            if (action not in ("check", "compile", "run") or not isinstance(source, str)
                    or not isinstance(key, str)):
                raise ValueError
            if len(source.encode("utf-8")) > SOURCE_LIMIT:
                self.send_json({"error": f"Studio accepts up to {SOURCE_LIMIT} source bytes."}, 413)
                return
        except (KeyError, ValueError, UnicodeError, socket.timeout):
            self.send_json({"error": "Invalid or incomplete compilation request."}, 400)
            return
        example = self.server.examples.get(key)
        if action == "run" and (not example or not example["runnable"] or source != example["source"]):
            self.send_json({"error": "Run Example requires an unchanged trusted example."}, 403)
            return
        if not self.server.compile_lock.acquire(blocking=False):
            self.send_json({"error": "A compilation is already running."}, 409)
            return
        try:
            self.stream_compile(source, example["filename"] if example else "workspace.cm", action)
        finally:
            self.server.compile_lock.release()

    def stream_compile(self, source, filename, action):
        active = "lex"

        def emit(event):
            nonlocal active
            if event.get("status") == "running" and event.get("stage") in STAGES:
                active = event["stage"]
            self.wfile.write((json.dumps(event, ensure_ascii=True) + "\n").encode("ascii"))
            self.wfile.flush()

        try:
            self.response_headers(200, "application/x-ndjson")
            compile_source(source, filename, action, emit)
            emit({"done": True})
        except (BrokenPipeError, ConnectionResetError, socket.timeout):
            return
        except Exception as error:
            self.log_error("Studio pipeline error: %s", error)
            try:
                emit({"stage": active, "status": "failed", "diagnostics": [
                    {"code": "INTERNAL_ERROR", "severity": "error", "message": "Studio pipeline interrupted. See server log."}]})
                emit({"done": True})
            except OSError:
                return


def create_server(port):
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    server.compile_lock = Lock()
    server.examples = examples()
    try:
        server.llvm = llvm_version()
    except BackendError:
        server.llvm = "LLVM unavailable"
    return server


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8765)
    with create_server(parser.parse_args().port) as server:
        print(f"CMinor Studio http://127.0.0.1:{server.server_port}/", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
