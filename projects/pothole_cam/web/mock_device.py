#!/usr/bin/env python3
"""Fake pothole device for testing relay.html without the board.

Serves GET /frame.jpg and GET /detections.json in the same format as the
device firmware, with CORS and no-store headers. Stdlib only.

Detections follow a 20 s script: clear road, one pothole, two potholes,
error status, then repeat.

    python3 mock_device.py [--port 8787] [--bind 127.0.0.1]
"""
import argparse
import json
import pathlib
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = pathlib.Path(__file__).resolve().parent
FRAMES = [p.read_bytes() for p in sorted((HERE / "mock").glob("frame*.jpg"))]
START = time.monotonic()
THRESHOLD = 0.50

BOX_A = {"label": "pothole", "confidence": 0.830, "x": 160, "y": 300, "w": 160, "h": 80}
BOX_B = {"label": "pothole", "confidence": 0.640, "x": 60, "y": 155, "w": 100, "h": 50}
BOX_LOW = {"label": "pothole", "confidence": 0.310, "x": 300, "y": 60, "w": 60, "h": 40}

# (seconds, status, detections)
SCRIPT = [
    (5, "online", []),
    (5, "online", [BOX_A]),
    (5, "online", [BOX_A, BOX_B, BOX_LOW]),
    (5, "error", []),
]
PERIOD = sum(s[0] for s in SCRIPT)


def detections():
    t = (time.monotonic() - START) % PERIOD
    for dur, status, dets in SCRIPT:
        if t < dur:
            break
        t -= dur
    seq = int((time.monotonic() - START) / 0.8)
    potholes = [d for d in dets if d["confidence"] >= THRESHOLD]
    return {
        "status": status,
        "camera": status != "error",
        "preview_fps": 14,
        "model_ms": 812,
        "seq": seq,
        "age_ms": int(((time.monotonic() - START) % 0.8) * 1000),
        "threshold": THRESHOLD,
        "frame": {"width": 480, "height": 480},
        "count": len(potholes),
        "detections": dets,
    }


class Handler(BaseHTTPRequestHandler):
    def _send(self, code, ctype, body):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        if path == "/frame.jpg":
            i = int((time.monotonic() - START) * 4) % len(FRAMES)
            self._send(200, "image/jpeg", FRAMES[i])
        elif path == "/detections.json":
            self._send(200, "application/json", json.dumps(detections()).encode())
        else:
            self._send(404, "text/plain", b"not found\n")

    def log_message(self, *args):
        pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8787)
    ap.add_argument("--bind", default="127.0.0.1")
    a = ap.parse_args()
    if not FRAMES:
        raise SystemExit("no mock/frame*.jpg files found")
    print(f"mock device on http://{a.bind}:{a.port}  (script period {PERIOD}s)")
    ThreadingHTTPServer((a.bind, a.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
