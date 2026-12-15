# src/

Compiler sources. Everything that turns `.rmx` into a Linux x86-64 ELF binary lives under this tree.

Current compiler series: **2.3**.

## Pipeline

```text
source
  → lexer.c
  → parser.c
  → checker.c
  → semantic.c
  → IR (backend/lower_*.c, ir.h)
  → opt.c
  → emit.c (NASM)  or  backend/cute/ (-native)
  → ld / gcc
```

Driver: `main.c` (CLI, imports, deps search, link).

## Core files

| File | Role |
|------|------|
| `main.c` | CLI (`-o`, `-run`, `-S`, `-c`, `-native`, `-v`), import/`deps` resolution |
| `lexer.c` | Tokens |
| `parser.c` | AST |
| `checker.c` | Structure + `main` presence |
| `semantic.c` | Types, symbols, builtins, moral error on `NULL` |
| `compiler.h` | Shared AST/types/API, `RMOX_VERSION_*` |
| `ir.h` | IR ops and module structures |
| `rmox_float.c` / `rmox_float.h` | Float helpers |

## backend/

| Path | Role |
|------|------|
| `lower_expr.c` | AST expressions → IR |
| `lower_stmt.c` | AST statements → IR |
| `emit.c` | Default backend: IR → NASM (reference behaviour) |
| `opt.c` | IR constant fold / peephole |
| `ncg_native.c` | Entry into `-native` |
| `priv.h` | Shared backend helpers |

## backend/cute/ (`-native`)

Machine-code path (`ncg_` prefix). Folder name is historical.

- `codegen/lowering/` — IR → `NcgInst`
- `codegen/machine/` — encode x86-64
- `object/` — ELF64 `.o` writer
- `runtime/rmox_rt.c` — linked C runtime for native binaries
- `gc/` — opt-in mark-sweep library (`gc` keyword)

See [docs/NATIVE.md](../docs/NATIVE.md) and [backend/cute/README.md](backend/cute/README.md).

## runtime/

Host-side helpers used by some tool paths and tests (not the same as `rmox_rt.c`):

| File | Role |
|------|------|
| `runtime.c` / `runtime.h` | Print / memory helpers |
| `dict.c` | Dictionary helpers |
| `panic.c` | Trap helpers |

Generated NASM programs embed their own runtime in `emit.c`. Native programs link `backend/cute/runtime/rmox_rt.c`.
