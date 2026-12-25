# qBittorrent Range API

Experimental native patch for **qBittorrent-nox 5.3.2** on Linux with Qt 6 and libtorrent 2. Read a byte interval from a torrent already in your session. A local client can optionally request a temporary piece selection. No HTTP endpoint, new TCP listener, or permanent upstream fork. Not an official qBittorrent product or a drop-in plugin.

## Build and test

```sh
docker build -t range-reader-test .
docker run --rm --network none range-reader-test
```

The Dockerfile fetches the pinned upstream commit and builds from source. The test starts a disposable profile and checks slices of generated local data. The container is a development environment, not a production image. To build in an existing clean upstream checkout at `63f379494f2a95a49a977b235e5f48f06e883877`, apply `patches/range.patch` with `git apply`, copy `src/range_reader.inc` into `src/base/bittorrent/`, and rebuild using the CMake flags in the Dockerfile.

## Try it

Start your patched client with `QBT_RANGE_API=1`. Look for `QBT_RANGE_SOCKET=` in the startup diagnostics. Use only with a dedicated test profile and content you have permission to access. Add your public v1 torrent normally, then use its 40-character info hash:

```sh
python3 examples/read_range.py "$SOCKET" "$HASH" 16380 16 > slice.part
```

Offsets start at zero across the **entire torrent**, including file boundaries and padding. The example reads 16 bytes crossing a 16 KiB boundary. Check the process exit code before consuming output; a failure can leave a partial file.

Default `read` waits for existing pieces without changing priorities. `--select` temporarily sets the covering pieces to normal priority and others to zero for an incomplete torrent. It does not start stopped torrents, change sharing rules, guarantee bandwidth savings, or prevent already queued requests. Normal BitTorrent network and upload behavior applies. Use only on a dedicated torrent: concurrent file priority changes or a crash may leave priorities changed. Restoration is best effort, skipped if the mask changed. This is **not** the full transfer manager or a metadata acquisition service.

## Protocol and trust boundary

One local socket connection at a time. Any process with the same effective Linux UID can read torrent bytes and modify selection. Leave the environment switch unset on shared accounts. The server uses a fresh private temporary directory, a user-only socket and peer credential checks. Do not forward the socket over a network.

Send one ASCII line: `read HASH OFFSET LENGTH` or `select HASH OFFSET LENGTH`, terminated by LF. Expect `OK LENGTH` plus LF, then exactly LENGTH raw bytes. A refusal may return `ERR reason` plus LF or close the socket. Early EOF is failure. Limits: 512 MiB per request, 64 MiB pieces, four million pieces, five seconds for the header and one hour per connection. No private, v2 or hybrid torrents. No file paths, URLs or magnets are accepted.

## License

Extension code: GPL-3.0-or-later (see LICENSE). Upstream patch context retains its original notices; see UPSTREAM-COPYING and the original source headers. No upstream binaries are distributed here.
