FROM alpine:3.24 AS build
RUN apk add --no-cache build-base cmake ninja qt6-qtbase-dev qt6-qttools-dev qt6-qtbase-private-dev boost-dev libtorrent-rasterbar-dev openssl-dev zlib-dev pkgconf git python3
WORKDIR /src
RUN git init && git fetch --depth=1 https://github.com/qbittorrent/qBittorrent.git 63f379494f2a95a49a977b235e5f48f06e883877 && git checkout --detach FETCH_HEAD && test "$(git rev-parse HEAD)" = 63f379494f2a95a49a977b235e5f48f06e883877
COPY patches/range.patch /range.patch
RUN git apply --check /range.patch && git apply /range.patch
COPY src/range_reader.inc src/base/bittorrent/
RUN cmake -G Ninja -S . -B /build -DGUI=OFF -DWEBUI=ON -DPLUGINS=OFF -DSTACKTRACE=OFF -DSYSTEMD=OFF -DCMAKE_BUILD_TYPE=Release && cmake --build /build -j 3
COPY examples/ /ext/examples/
COPY tests/ /ext/tests/
CMD ["python3","-B","/ext/tests/smoke.py","/build/qbittorrent-nox"]
