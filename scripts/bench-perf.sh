#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RUN_GL="$ROOT_DIR/scripts/run-gl.sh"
RUN_NVK="$ROOT_DIR/scripts/run-nvk.sh"

usage() {
  cat <<'EOF'
Usage:
  bench-perf.sh [--perf] --gl <cmd...>     Compare nvc0 (batched/unbatched) vs Zink+NVK
  bench-perf.sh [--perf] --vk <cmd...>     Run Vulkan workload on NVK + check dmesg faults

Options:
  --perf    Record a perf call-graph profile (perf.data.<mode>) and print top 25 symbols.
  --gl      Run an OpenGL command across nvc0 (batch=1), nvc0 (batch=0), and zink+NVK.
  --vk      Run a Vulkan command on NVK via run-nvk.sh.
EOF
}

DO_PERF=0
MODE=""
while [ $# -gt 0 ]; do
  case "$1" in
    --perf) DO_PERF=1; shift ;;
    --gl) MODE="gl"; shift; break ;;
    --vk) MODE="vk"; shift; break ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1" >&2; usage; exit 1 ;;
  esac
done

if [ -z "$MODE" ] || [ $# -eq 0 ]; then
  usage
  exit 1
fi

dmesg_mark() {
  dmesg 2>/dev/null | wc -l || echo 0
}

dmesg_check() {
  local start_line="$1"
  local label="$2"
  local new_msgs
  new_msgs="$(dmesg 2>/dev/null | tail -n +"$((start_line + 1))" | grep -iE 'nouveau|pgraph|pt_not_present|data_error|fault' || true)"
  if [ -n "$new_msgs" ]; then
    echo "[$label] WARNING: new nouveau/PGRAPH messages in dmesg:"
    echo "$new_msgs"
  else
    echo "[$label] dmesg: 0 nouveau/PGRAPH faults"
  fi
}

run_one() {
  local label="$1"
  shift
  local start_line
  start_line="$(dmesg_mark)"
  echo "=== $label ==="
  if [ "$DO_PERF" -eq 1 ] && command -v perf >/dev/null 2>&1; then
    local perf_file="$ROOT_DIR/perf.${label}.data"
    perf record -F 999 -g --call-graph dwarf -o "$perf_file" -- "$@"
    perf report -i "$perf_file" --stdio --no-children --percent-limit 1.0 | head -n 45
  else
    "$@"
  fi
  dmesg_check "$start_line" "$label"
  echo
}

if [ "$MODE" = "gl" ]; then
  run_one "nvc0-batch1" env NOUVEAU_BATCH_DRAWS=1 "$RUN_GL" "$@"
  run_one "nvc0-batch0" env NOUVEAU_BATCH_DRAWS=0 "$RUN_GL" "$@"
  run_one "zink-nvk" env MESA_LOADER_DRIVER_OVERRIDE=zink "$RUN_NVK" "$RUN_GL" "$@"
elif [ "$MODE" = "vk" ]; then
  run_one "nvk" "$RUN_NVK" "$@"
fi
