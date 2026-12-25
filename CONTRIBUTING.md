# Contributing to rMox

Thanks for helping. Short path from clone to a useful pull request.

## Setup

```bash
git clone https://github.com/SpawnC/rmox.git
cd rmox
make
./rmoxc -v
```

Needs Linux x86-64, a C11 compiler (`gcc`/`clang`), and GNU Make.  
NASM is **not** required (native backend only).

## Project map

| Path | Role |
|------|------|
| `src/` | Lexer, parser, checker, semantic, driver |
| `src/backend/` | IR lower, opts, native driver |
| `src/backend/cute/` | Machine codegen, ELF, GC, runtime |
| `src/runtime/` | Host-side helpers |
| `examples/` | Regression samples |
| `docs/` | Language guide, architecture, native |
| `lib/` | Shared `.rmh` headers |
| `tools/rmh/` | Local package helper |

## Workflow

1. Open an issue for non-trivial changes when you can.
2. Branch from `main`.
3. Keep commits focused.
4. Open a PR and fill the template.

## Coding rules (compiler C)

These are strict. If you see a violation in code you touch, fix it in the same PR.

### Comments

- Only single-line comments: `//`
- **No space after `//`**: write `//save frame pointer`, never `// save frame pointer`
- **Lowercase only**: comments start with a small letter (`//load arg`), not `//Load`
- No empty decorative comment lines (`//` alone) and no multi-line `/* */`
- First line of a `.c` / `.h` file: `//filename` (example: `//lower.c`)

### Naming

- Prefer **snake_case** for variables, functions, and file-local symbols: `frame_slots`, `emit_epilogue`
- Other styles (camelCase, Hungarian) only when matching an existing external API, and rarely
- Macros: `UPPER_SNAKE` is fine (`NCG_OP_ADD_RR`)

### Style

- C11, match surrounding code
- Prefer small, testable changes over large rewrites of `lower.c` / encode files
- Do not reintroduce the NASM backend or `emit.c` pipeline
- Do not commit `*.o`, `*.orig`, `*.rej`, or `rmoxc` binaries

## Headers (`.rmh`)

As of **2.6**, `include "name"` / `import "name"` resolves `.rmh` then `.rmx`.

```rmox
//math.rmh
func abs(int x) -> int;
```

```rmox
//app.rmx
include "math"
```

Prototypes use a trailing `;` and no body. Definitions live in a `.rmx` unit.

## Testing

```bash
make
./rmoxc examples/e_arith.rmx -run
bash scripts/run_native_tests.sh
```

When you change codegen or runtime, run a wider slice of `examples/`.

Outside the tree:

```bash
export RMOX_RT=$PWD/src/backend/cute/runtime/rmox_rt.c
```

## Docs

User-facing behavior changes should update:

- `README.md`
- `docs/LanguageGuide.md` when syntax or stdlib changes
- `docs/NATIVE.md` / `docs/architecture.md` when the backend pipeline changes

## Communication

- Bugs and features: GitHub Issues (templates under `.github/ISSUE_TEMPLATE/`)
- Be direct and technical; a minimal program beats long theory
