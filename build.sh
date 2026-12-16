#!/usr/bin/env bash

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

OUT="${1:-/tmp/rmoxc}"
CUTE="src/backend/cute"

CC="${CC:-gcc}"

SRC=(
    src/main.c
    src/lexer.c
    src/parser.c
    src/checker.c
    src/semantic.c
    src/rmox_float.c

    src/backend/ir.c
    src/backend/lower_expr.c
    src/backend/lower_stmt.c
    src/backend/opt.c
    src/backend/emit.c
    src/backend/ncg_native.c

    src/runtime/runtime.c
    src/runtime/dict.c
    src/runtime/panic.c

    "$CUTE/core/utils/buffer.c"
    "$CUTE/core/utils/arena.c"
    "$CUTE/core/utils/vector.c"
    "$CUTE/core/utils/hashmap.c"

    "$CUTE/core/types/alignment.c"
    "$CUTE/core/types/layout.c"
    "$CUTE/core/types/types.c"

    "$CUTE/core/diagnostics/errors.c"

    "$CUTE/core/context/context.c"
    "$CUTE/core/context/target.c"

    "$CUTE/codegen/codegen.c"
    "$CUTE/codegen/lowering/lower.c"

    "$CUTE/codegen/machine/registers.c"
    "$CUTE/codegen/machine/target_dispatch.c"
    "$CUTE/codegen/targets/x86_64/encoder.c"
    "$CUTE/codegen/targets/x86_64/target.c"
    "$CUTE/codegen/lowering/asm_native.c"
    "$CUTE/codegen/machine/patches.c"
    "$CUTE/codegen/machine/instruction.c"
    "$CUTE/codegen/machine/addressing.c"

    "$CUTE/codegen/optimizations/peephole.c"
    "$CUTE/codegen/optimizations/constant_folding.c"
    "$CUTE/codegen/optimizations/dead_code.c"

    "$CUTE/codegen/targets/x86_64/registers.c"
    "$CUTE/codegen/targets/x86_64/abi.c"

    "$CUTE/object/sections.c"
    "$CUTE/object/symbols.c"
    "$CUTE/object/relocations.c"

    "$CUTE/object/formats/elf/elf_writer.c"
)

echo "[rMox] Building compiler..."
echo "[rMox] Compiler: $CC"
echo "[rMox] Output: $OUT"

"$CC" \
    -Wall \
    -Wextra \
    -std=c11 \
    -D_POSIX_C_SOURCE=200809L \
    -Wno-format-truncation \
    -O2 \
    -I src \
    -I src/runtime \
    -I src/backend \
    -I "$CUTE/include" \
    -I "$CUTE/include/cute" \
    -DRMOX_RT_PATH="\"$ROOT/$CUTE/runtime/rmox_rt.c\"" \
    -o "$OUT" \
    "${SRC[@]}"

echo
echo "[rMox] Build successful!"
echo "[rMox] Executable: $OUT"
echo

"$OUT" --version
