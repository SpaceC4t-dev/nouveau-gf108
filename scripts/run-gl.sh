#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="$ROOT_DIR/install/mesa"
if [ ! -d "$PREFIX/lib64" ]; then
  PREFIX="$HOME/playground/mesa-aliveos-build/install"
fi
exec env \
  LD_LIBRARY_PATH="$PREFIX/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
  LIBGL_DRIVERS_PATH="$PREFIX/lib64/dri" \
  NOUVEAU_BATCH_DRAWS="${NOUVEAU_BATCH_DRAWS:-1}" \
  "$@"
