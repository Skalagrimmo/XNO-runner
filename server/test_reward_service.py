import json
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from reward_service import Service

VERIFIER, FIXTURE = (str(Path(p).resolve()) for p in sys.argv[1:3])
sys.argv = sys.argv[:1]

class RewardTest(unittest.TestCase):
    def test_challenge_and_idempotency(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            db = root / "test.db"
            service = Service(db, VERIFIER)
            c = service.challenge()
            replay = root / "run.xnr"
            subprocess.run([FIXTURE, c["seed"], str(replay)], check=True)
            body = replay.read_bytes()
            ident = c["challenge_id"]
            self.assertEqual(service.submit(ident, b"invalid")[0], 422)
            status, result = service.submit(ident, body)
            self.assertEqual(status, 200)
            self.assertTrue(result["verified"])
            self.assertEqual(result["reward_raw"], "0")
            self.assertGreater(result["score"], 0)
            restarted = Service(db, VERIFIER)
            self.assertEqual(restarted.submit(ident, body), (200, result))
            self.assertEqual(restarted.submit(ident, body + b"\n")[0], 409)
            other = service.challenge()
            self.assertEqual(service.submit(other["challenge_id"], body)[0], 422)
            with sqlite3.connect(db) as conn:
                conn.execute("UPDATE challenges SET expires=0 WHERE id=?",
                             (other["challenge_id"],))
            self.assertEqual(service.submit(other["challenge_id"], body)[0], 410)
            self.assertEqual(service.submit("0" * 48, body)[0], 404)
            self.assertEqual(service.submit(ident, b"x" * (4 * 1024 * 1024 + 1))[0], 413)

if __name__ == "__main__":
    unittest.main()
