#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK_DIR="${WORK_DIR:-$ROOT_DIR/work/mesa}"
PREFIX="${PREFIX:-$ROOT_DIR/install/mesa}"

mkdir -p "$WORK_DIR/cache"
if [ ! -d "$WORK_DIR/mesa-aliveos" ]; then
  git clone --depth 1 https://github.com/Twilight0/mesa-aliveos.git "$WORK_DIR/mesa-aliveos"
fi

MESA_VER=$(awk -F= '/^pkgver=/{print $2; exit}' "$WORK_DIR/mesa-aliveos/PKGBUILD")
TARBALL="$WORK_DIR/cache/mesa-${MESA_VER}.tar.xz"
if [ ! -f "$TARBALL" ]; then
  curl -fSL -o "$TARBALL" "https://archive.mesa3d.org/mesa-${MESA_VER}.tar.xz"
fi

rm -rf "$WORK_DIR/mesa-${MESA_VER}" "$WORK_DIR/build"
tar -xf "$TARBALL" -C "$WORK_DIR"

pushd "$WORK_DIR/mesa-${MESA_VER}" >/dev/null
for p in "$WORK_DIR/mesa-aliveos"/00*.patch; do
  [ -f "$p" ] || continue
  echo "Applying $(basename "$p")..."
  patch -Np1 -s < "$p"
done
echo "${MESA_VER}-aliveos.gf108" > VERSION
popd >/dev/null

GLVND_OPT=disabled
if pkg-config --exists libglvnd; then GLVND_OPT=enabled; fi

meson setup "$WORK_DIR/mesa-${MESA_VER}" "$WORK_DIR/build" \
  --prefix="$PREFIX" \
  --optimization 2 \
  -D b_lto=false \
  -D b_ndebug=true \
  -D android-libbacktrace=disabled \
  -D egl=enabled \
  -D expat=enabled \
  -D gallium-drivers=nouveau,zink \
  -D gallium-extra-hud=true \
  -D gallium-mediafoundation=disabled \
  -D gallium-rusticl=false \
  -D gallium-va=disabled \
  -D gbm=enabled \
  -D gles1=disabled \
  -D gles2=enabled \
  -D glvnd="$GLVND_OPT" \
  -D html-docs=disabled \
  -D intel-rt=disabled \
  -D libunwind=disabled \
  -D llvm=enabled \
  -D lmsensors=disabled \
  -D microsoft-clc=disabled \
  -D platforms=x11,wayland \
  -D shader-cache=enabled \
  -D shared-llvm=enabled \
  -D spirv-tools=enabled \
  -D teflon=false \
  -D valgrind=disabled \
  -D vulkan-drivers= \
  -D xmlconfig=enabled \
  -D zlib=enabled \
  -D zstd=enabled

meson compile -C "$WORK_DIR/build"
meson install -C "$WORK_DIR/build" --no-rebuild
echo "Built Mesa (nouveau + zink) in: $PREFIX"
