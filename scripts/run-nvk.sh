#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ICD="${VK_DRIVER_FILES:-$ROOT_DIR/install/nvk/nouveau_icd_abs.json}"
if [ ! -f "$ICD" ]; then
  ICD="$HOME/playground/nvk-fermi-build/nouveau_icd_abs.json"
fi
exec env VK_DRIVER_FILES="$ICD" ZINK_DEBUG="${ZINK_DEBUG:-noshobj}" "$@"
