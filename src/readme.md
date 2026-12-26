# src/

Compiler sources. Everything that turns `.rmx` into a Linux ELF binary lives under this tree.

## Pipeline

```text
source
  → lexer.c
  → parser.c
  → checker.c
  → semantic.c
  → IR (backend/lower_*.c, ir.h)
  → opt.c
  → ncg_native.c → backend/cute/
  → gcc link (+ rmox_rt.c)
```

Driver: `main.c` (CLI, imports, deps search, link).

## Core files

| File | Role |
|------|------|
| `main.c` | CLI, import / include / deps resolution, link |
| `lexer.c` | Tokens |
| `parser.c` | AST |
| `checker.c` | Structure + `main` presence |
| `semantic.c` | Types, symbols, builtins |
| `compiler.h` | Shared AST / types / API, version macros |
| `ir.h` | IR ops and module structures |

## backend/

| Path | Role |
|------|------|
| `lower_expr.c` | AST expressions → IR |
| `lower_stmt.c` | AST statements → IR |
| `opt.c` | IR constant fold / peephole |
| `ncg_native.c` | Native codegen driver |
| `priv.h` | Shared backend helpers |

## backend/cute/

Machine-code path (`ncg_` prefix).

- `codegen/lowering/` — IR → `NcgInst`
- `codegen/machine/` — regalloc, patches, dispatch
- `codegen/targets/x86_64/` — x86-64 encode + ABI
- `codegen/targets/aarch64/` — AArch64 encode + ABI
- `object/` — ELF `.o` writer
- `runtime/rmox_rt.c` — linked C runtime
- `gc/` — opt-in mark-sweep (`gc` keyword)

See [docs/architecture.md](../docs/architecture.md) and [docs/NATIVE.md](../docs/NATIVE.md).

## runtime/

Host-side helpers (separate from `rmox_rt.c`):

| File | Role |
|------|------|
| `runtime.c` / `runtime.h` | Print / memory helpers |
| `dict.c` | Dictionary helpers |
| `panic.c` | Trap helpers |
