# /src

The `/src` folder holds the entire compiler source. Everything that turns `.rmx` into an ELF binary lives here.

## Core pipeline

- `main.c` — entry point, CLI flags (`-S`, `-o`, `-run`, …), drives the full pipeline from source to binary
- `lexer.c` — tokenizer: turns source text into a stream of tokens
- `parser.c` — recursive-descent parser: builds the AST from tokens
- `checker.c` — name resolution, `main` presence, basic structural checks before types
- `semantic.c` — type checking, symbol tables, builtins, type rules for expressions and statements
- `ir.h` + `backend/` — IR and codegen:
  - `backend/lower_expr.c` — expression lowering
  - `backend/lower_stmt.c` — statement lowering + compile entry
  - `backend/emit.c` — regalloc + NASM emission
  - `backend/opt.c` — constant folding, peephole

- `compiler.h` — shared structures, prototypes, version string, common helpers used across the pipeline

## Floating point

- `rmox_float.c` / `rmox_float.h` — float type support, float IR ops, conversion helpers, `print_float` runtime glue
- function pointers (`ptr[func(...)]`), `any` / `voidptr` — handled across parser, semantic, IR

## Runtime (`src/runtime/`)

Linked into every generated program:

- `runtime.c` / `runtime.h` — I/O (`print`, `print_int`, …), basic memory helpers, syscall wrappers
- `dict.c` — simple dictionary / map used by the runtime
- `panic.c` — runtime trap handlers (div-by-zero, bounds check, etc.) in 
