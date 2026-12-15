# Contributing to rMox

Thanks for helping. This document is the short path from clone to a useful pull request.

Series **2.3**. See root `README.md` for flags and docs.

## Setup

```bash
git clone https://github.com/SpawnC/rmox.git
cd rmox
make
./rmoxc -v
```

Needs Linux x86-64, a C11 compiler, NASM, and GNU `ld`.

## Project map

| Path | Role |
|------|------|
| `src/` | Lexer, parser, checker, semantic, driver |
| `src/backend/` | IR lower, NASM emit, optimisations |
| `src/backend/cute/` | `-native` backend (see `docs/NATIVE.md`) |
| `src/runtime/` | Host-side helpers |
| `examples/` | Regression samples |
| `docs/` | Language guide and architecture |
| `tools/rmh/` | Local package helper |

## Workflow

1. Open an issue for non-trivial changes when you can.
2. Branch from `main`.
3. Keep commits focused.
4. Open a PR and fill the template.

## Coding rules (compiler C)

- Single-line comments only: `//`
- First line of a `.c` / `.h` file: `//filename`
- Prefer small, testable changes over large rewrites of `emit.c` / `lower.c`
- Match existing style (C11, no unnecessary dependencies)

## Testing

```bash
./rmoxc examples/e_arith.rmx -run
./rmoxc examples/e_array.rmx -native -o /tmp/t && /tmp/t
```

When you change codegen or runtime, run a wider slice of `examples/e_*.rmx`.

For `-native` outside the tree:

```bash
export RMOX_RT=$PWD/src/backend/cute/runtime/rmox_rt.c
```

## Docs

User-facing behavior changes should update:

- `README.md`
- `docs/LanguageGuide.md` when syntax or stdlib changes

## Communication

- Bugs and features: GitHub Issues (templates under `.github/ISSUE_TEMPLATE/`)
- Be direct and technical; minimal program beats long theory
- 
