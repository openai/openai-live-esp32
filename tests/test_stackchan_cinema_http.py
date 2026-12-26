import importlib.util
import json
import sys
import threading
import time
import unittest
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
SPEC = importlib.util.spec_from_file_location(
    "stackchan_cinema", ROOT / "tools/stackchan_cinema.py"
)
assert SPEC and SPEC.loader
cinema = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(cinema)


class DummyPack:
    path = Path("/tmp")
    catalog = {"version": 2, "clips": []}

    def search(self, query):
        return [{"index": 0, "score": 1.0, "query": query}]


class StackChanCinemaHttpTest(unittest.TestCase):
    def test_ephemeral_port_origin_and_charset_content_type(self):
        holder = {}
        orig_server = cinema.ThreadingHTTPServer

        class CapturingServer(orig_server):
            def __init__(self, addr, handler):
                super().__init__(addr, handler)
                holder["server"] = self

        cinema.ThreadingHTTPServer = CapturingServer
        try:
            thread = threading.Thread(
                target=cinema.serve, args=(DummyPack(), 0), daemon=True
            )
            thread.start()
            for _ in range(50):
                if "server" in holder:
                    break
                time.sleep(0.02)
            server = holder["server"]
            port = server.server_port
            self.assertGreater(port, 0)
            for content_type in (
                "application/json",
                "application/json; charset=utf-8",
            ):
                req = urllib.request.Request(
                    f"http://127.0.0.1:{port}/api/search",
                    data=json.dumps({"query": "train"}).encode(),
                    headers={
                        "Origin": f"http://127.0.0.1:{port}",
                        "Content-Type": content_type,
                    },
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=2) as resp:
                    self.assertEqual(resp.status, 200)
                    body = json.loads(resp.read().decode())
                    self.assertEqual(body[0]["query"], "train")

            bad = urllib.request.Request(
                f"http://127.0.0.1:{port}/api/search",
                data=json.dumps({"query": "train"}).encode(),
                headers={
                    "Origin": "http://example.com",
                    "Content-Type": "application/json",
                },
                method="POST",
            )
            with self.assertRaises(urllib.error.HTTPError) as ctx:
                urllib.request.urlopen(bad, timeout=2)
            self.assertEqual(ctx.exception.code, 403)
        finally:
            cinema.ThreadingHTTPServer = orig_server
            if "server" in holder:
                holder["server"].shutdown()
                holder["server"].server_close()


if __name__ == "__main__":
    unittest.main()
