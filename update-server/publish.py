#!/usr/bin/env python3
"""Publish a build to the update server.

Usage:
  python3 publish.py <version> <base-url> [path-to-BOOTX64.EFI]

Example (GitHub Releases, what CI does - base is the pinned
per-version download URL so the manifest hash matches that
release, never "latest"):
  python3 publish.py 1.15.42 https://github.com/massangoDa/MASSANGO-OS/releases/download/v1.15.42

Example (self-hosted update server, fallback):
  python3 publish.py 1.15.42 https://update.massango.jp
  # then upload public/ contents to that directory

Example (self-hosted):
  python3 publish.py 1.15.0 http://192.168.1.10:8080
  python3 server.py 8080
  # in MASSANGO OS: update url http://192.168.1.10:8080/manifest.txt
"""
import hashlib
import os
import shutil
import sys

here = os.path.dirname(os.path.abspath(__file__))
public = os.path.join(here, "public")


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    version, base = sys.argv[1], sys.argv[2].rstrip("/")
    efi = sys.argv[3] if len(sys.argv) > 3 else os.path.join(
        here, "..", "build", "BOOTX64.EFI")
    if not os.path.exists(efi):
        print(f"not found: {efi} (run `make uefi` first)")
        return 1
    os.makedirs(public, exist_ok=True)
    dst = os.path.join(public, "BOOTX64.EFI")
    shutil.copyfile(efi, dst)
    data = open(dst, "rb").read()
    sha = hashlib.sha256(data).hexdigest()
    manifest = (
        f"version={version}\n"
        f"url={base}/BOOTX64.EFI\n"
        f"size={len(data)}\n"
        f"sha256={sha}\n"
    )
    with open(os.path.join(public, "manifest.txt"), "w") as f:
        f.write(manifest)
    print(manifest)
    print(f"published v{version} ({len(data)} bytes) to {public}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
