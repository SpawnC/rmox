#!/usr/bin/env bash
# build.sh - one-shot build of rmoxc (native backend only)
#
# Delegates to Makefile. GC selftest: make gc-test
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"
OUT="${1:-./rmoxc}"

make -j"$(nproc 2>/dev/null || echo 4)" rmoxc
if [ "$OUT" != "./rmoxc" ]; then cp rmoxc "$OUT"; fi
echo "built $OUT"
"$OUT" --version
