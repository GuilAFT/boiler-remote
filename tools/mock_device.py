#!/usr/bin/env python3
"""Fake boiler-maldito on localhost, for working on the dashboard without the ESP32.

Serves main/dashboard.html and the same HTTP API as main/server.c, backed by
simulated readings and a servo that takes time to reach its target.

    python3 tools/mock_device.py            # http://localhost:8080
    python3 tools/mock_device.py --port 9000 --days 10 --seed 7

Standard library only.
"""

import argparse
import json
import math
import random
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

# Keep in sync with main/config.h
SAMPLE_INTERVAL_S = 5 * 60
HISTORY_LEN = 2880
SERVO_US_AT_MIN, SERVO_US_AT_MAX = 500, 2500
SERVO_STEP_US, SERVO_PERIOD_S = 20, 0.020

DASHBOARD = Path(__file__).resolve().parent.parent / "main" / "dashboard.html"


def simulate(days: float, seed: int):
    """Bathroom temperature/humidity next to an electric water heater, one reading per slot."""
    rng = random.Random(seed)
    n = min(HISTORY_LEN, int(days * 86400 / SAMPLE_INTERVAL_S))
    start = time.time() - (n - 1) * SAMPLE_INTERVAL_S
    temp, hum = [], []
    shower_until = -1
    drift = 0.0
    for i in range(n):
        t = time.localtime(start + i * SAMPLE_INTERVAL_S)
        h = t.tm_hour + t.tm_min / 60
        # Warmer around the morning and evening showers, cooler overnight.
        heat = 3.2 * math.exp(-((h - 7.5) ** 2) / 2) + 4.0 * math.exp(-((h - 20) ** 2) / 5)
        day = 1.5 * math.sin((h - 9) / 24 * 2 * math.pi)
        drift += rng.gauss(0, 0.03)
        drift *= 0.98
        if t.tm_min < 5 and t.tm_hour in (7, 21) and rng.random() < 0.8:
            shower_until = i + rng.randint(5, 9)
        shower = 18 if i <= shower_until else 0
        temp.append(round(19 + heat + day + drift + rng.gauss(0, 0.12)))
        hum.append(round(min(95, 52 - 1.2 * heat + shower + rng.gauss(0, 0.8))))
    # The DHT11 occasionally fails a whole slot (3 attempts, bad CRC).
    for i in rng.sample(range(n), k=max(1, n // 400)):
        temp[i] = hum[i] = None
    return start, temp, hum


class Device:
    def __init__(self, days, seed):
        self.start, self.temp, self.hum = simulate(days, seed)
        self.us_target = 500 + 2000 * 62 // 100
        self.us_from = self.us_target
        self.moved_at = 0.0

    def newest_age_s(self):
        if not self.temp:
            return None
        newest = self.start + (len(self.temp) - 1) * SAMPLE_INTERVAL_S
        return int(time.time() - newest)

    def servo(self):
        steps = abs(self.us_target - self.us_from) / SERVO_STEP_US
        moving = time.time() - self.moved_at < steps * SERVO_PERIOD_S + 1.5
        span = SERVO_US_AT_MAX - SERVO_US_AT_MIN
        pos = round((self.us_target - SERVO_US_AT_MIN) * 100 / span)
        return {"pos": max(0, min(100, pos)), "us": self.us_target, "moving": moving}

    def move_to(self, us):
        self.us_from = self.servo()["us"]
        self.us_target = max(500, min(2500, us))
        self.moved_at = time.time()


class Handler(BaseHTTPRequestHandler):
    device: Device

    def send(self, code, body, ctype):
        data = body if isinstance(body, bytes) else body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        d, path = self.device, urlparse(self.path).path
        if path == "/":
            self.send(200, DASHBOARD.read_bytes(), "text/html; charset=utf-8")
        elif path == "/data.json":
            body = {"interval_s": SAMPLE_INTERVAL_S, "capacity": HISTORY_LEN,
                    "newest_age_s": d.newest_age_s(), "temp": d.temp, "hum": d.hum}
            self.send(200, json.dumps(body, separators=(",", ":")), "application/json")
        elif path == "/data.csv":
            age, n = d.newest_age_s() or 0, len(d.temp)
            rows = ["seconds_ago,temp_c,humidity_pct"]
            for i, (t, h) in enumerate(zip(d.temp, d.hum)):
                ago = age + (n - 1 - i) * SAMPLE_INTERVAL_S
                rows.append(f"{ago},{'' if t is None else t},{'' if h is None else h}")
            self.send(200, "\n".join(rows) + "\n", "text/csv")
        elif path == "/boiler":
            self.send(200, json.dumps(d.servo()), "application/json")
        else:
            self.send(404, "not found", "text/plain")

    def do_POST(self):
        url = urlparse(self.path)
        if url.path != "/boiler":
            return self.send(404, "not found", "text/plain")
        q = {k: v[0] for k, v in parse_qs(url.query).items()}
        try:
            if "pos" in q:
                pos = max(0, min(100, int(q["pos"])))
                self.device.move_to(SERVO_US_AT_MIN + (SERVO_US_AT_MAX - SERVO_US_AT_MIN) * pos // 100)
            elif "us" in q:
                self.device.move_to(int(q["us"]))
            else:
                raise ValueError
        except ValueError:
            return self.send(400, "use ?pos=0..100 or ?us=500..2500", "text/plain")
        self.send(200, json.dumps(self.device.servo()), "application/json")

    def log_message(self, fmt, *args):
        pass


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--days", type=float, default=4, help="history to simulate (max 10)")
    ap.add_argument("--seed", type=int, default=3)
    args = ap.parse_args()

    Handler.device = Device(args.days, args.seed)
    print(f"mock boiler-maldito on http://localhost:{args.port}")
    ThreadingHTTPServer(("127.0.0.1", args.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
