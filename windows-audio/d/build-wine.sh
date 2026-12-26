#!/bin/bash
# Build a minimal aarch64 Wine (no X11/Wayland/GStreamer...) for dhost.
# Arch Linux ARM has no Wine package. Needs clang, lld, flex, bison (sudo pacman -S lld ...).
# usage: build-wine.sh [prefix] [tag]     default prefix ~/.local/lib/surface-apo/wine
set -euo pipefail
PREFIX=${1:-$HOME/.local/lib/surface-apo/wine}
TAG=${2:-wine-11.23}
W=${WINE_BUILD_DIR:-$HOME/.cache/surface-apo-wine}
mkdir -p "$W"; cd "$W"
[ -d src ] || git clone --depth 1 --branch "$TAG" https://gitlab.winehq.org/wine/wine.git src
mkdir -p build; cd build
../src/configure --prefix="$PREFIX" --enable-archs=aarch64 --without-x --without-wayland --without-freetype \
	--without-gstreamer --without-cups --without-sane --without-v4l2 --without-pcap --without-netapi \
	--without-krb5 --without-gssapi --without-opencl --without-vulkan --without-sdl --without-usb \
	--without-capi --without-gphoto --without-oss --without-ffmpeg
nice make -j"$(nproc)"
make install
echo "Wine installed in $PREFIX"
