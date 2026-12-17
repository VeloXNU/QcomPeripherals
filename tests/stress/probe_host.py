#!/usr/bin/env python3
"""Lightweight LAN receiver for BleProbe CoreBluetooth end-to-end telemetry."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import sys
import time
import urllib.parse
import uuid


def passed(sample: dict) -> bool:
    return (
        int(sample.get("central", -1)) == 5
        and int(sample.get("cb", 0)) >= 1
        and int(sample.get("adv_ok", 0)) == 1
        and int(sample.get("disc", 0)) >= 1
        and int(sample.get("conn", 0)) >= 1
        and int(sample.get("svc", 0)) >= 1
        and int(sample.get("reads", 0)) >= 1
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("address", help="LAN bind IPv4 address")
    parser.add_argument("session", type=uuid.UUID, help="Session UUID")
    parser.add_argument("--port", type=int, default=48761)
    parser.add_argument("--seconds", type=int, default=360)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--require-pass", action="store_true")
    args = parser.parse_args()

    prefix = f"/{args.session}/"
    start = time.monotonic()
    samples: list[dict] = []
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text("")

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def do_GET(self):
            if not self.path.startswith(prefix):
                self.send_response(404)
                self.end_headers()
                return
            rel = self.path[len(prefix):]
            parsed = urllib.parse.urlsplit(rel)
            elapsed = round(time.monotonic() - start, 3)
            if parsed.path == "hello":
                print(f"[{elapsed:7.3f}] hello from {self.client_address[0]}", flush=True)
            elif parsed.path == "probe":
                qs = urllib.parse.parse_qs(parsed.query)
                row = {"elapsed": elapsed, "peer": self.client_address[0]}
                for k, v in qs.items():
                    row[k] = int(v[0]) if v[0].lstrip("-").isdigit() else v[0]
                samples.append(row)
                line = json.dumps(row, sort_keys=True)
                with args.out.open("a") as fh:
                    fh.write(line + "\n")
                print(f"[{elapsed:7.3f}] {line}", flush=True)
            else:
                self.send_response(404)
                self.end_headers()
                return
            self.send_response(200)
            self.send_header("Content-Length", "0")
            self.send_header("Connection", "close")
            self.end_headers()

        def log_message(self, format, *args):
            return

    server = ThreadingHTTPServer((args.address, args.port), Handler)
    server.timeout = 0.5
    deadline = start + args.seconds
    try:
        while time.monotonic() < deadline:
            server.handle_request()
            if samples and int(samples[-1].get("done", 0)) == 1 and passed(samples[-1]):
                break
    finally:
        server.server_close()

    ok = bool(samples and any(passed(s) for s in samples))
    print(f"FINAL samples={len(samples)} pass={ok} last={samples[-1] if samples else None}", flush=True)
    if args.require_pass and not ok:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
