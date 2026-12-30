#!/usr/bin/env python3
"""Makes the file the settings page installs: the firmware followed by its signature.

    tools/sign.py [build/puckbox.bin] [puckbox.update]

The key is read from $PUCKBOX_KEY, or ~/.config/puckbox/update_key.pem. Needs openssl.
"""
import os
import subprocess
import sys


def raw_signature(der):
    """openssl gives SEQUENCE(INTEGER r, INTEGER s); the board wants r and s as 32 bytes each."""
    at = 2 if der[1] < 0x80 else 3
    out = b""
    for _ in range(2):
        size = der[at + 1]
        number = int.from_bytes(der[at + 2 : at + 2 + size], "big")
        out += number.to_bytes(32, "big")
        at += 2 + size
    return out


def main():
    source = sys.argv[1] if len(sys.argv) > 1 else "build/puckbox.bin"
    target = sys.argv[2] if len(sys.argv) > 2 else "puckbox.update"
    key = os.environ.get("PUCKBOX_KEY") or os.path.expanduser("~/.config/puckbox/update_key.pem")
    der = subprocess.run(["openssl", "dgst", "-sha256", "-sign", key, source], check=True, capture_output=True).stdout
    with open(source, "rb") as f:
        image = f.read()
    with open(target, "wb") as f:
        f.write(image + raw_signature(der))
    print(f"Wrote {target}")


if __name__ == "__main__":
    main()
