#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK_DIR="${WORK_DIR:-$ROOT_DIR/work/nvk}"
PREFIX="${PREFIX:-$ROOT_DIR/install/nvk}"
export PATH="$HOME/.cargo/bin:$PATH"

mkdir -p "$WORK_DIR/cache"
if [ ! -d "$WORK_DIR/vulkan-nouveau-aliveos" ]; then
  git clone --depth 1 https://github.com/Twilight0/vulkan-nouveau-aliveos.git "$WORK_DIR/vulkan-nouveau-aliveos"
fi

MESA_VER=$(awk -F= '/^pkgver=/{print $2; exit}' "$WORK_DIR/vulkan-nouveau-aliveos/PKGBUILD")
TARBALL="$WORK_DIR/cache/mesa-${MESA_VER}.tar.xz"
if [ ! -f "$TARBALL" ]; then
  curl -fSL -o "$TARBALL" "https://archive.mesa3d.org/mesa-${MESA_VER}.tar.xz"
fi

rm -rf "$WORK_DIR/mesa-${MESA_VER}" "$WORK_DIR/build"
tar -xf "$TARBALL" -C "$WORK_DIR"

pushd "$WORK_DIR/mesa-${MESA_VER}" >/dev/null
for p in "$WORK_DIR/vulkan-nouveau-aliveos"/00*.patch "$ROOT_DIR/patches"/00*.patch; do
  [ -f "$p" ] || continue
  echo "Applying $(basename "$p")..."
  patch -Np1 -s < "$p"
done
echo "${MESA_VER}-aliveos.gf108" > VERSION
popd >/dev/null

meson setup "$WORK_DIR/mesa-${MESA_VER}" "$WORK_DIR/build" \
  --prefix="$PREFIX" \
  --optimization 2 \
  -D b_lto=false \
  -D b_ndebug=true \
  -D android-libbacktrace=disabled \
  -D egl=disabled \
  -D expat=enabled \
  -D gallium-drivers= \
  -D gallium-mediafoundation=disabled \
  -D gallium-rusticl=false \
  -D gallium-va=disabled \
  -D gbm=disabled \
  -D gles1=disabled \
  -D gles2=disabled \
  -D glvnd=disabled \
  -D glx=disabled \
  -D html-docs=disabled \
  -D intel-rt=disabled \
  -D libunwind=disabled \
  -D llvm=enabled \
  -D microsoft-clc=disabled \
  -D platforms=x11,wayland \
  -D shared-llvm=enabled \
  -D spirv-tools=enabled \
  -D teflon=false \
  -D valgrind=disabled \
  -D vulkan-drivers=nouveau \
  -D vulkan-layers= \
  -D vulkan-manifest-per-architecture=false \
  -D xmlconfig=enabled \
  -D zlib=enabled \
  -D zstd=enabled

meson compile -C "$WORK_DIR/build"
meson install -C "$WORK_DIR/build" --no-rebuild

cat > "$PREFIX/nouveau_icd_abs.json" << EOF_ICD
{
    "ICD": {
        "api_version": "1.4.363",
        "library_path": "${PREFIX}/lib64/libvulkan_nouveau.so"
    },
    "file_format_version": "1.0.1"
}
EOF_ICD

echo "Built NVK GF108 ICD: $PREFIX/nouveau_icd_abs.json"
