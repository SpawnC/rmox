#!/usr/bin/env bash
# build.sh - one-shot build of rmoxc (default NASM backend)
#
# Links only the production compiler units. Does NOT link:
#   src/backend/cute/codegen/**
#   src/backend/cute/gc/**
# Use: make gc-test  for the GC selftest.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"
OUT="${1:-./rmoxc}"

CFLAGS=(
  -Wall -Wextra -std=c11 -Wno-format-truncation -O2
  -I src -I src/runtime -I src/backend
)

SRC=(
  src/main.c              # CLI + pipeline
  src/lexer.c             # tokens
  src/parser.c            # AST
  src/checker.c           # names / moral / main
  src/semantic.c          # types / symbols
  src/rmox_float.c        # float helpers
  src/backend/ir.c        # IR containers
  src/backend/lower_expr.c
  src/backend/lower_stmt.c
  src/backend/emit.c      # IR -> NASM
  src/backend/opt.c       # IR opts
  src/runtime/runtime.c
  src/runtime/dict.c
  src/runtime/panic.c
)

gcc "${CFLAGS[@]}" -o "$OUT" "${SRC[@]}"
echo "built $OUT"
"$OUT" --version 2>/dev/null || "$OUT" -v 2>/dev/null || true
