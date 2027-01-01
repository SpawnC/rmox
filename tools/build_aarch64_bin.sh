#!/bin/bash
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=/tmp/rmoxc-a64-$$
mkdir -p "$OUT"
CC=${CC:-aarch64-linux-gnu-gcc}
command -v "$CC" >/dev/null || { echo "need $CC (e.g. apt install gcc-aarch64-linux-gnu)"; exit 1; }
CFLAGS='-Wall -Wextra -std=c11 -Wno-format-truncation -O2 -I src -I src/backend -I src/backend/cute/include -I src/backend/cute/include/cute -DRMOX_SRC_ROOT="/usr/local/share/rmox"'
cd "$ROOT"
SRCS=(
src/main.c src/util.c src/import_resolve.c src/paths.c src/diag.c src/lexer.c
src/parser/util.c src/parser/type.c src/parser/expr.c src/parser/stmt.c src/parser/decl.c
src/checker.c
src/semantic/core.c src/semantic/expr.c src/semantic/stmt.c
src/backend/ir.c
src/backend/lower/lower_expr.c src/backend/lower/lower_call.c src/backend/lower/lower_binop.c
src/backend/lower/lower_support.c src/backend/lower/lower_stmt.c src/backend/lower/lower_func.c
src/backend/lower/lower_var.c src/backend/lower/lower_assign.c src/backend/lower/lower_lvalue.c
src/backend/lower/ir_driver.c
src/backend/opt.c src/backend/ncg_native.c
src/backend/cute/core/utils/buffer.c src/backend/cute/core/utils/arena.c
src/backend/cute/core/diagnostics/errors.c src/backend/cute/core/diagnostics/warnings.c
src/backend/cute/core/context/context.c src/backend/cute/core/context/target.c
src/backend/cute/codegen/machine/registers.c
src/backend/cute/codegen/targets/x86_64/encode.c
src/backend/cute/codegen/targets/x86_64/registers.c
src/backend/cute/codegen/targets/x86_64/abi.c
src/backend/cute/codegen/targets/aarch64/encode.c
src/backend/cute/codegen/targets/aarch64/calling_convention.c
src/backend/cute/codegen/targets/aarch64/abi.c
src/backend/cute/codegen/targets/aarch64/registers.c
src/backend/cute/codegen/targets/aarch64/target.c
src/backend/cute/codegen/machine/target_dispatch.c
src/backend/cute/codegen/targets/x86_64/target.c
src/backend/cute/codegen/machine/patches.c
src/backend/cute/codegen/machine/regalloc.c
src/backend/cute/codegen/machine/instruction.c
src/backend/cute/codegen/codegen.c
src/backend/cute/codegen/lowering/lower.c
src/backend/cute/codegen/lowering/lower_frame.c
src/backend/cute/codegen/lowering/lower_ops_mem.c
src/backend/cute/codegen/lowering/lower_ops_float.c
src/backend/cute/codegen/lowering/asm_native.c
src/backend/cute/codegen/optimizations/peephole.c
src/backend/cute/codegen/optimizations/constant_folding.c
src/backend/cute/codegen/optimizations/dead_code.c
src/backend/cute/codegen/machine/addressing.c
src/backend/cute/object/formats/elf/elf_writer.c
src/backend/cute/object/sections.c
src/backend/cute/object/symbols.c
src/backend/cute/object/relocations.c
src/backend/cute/core/utils/vector.c
src/backend/cute/core/utils/hashmap.c
src/backend/cute/core/types/alignment.c
src/backend/cute/core/types/layout.c
src/backend/cute/core/types/types.c
)

i=0
for s in "${SRCS[@]}"; do
  i=$((i+1))
  $CC $CFLAGS -c "$s" -o "$OUT/$(printf '%03d' $i).o"
done
$CC -static -O2 -o /tmp/rmoxc-aarch64 "$OUT"/*.o
chmod +x /tmp/rmoxc-aarch64 || true
rm -rf "$OUT"
echo "built /tmp/rmoxc-aarch64 — push binary to SpawnC/rMoxbin separately"
file /tmp/rmoxc-aarch64
readelf -h /tmp/rmoxc-aarch64 | grep Machine || true
