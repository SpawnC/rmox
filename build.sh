#!/usr/bin/env bash
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"
OUT="${1:-/tmp/rmoxc}"
CUTE=src/backend/cute
SRC=(
  src/main.c src/lexer.c src/parser.c src/checker.c src/semantic.c src/rmox_float.c
  src/backend/ir.c src/backend/lower_expr.c src/backend/lower_stmt.c
  src/backend/opt.c src/backend/emit.c src/backend/ncg_native.c
  src/runtime/runtime.c src/runtime/dict.c src/runtime/panic.c
  $CUTE/core/utils/{buffer,arena,vector,hashmap}.c
  $CUTE/core/types/{alignment,layout,types}.c
  $CUTE/core/diagnostics/errors.c
  $CUTE/core/context/{context,target}.c
  $CUTE/codegen/codegen.c
  $CUTE/codegen/lowering/lower.c
  $CUTE/codegen/machine/{registers,encoder,patches,instruction,addressing}.c
  $CUTE/codegen/optimizations/{peephole,constant_folding,dead_code}.c
  $CUTE/codegen/targets/x86_64/{registers,abi}.c
  $CUTE/object/{sections,symbols,relocations}.c
  $CUTE/object/formats/elf/elf_writer.c
)
"${CC:-gcc}" -Wall -Wextra -std=c11 -Wno-format-truncation -O2 \
  -I src -I src/runtime -I src/backend -I "$CUTE/include" -I "$CUTE/include/cute" \
  -DRMOX_RT_PATH="\"$ROOT/$CUTE/runtime/rmox_rt.c\"" \
  -o "$OUT" "${SRC[@]}"
echo "built $OUT"
"$OUT" --version
