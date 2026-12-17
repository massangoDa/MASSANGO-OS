#!/usr/bin/env python3
"""MASSANGO OS update server (stdlib only).

Serves ./public/manifest.txt and ./public/BOOTX64.EFI.
Run:  python3 server.py [port]        (default 8080)
Put it behind HTTPS (reverse proxy / existing site) for real use:
the OS verifies SHA-256 from the manifest, but the manifest itself
should travel over HTTPS so it cannot be swapped in transit.
"""
import http.server
import os
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "public")


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **kw):
        super().__init__(*a, directory=ROOT, **kw)

    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_message(self, fmt, *args):
        sys.stderr.write("%s - %s\n" % (self.address_string(), fmt % args))


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    os.makedirs(ROOT, exist_ok=True)
    print(f"MASSANGO update server on :{port}, root={ROOT}")
    http.server.ThreadingHTTPServer(("0.0.0.0", port), Handler).serve_forever()
