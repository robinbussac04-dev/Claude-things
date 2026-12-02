#!/usr/bin/env bash
# Build Bochs with full VMX emulation + debugger. Idempotent.

set -euo pipefail

PREFIX="/opt/bochs"
SRC="/opt/src/bochs"
VERSION="2.8"

if [[ -x "$PREFIX/bin/bochs" ]]; then
    echo "[hv] Bochs already at $PREFIX/bin/bochs"
    "$PREFIX/bin/bochs" --help | head -n 1 || true
    exit 0
fi

echo "[hv] apt install build deps"
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
    build-essential autoconf automake pkg-config \
    libgtk-3-dev libsdl2-dev libreadline-dev \
    libx11-dev libxrandr-dev libxpm-dev \
    curl ca-certificates

sudo mkdir -p "$(dirname "$SRC")"
sudo chown "$(id -u):$(id -g)" "$(dirname "$SRC")"

if [[ ! -d "$SRC" ]]; then
    echo "[hv] download Bochs $VERSION"
    curl -L -o /tmp/bochs.tgz \
        "https://downloads.sourceforge.net/project/bochs/bochs/${VERSION}/bochs-${VERSION}.tar.gz"
    mkdir -p "$SRC"
    tar -xzf /tmp/bochs.tgz --strip-components=1 -C "$SRC"
    rm /tmp/bochs.tgz
fi

cd "$SRC"
echo "[hv] configure"
./configure \
    --prefix="$PREFIX" \
    --enable-vmx=2 \
    --enable-x86-64 \
    --enable-smp \
    --enable-pci \
    --enable-cpu-level=6 \
    --enable-avx \
    --enable-debugger \
    --enable-debugger-gui \
    --enable-disasm \
    --enable-long-phy-address \
    --with-x11 --with-sdl2 --with-term

echo "[hv] make -j$(nproc)"
make -j"$(nproc)"

echo "[hv] sudo make install"
sudo make install

echo "[hv] Bochs at $PREFIX/bin/bochs"
"$PREFIX/bin/bochs" --help | head -n 1 || true
