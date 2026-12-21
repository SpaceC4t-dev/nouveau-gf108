#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

GF108_HOST="${GF108_HOST:-user@192.168.1.104}"
GF108_PASS="${GF108_PASS:-mint20}"
GF108_NVK_DIR="${GF108_NVK_DIR:-~/playground/nvk-fermi-build}"
GF108_MESA_DIR="${GF108_MESA_DIR:-~/playground/mesa-aliveos-build}"
GF108_ALIVEOS_DIR="${GF108_ALIVEOS_DIR:-~/playground/vulkan-nouveau-aliveos}"
GF108_GL_BENCH="${GF108_GL_BENCH:-~/playground/gl_bench.c}"

MESA_SRC="$GF108_NVK_DIR/mesa-26.3.2"
TMP="/tmp/gf108_try"
ZINK_ENV="EGL_PLATFORM=surfaceless VK_DRIVER_FILES=$GF108_NVK_DIR/nouveau_icd_abs.json MESA_LOADER_DRIVER_OVERRIDE=zink LD_LIBRARY_PATH=$GF108_MESA_DIR/install/lib64 LIBGL_DRIVERS_PATH=$GF108_MESA_DIR/install/lib64/dri"

usage() {
  cat <<'EOF'
Usage:
  gf108-try.sh [--patch <file.patch>] [--no-bench] [--perf] [--keep-on-fail]

Apply -> build/install -> smoke+regress -> 200k-draw bench (Zink+NVK vs
nvc0 batched) -> dmesg delta -> auto-revert, all on the remote GF108 host.
On failure the patch is reverted and rebuilt unless --keep-on-fail is set.
EOF
}

PATCH=""
NO_BENCH=0
DO_PERF=0
KEEP_ON_FAIL=0
while [ $# -gt 0 ]; do
  case "$1" in
    --patch) PATCH="${2:-}"; shift 2 ;;
    --no-bench) NO_BENCH=1; shift ;;
    --perf) DO_PERF=1; shift ;;
    --keep-on-fail) KEEP_ON_FAIL=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1" >&2; usage; exit 1 ;;
  esac
done

# Probe BatchMode key auth once so failing remote commands are never run twice.
USE_SSHPASS=0
if ! ssh -o BatchMode=yes -o ConnectTimeout=5 "$GF108_HOST" true >/dev/null 2>&1; then
  USE_SSHPASS=1
fi
ssh_cmd() {
  if [ "$USE_SSHPASS" -eq 1 ]; then
    sshpass -p "$GF108_PASS" ssh -o StrictHostKeyChecking=accept-new "$GF108_HOST" "$1"
  else
    ssh -o BatchMode=yes -o ConnectTimeout=5 "$GF108_HOST" "$1"
  fi
}
scp_cmd() {
  if [ "$USE_SSHPASS" -eq 1 ]; then
    sshpass -p "$GF108_PASS" scp -r -o StrictHostKeyChecking=accept-new "$1" "$GF108_HOST:$2"
  else
    scp -r -o BatchMode=yes -o ConnectTimeout=5 "$1" "$GF108_HOST:$2"
  fi
}

SUDO="printf '%s\n' '$GF108_PASS' | sudo -S -p ''"
DMESG="$SUDO dmesg 2>/dev/null"
VK_ENV="VK_DRIVER_FILES=$GF108_NVK_DIR/nouveau_icd_abs.json"

dmesg_mark() { ssh_cmd "$DMESG | wc -l"; }
dmesg_new() { ssh_cmd "$DMESG | tail -n +$(( ${1:-0} + 1 )) | grep -iE 'nouveau|pgraph|illegal|data_error|pt_not_present|page_not_present|fault' | grep -viE 'NVRM:|DDR3:' || true"; }

PATCH_APPLIED=0
cleanup() {
  local rc=$?
  ssh_cmd "$SUDO nouveau-ctrl set auto >/dev/null 2>&1 || true" || true
  if [ "$PATCH_APPLIED" -eq 1 ] && [ "$KEEP_ON_FAIL" -eq 0 ] && [ "$rc" -ne 0 ]; then
    echo "-- reverting patch and rebuilding (remote tree stays clean)"
    ssh_cmd "patch -d $MESA_SRC -Np1 --fuzz=0 -R -i ${TMP}.patch >/dev/null && export PATH=\$HOME/.cargo/bin:\$PATH && meson compile -C $GF108_NVK_DIR/build >/dev/null && meson install -C $GF108_NVK_DIR/build --no-rebuild >/dev/null" ||
      echo "WARNING: auto-revert failed, remote tree may still be patched" >&2
  fi
  ssh_cmd "$SUDO rm -rf ${TMP}* >/dev/null 2>&1 || rm -rf ${TMP}*" || true
  exit "$rc"
}
trap cleanup EXIT

echo "== GF108 try on $GF108_HOST =="

if [ -n "$PATCH" ]; then
  if [ ! -f "$PATCH" ]; then echo "ERROR: patch file not found: $PATCH" >&2; exit 1; fi
  scp_cmd "$PATCH" "${TMP}.patch"
  echo "-- patch dry-run"
  ssh_cmd "patch -d $MESA_SRC -Np1 --fuzz=0 --dry-run -i ${TMP}.patch"
  echo "-- applying patch + meson compile/install"
  PATCH_APPLIED=1
  ssh_cmd "patch -d $MESA_SRC -Np1 --fuzz=0 -i ${TMP}.patch"
  ssh_cmd "export PATH=\$HOME/.cargo/bin:\$PATH && meson compile -C $GF108_NVK_DIR/build && meson install -C $GF108_NVK_DIR/build --no-rebuild"
fi

MARK="$(dmesg_mark)"

echo "== vk_smoke =="
SMOKE="$(ssh_cmd "$VK_ENV $GF108_ALIVEOS_DIR/testing/vk_smoke 2>&1")" || { echo "$SMOKE"; echo "ERROR: vk_smoke exited non-zero" >&2; exit 1; }
echo "$SMOKE" | tail -n 10
echo "$SMOKE" | grep -q 'ALL SMOKE TESTS PASSED' || { echo "ERROR: vk_smoke did not report ALL SMOKE TESTS PASSED" >&2; exit 1; }

echo "== bench_compute_dispatch =="
COMPUTE="$(ssh_cmd "$VK_ENV $GF108_ALIVEOS_DIR/testing/bench_compute_dispatch 2>&1")" || { echo "$COMPUTE"; echo "ERROR: bench_compute_dispatch exited non-zero" >&2; exit 1; }
echo "$COMPUTE" | tail -n 5
echo "$COMPUTE" | grep -q 'PASS' || { echo "ERROR: bench_compute_dispatch did not report PASS" >&2; exit 1; }

if [ -f "$ROOT_DIR/scripts/tests/gf108_regress.c" ]; then
  echo "== gf108_regress =="
  scp_cmd "$ROOT_DIR/scripts/tests" "${TMP}_tests"
  ssh_cmd "set -e; cd ${TMP}_tests; for s in *.comp *.vert *.frag *.geom; do [ -f \"\$s\" ] && glslangValidator -V \"\$s\" -o \"\$s.spv\" >/dev/null; done; gcc -O2 -Wall gf108_regress.c -o gf108_regress -lvulkan; $VK_ENV ./gf108_regress --shaders ."
fi

if [ "$NO_BENCH" -eq 0 ]; then
  echo "== building 200k-draw bench"
  ssh_cmd "sed -e 's/for (int f = 0; f < 10; f++)/for (int f = 0; f < 400; f++)/' -e 's/5000.0/200000.0/' $GF108_GL_BENCH > ${TMP}_200k.c && gcc -O2 ${TMP}_200k.c -o ${TMP}_200k -lEGL -lGLESv2"
  ssh_cmd "$SUDO nouveau-ctrl set 0f >/dev/null"

  echo "== zink+nvk 200k x3 =="
  ssh_cmd "for i in 1 2 3; do env $ZINK_ENV ${TMP}_200k 2>/dev/null | grep -E '5000 draws|200 fullscreen'; done"

  echo "== nvc0 batched 200k x3 =="
  ssh_cmd "for i in 1 2 3; do env EGL_PLATFORM=surfaceless NOUVEAU_BATCH_DRAWS=1 LD_LIBRARY_PATH=$GF108_MESA_DIR/install/lib64 LIBGL_DRIVERS_PATH=$GF108_MESA_DIR/install/lib64/dri ${TMP}_200k 2>/dev/null | grep -E '5000 draws|200 fullscreen'; done"

  if [ "$DO_PERF" -eq 1 ]; then
    echo "== perf: zink+nvk 200k, top symbols =="
    ssh_cmd "$SUDO env $ZINK_ENV perf record -F 999 -o ${TMP}_perf.data -- ${TMP}_200k >/dev/null 2>&1; $SUDO perf report -i ${TMP}_perf.data --stdio --no-children --percent-limit 0.8 2>/dev/null | grep -iE 'gf108_try_200k|gl_bench|libvulkan|libgallium|Overhead' | head -n 18"
  fi
fi

echo "== dmesg delta =="
NEW="$(dmesg_new "$MARK")"
if [ -n "$NEW" ]; then
  echo "ERROR: new fault lines in dmesg:"
  echo "$NEW"
  exit 1
fi
echo "dmesg: 0 new fault lines"
