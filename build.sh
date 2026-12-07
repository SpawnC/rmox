#!/usr/bin/env bash
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"
OUT="${1:-/tmp/rmoxc}"
gcc -Wall -Wextra -std=c11 -Wno-format-truncation -O2 \
  -o "$OUT" \
  src/main.c src/lexer.c src/parser.c src/checker.c src/semantic.c src/rmox_float.c \
  src/backend/ir.c src/backend/lower_expr.c src/backend/lower_stmt.c src/backend/emit.c src/backend/opt.c \
  src/runtime/runtime.c src/runtime/dict.c src/runtime/panic.c \
  -I src -I src/runtime -I src/backend
echo "built $OUT"
"$OUT" --version
