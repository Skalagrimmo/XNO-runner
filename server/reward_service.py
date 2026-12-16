"""Local test-only reward validator. No money, wallet, signing or payout API."""
import argparse
import hashlib
import json
import secrets
import sqlite3
import subprocess
import tempfile
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

MAX_BODY = 4 * 1024 * 1024
TTL = 3600

class Service:
    def __init__(self, database, verifier):
        self.database = database
        self.verifier = str(Path(verifier).resolve(strict=True))
        with sqlite3.connect(database) as db:
            db.execute("""CREATE TABLE IF NOT EXISTS challenges (
                id TEXT PRIMARY KEY, seed TEXT NOT NULL UNIQUE,
                expires INTEGER NOT NULL, digest TEXT, result TEXT)""")

    def challenge(self):
        with sqlite3.connect(self.database) as db:
            for _ in range(8):
                ident = secrets.token_hex(24)
                seed = str(secrets.randbits(64) or 1)
                expiry = int(time.time()) + TTL
                try:
                    db.execute("INSERT INTO challenges VALUES (?, ?, ?, NULL, NULL)",
                               (ident, seed, expiry))
                    return {"challenge_id": ident, "seed": seed,
                            "expires_at": expiry, "ruleset": 4, "mode": "test"}
                except sqlite3.IntegrityError:
                    continue
        raise RuntimeError("challenge allocation failed")

    def submit(self, ident, body):
        if not body or len(body) > MAX_BODY:
            return 413, {"error": "invalid body size"}
        digest = hashlib.sha256(body).hexdigest()
        with sqlite3.connect(self.database) as db:
            row = db.execute("SELECT seed, expires, digest, result FROM challenges WHERE id=?",
                             (ident,)).fetchone()
        if row is None:
            return 404, {"error": "unknown challenge"}
        seed, expiry, previous, result = row
        if previous is not None:
            if previous != digest:
                return 409, {"error": "challenge already consumed"}
            return 200, json.loads(result)
        if time.time() >= expiry:
            return 410, {"error": "challenge expired"}
        try:
            with tempfile.TemporaryDirectory() as directory:
                path = Path(directory) / "run.xnr"
                path.write_bytes(body)
                proc = subprocess.run([self.verifier, seed, str(path)],
                                      capture_output=True, timeout=10, check=False)
            if proc.returncode != 0:
                return 422, {"error": "replay rejected"}
            metrics = json.loads(proc.stdout)
        except (subprocess.TimeoutExpired, OSError, ValueError):
            return 503, {"error": "verifier unavailable"}
        result = {"challenge_id": ident, "mode": "test", "verified": True,
                  "reward_raw": "0", **metrics}
        with sqlite3.connect(self.database) as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT digest, result, expires FROM challenges WHERE id=?",
                             (ident,)).fetchone()
            if row[0] is not None:
                if row[0] != digest:
                    return 409, {"error": "challenge already consumed"}
                return 200, json.loads(row[1])
            if time.time() >= row[2]:
                return 410, {"error": "challenge expired"}
            db.execute("UPDATE challenges SET digest=?, result=? WHERE id=?",
                       (digest, json.dumps(result), ident))
        return 200, result

class Handler(BaseHTTPRequestHandler):
    def reply(self, status, payload):
        body = json.dumps(payload).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def setup(self):
        super().setup()
        self.connection.settimeout(15)

    def do_POST(self):
        if self.path == "/v1/challenges":
            if self.headers.get("Content-Length", "0") != "0" or self.headers.get("Transfer-Encoding"):
                self.reply(400, {"error": "empty request required"})
                return
            self.reply(201, self.server.service.challenge())
            return
        prefix = "/v1/runs/"
        if not self.path.startswith(prefix):
            self.reply(404, {"error": "unknown endpoint"})
            return
        ident = self.path[len(prefix):]
        if len(ident) != 48 or any(c not in "0123456789abcdef" for c in ident):
            self.reply(404, {"error": "unknown challenge"})
            return
        try:
            size = int(self.headers.get("Content-Length", ""))
        except ValueError:
            self.reply(411, {"error": "content length required"})
            return
        if self.headers.get("Transfer-Encoding") or not 0 < size <= MAX_BODY:
            self.reply(413, {"error": "invalid body size"})
            return
        body = self.rfile.read(size)
        if len(body) != size:
            self.reply(400, {"error": "truncated body"})
            return
        self.reply(*self.server.service.submit(ident, body))

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verifier", required=True)
    parser.add_argument("--db", default="reward-test.sqlite3")
    parser.add_argument("--port", type=int, default=8765)
    args = parser.parse_args()
    server = HTTPServer(("127.0.0.1", args.port), Handler)
    server.service = Service(args.db, args.verifier)
    print("TEST ONLY: http://127.0.0.1:" + str(args.port), flush=True)
    server.serve_forever()

if __name__ == "__main__":
    main()
