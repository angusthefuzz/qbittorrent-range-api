"""Run only in a disposable Linux container with --network none."""

from pathlib import Path
import tempfile, hashlib, subprocess, sys, os, time, socket

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "examples"))
from read_range import fetch

if set(os.listdir("/sys/class/net")) != {"lo"}:
    raise SystemExit("requires isolated loopback only")
with tempfile.TemporaryDirectory() as d:
    root = Path(d)
    data = bytes((i * 31 + i // 637) % 256 for i in range(50013))
    (root / "data").write_bytes(data)
    hashes = b"".join(
        hashlib.sha1(data[i : i + 16384]).digest() for i in range(0, len(data), 16384)
    )
    info = (
        b"d6:lengthi50013e4:name4:data12:piece lengthi16384e6:pieces80:" + hashes + b"e"
    )
    key = hashlib.sha1(info).hexdigest()
    torrent = root / "test.torrent"
    torrent.write_bytes(b"d4:info" + info + b"e")
    proc = subprocess.Popen(
        [
            sys.argv[1],
            "--confirm-legal-notice",
            "--profile=" + d,
            "--save-path=" + d,
            str(torrent),
        ],
        env=dict(os.environ, HOME=d, TMPDIR=d, QBT_RANGE_API="1"),
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        for _ in range(100):
            time.sleep(0.1)
            paths = list(root.glob("qbt-range-*/range.sock"))
            if paths:
                break
        assert paths and proc.poll() is None, "no socket"
        path = str(paths[0])
        assert paths[0].parent.stat().st_mode & 0o077 == 0
        time.sleep(1)
        for pos, n, select in [(0, 1, False), (16000, 20000, True), (50012, 1, False)]:
            assert b"".join(fetch(path, key, pos, n, select, 8)) == data[pos : pos + n]
            time.sleep(0.15)
        for h, error in [(key, "bounds"), ("a" * 40, "unknown")]:
            try:
                list(fetch(path, h, 50012, 2))
            except ValueError as exc:
                assert str(exc) == "ERR " + error, str(exc)
            else:
                raise AssertionError("should have failed")
        print(
            "PASS: private socket, exact slices, select, last byte, bounds, unknown hash"
        )
    finally:
        proc.terminate()
        proc.wait(timeout=15)
