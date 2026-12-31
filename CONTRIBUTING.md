# Contributing to rMox

Thanks for helping. Short path from clone to a useful pull request.

## Setup

```bash
git clone https://github.com/SpawnC/rmox.git
cd rmox
make
./rmoxc -v
```

Needs Linux x86-64, a C11 compiler (`gcc` or `clang`), and GNU Make.

## Project map

| Path | Role |
|------|------|
| `src/` | Front-end: lexer, parser, checker, semantic, driver |
| `src/backend/` | IR, lowering, optimisations, native driver |
| `src/backend/cute/` | Machine codegen, ELF, GC, runtime |
| `src/backend/cute/runtime/` | Native runtime linked into user programs |
| `examples/` | Sample programs and regression cases |
| `docs/` | Language guide and architecture |
| `tools/rmh/` | Local package helper |

## Workflow

1. Open an issue for non-trivial changes when you can.
2. Branch from `main`.
3. Keep commits focused.
4. Open a PR and fill the template.

## Coding rules (compiler C)

These are strict. If you see a violation in code you touch, fix it in the same PR.

### File size

Prefer keeping a single `.c` under **~500-800 lines**. Split by concern (expr vs stmt, driver vs util) rather than dumping more into one file.

### Comments

- Only single-line comments: `//`
- No space after `//`: write `//save frame pointer`, never `// save frame pointer`
- Comments start with a lowercase letter: `//load arg`, not `//Load`
- No empty decorative `//` lines and no block comments `/* */`
- First line of a `.c` / `.h` file: `//filename` (example: `//lower.c`)

### Naming

- Prefer **snake_case** for variables, functions, and file-local symbols: `frame_slots`, `emit_epilogue`
- Other styles only when matching an existing external API, and rarely
- Macros: `UPPER_SNAKE` is fine (`NCG_OP_ADD_RR`)

### Style

- C11, match surrounding code
- Prefer small, testable changes over large rewrites of hot files (`lower.c`, encode targets)

## Headers (`.rmh`)

`include "name"` and `import "name"` resolve `.rmh` then `.rmx`.

```rmox
//math.rmh
func abs(int x) -> int;
```

```rmox
//app.rmx
include "math"
```

Prototypes end with `;` and have no body. Definitions live in a `.rmx` unit.

## Testing

```bash
make
./rmoxc examples/e_arith.rmx -run
```

When you change codegen or runtime, run a wider slice of `examples/`.

If the compiler cannot find the runtime outside the tree:

```bash
export RMOX_RT=$PWD/src/backend/cute/runtime/rmox_rt.c
```

## Docs

User-facing behavior changes should update:

- `README.md`
- `docs/LanguageGuide.md` when syntax or stdlib changes
- `docs/architecture.md` when the pipeline or layout changes

## Communication

- Bugs and features: GitHub Issues (templates under `.github/ISSUE_TEMPLATE/`)
- Be direct and technical; a minimal program beats long theory
