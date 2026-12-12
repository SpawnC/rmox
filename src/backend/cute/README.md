# backend/cute (native codegen, rMox 2.0)

Folder name is historical. Code uses the `ncg_` prefix (native codegen).

## Role in 2.0

Default builds still go IR -> NASM -> ld.
Flag `-native` lowers IR to machine code, writes an ELF64 relocatable object, then links with gcc.

## Layout

- `core/` context, diagnostics, buffers, types
- `codegen/machine/` encoder, registers, patches
- `codegen/lowering/` IR to NcgInst, regalloc
- `codegen/optimizations/` peephole, constant fold, DCE
- `codegen/targets/x86_64/` SysV ABI helpers
- `object/` ELF writer/reader, symbols, relocs
- `runtime/` optional helpers for freestanding experiments
- `gc/` explicit mark-sweep GC library (keyword `gc`)

## Status

- Working: integer ops, calls, strings (LEA_STR), shifts, float SSE scalar, linear regalloc, ELF relocs
- Experimental: full language coverage under `-native` still narrower than the NASM path
