# src/

Compiler sources. Everything that turns `.rmx` into a Linux ELF binary lives under this tree.

## Pipeline

```text
source
  → lexer.c
  → parser/          (util, type, expr, stmt, decl)
  → checker.c
  → semantic/        (core, expr, stmt)
  → backend/lower/   (expr, call, binop, support, stmt, var, func, ir_driver)
  → backend/opt.c
  → backend/ncg_native.c → backend/cute/
  → gcc link (+ rmox_rt.c)
```

Driver: `main.c` (CLI, link). Imports: `import_resolve.c`. Paths/repo root: `paths.c`. Diagnostics: `diag.c`.

## Core

| Path | Role |
|------|------|
| `main.c` | CLI, orchestration, link |
| `import_resolve.c` | `import` / `include` graph, splice AST |
| `paths.c` | repo root, runtime path, linker cc pick |
| `diag.c` | `error_at`, `diag_error` / warn / moral |
| `lexer.c` | Tokens |
| `parser/` | AST (see below) |
| `checker.c` | Structure + `main` presence |
| `semantic/` | Types, symbols, builtins |
| `util.c` | `xmalloc`, `read_file`, string helpers |
| `compiler.h` | Shared AST / types / API |
| `ir.h` | IR ops and module structures |

## parser/

| File | Role |
|------|------|
| `util.c` | token helpers, macros, AST node ctors |
| `type.c` | `parse_type` |
| `expr.c` | primary / postfix / unary / binary / assignment |
| `stmt.c` | blocks, if/while/for/switch/return |
| `decl.c` | var/func/struct/enum, `parse_program` |
| `internal.h` | shared decls for the folder |

## semantic/

| File | Role |
|------|------|
| `core.c` | symtab, `type_assignable`, shared state |
| `expr.c` | `analyze_expr` |
| `stmt.c` | `analyze_stmt`, entry |
| `internal.h` | shared decls |

## backend/lower/

AST → IR. Soft target ≤500 lines per file.

| File | Role |
|------|------|
| `lower_expr.c` | expression switch (literals, member, index, …) |
| `lower_call.c` | call / builtins |
| `lower_binop.c` | binary ops |
| `lower_support.c` | locals, arrays, addr helpers |
| `lower_stmt.c` | statement switch |
| `lower_var.c` | var / const decl |
| `lower_func.c` | function decl |
| `ir_driver.c` | two-pass `ir_lower` entry |
| `../priv.h` | shared backend helpers |
| `../opt.c` | IR fold / peephole |
| `../ncg_native.c` | native codegen driver |

## backend/cute/

Machine-code path (`ncg_` prefix). Rename to a technical name is planned.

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
