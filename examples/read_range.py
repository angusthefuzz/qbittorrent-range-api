#!/usr/bin/env python3
"""Write one byte range to stdout, reporting errors on stderr."""

import argparse, re, socket, sys


def fetch(path, infohash, offset, length, select=False, timeout=120):
    if not re.fullmatch("[a-fA-F0-9]{40}", infohash) or not (
        0 <= offset < 10**18 and 0 < length <= 512 * 1024 * 1024
    ):
        raise ValueError("Invalid v1 hash or range")
    mode = "select" if select else "read"
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(timeout)
        sock.connect(path)
        sock.sendall(f"{mode} {infohash} {offset} {length}\n".encode("ascii"))
        with sock.makefile("rb") as f:
            line = f.readline(128)
            if line != f"OK {length}\n".encode():
                raise ValueError(
                    line.decode("ascii", "replace").strip() or "busy or unavailable"
                )
            while length:
                chunk = f.read(min(length, 65536))
                if not chunk:
                    raise EOFError("truncated range")
                length -= len(chunk)
                yield chunk


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("socket")
    p.add_argument("hash")
    p.add_argument("offset", type=int)
    p.add_argument("length", type=int)
    p.add_argument(
        "--select",
        action="store_true",
        help="temporarily change torrent piece priorities",
    )
    args = p.parse_args()
    try:
        for part in fetch(
            args.socket, args.hash, args.offset, args.length, args.select
        ):
            sys.stdout.buffer.write(part)
    except (OSError, EOFError, ValueError) as err:
        sys.exit(f"range: {err}")
