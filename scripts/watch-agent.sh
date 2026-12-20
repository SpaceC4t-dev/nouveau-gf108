#!/usr/bin/env bash
set -euo pipefail

# Watch the newest live pi worker log in Antigravity's scratch dir (or a given file).
if [ $# -ge 1 ]; then
  exec tail -n 30 -f "$1"
fi

BASE="$HOME/.gemini/antigravity-cli/brain"
LATEST="$(ls -t "$BASE"/*/scratch/*.log 2>/dev/null | head -n 1 || true)"
if [ -z "$LATEST" ]; then
  echo "No agent *.log files found under $BASE/*/scratch/" >&2
  exit 1
fi

echo "=== Watching: $LATEST ==="
exec tail -n 30 -f "$LATEST"
