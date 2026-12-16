# rMox architecture

Version context: **2.3** (`rmoxc`).

This document describes how the compiler is structured, how code flows from source to binary, and how the `-native` backend fits next to the default NASM path.

## Goals

- C-like systems language with readable syntax
- Explicit memory control by default
- Optional `gc` functions for managed regions
- Two codegen paths sharing one IR:
  - **default:** IR -> NASM assembly -> `nasm` -> `ld`/`gcc`
  - **optional:** IR -> machine code (`ncg_`) -> ELF64 `.o` -> link with runtime

## High-level pipeline

```
source.rmx
    |
    v
  lexer.c        tokens
    |
    v
  parser.c       AST
    |
    v
  checker.c      name / main checks
    |
    v
  semantic.c     types, symbols, GC policy checks
    |
    v
  backend/ir.c + lower_expr.c + lower_stmt.c
                 typed IR (IrModule / IrFunc / IrInst)
    |
    +-- ir_optimize_module (backend/opt.c)
    |
    +------------------+------------------+
    | default          | -native          |
    v                  v                  |
  backend/emit.c     ncg_native.c         |
  *.asm              cute/ lowering       |
    |                  |                  |
  nasm/as            encoder + ELF        |
    |                  |                  |
  link               link + rmox_rt.c     |
    v                  v                  |
  executable         executable
```

Front-end and IR are shared. Only the last mile differs.

## Source layout

```
src/
  main.c                 driver, flags, link steps
  lexer.c parser.c
  checker.c semantic.c
  compiler.h             shared types, version
  rmox_float.c           float constant pool helpers
  runtime/               language runtime used by some paths
  backend/
    ir.c lower_*.c emit.c opt.c
    ncg_native.c         -native entry: IR -> object file
    cute/                native codegen tree (name is historical)
      codegen/
        lowering/        IR -> NcgInst, regalloc
        machine/         x86-64 encode, patches
        optimizations/   peephole, constfold, DCE
        targets/x86_64/  ABI helpers
      object/            ELF64 writer, symbols, relocs
      runtime/rmox_rt.c  print, exit, strbuf, async stubs
      gc/                explicit mark-sweep library
      core/              buffers, diagnostics, types
docs/
  architecture.md        this file
examples/                language tests and mini programs
```

## IR

IR is a flat instruction list per function with virtual registers.

Typical ops:

- arithmetic and bitwise: `ADD SUB MUL DIV MOD AND OR XOR SHL SHR`
- compares and branches: `CMPxx`, `JMP`, `JZ`, `JNZ`
- memory: `LOAD`, `STORE`, `LEA_LOCAL`, `LEA_STR`, `LEA_FUNC`
- calls: `ARG`, `CALL`, `CALL_INDIRECT`, `RET`
- floats: `FIMM`, `FADDxx`, `FCMPxx`, `I2F`, `F2I`

Lowering from AST lives in `backend/lower_expr.c` and `backend/lower_stmt.c`.  
The NASM emitter walks the same IR in `backend/emit.c`.

## Default backend (NASM)

1. Emit textual assembly (SysV x86-64).
2. Embed a large in-asm runtime (`print`, bounds, async helpers, float helpers).
3. Assemble with `nasm` (or user-provided assembler).
4. Link into an executable.

This path is the **reference** behavior for correctness.

## Native backend (`-native`)

Flag: `rmoxc file.rmx -native -o prog`

### Steps

1. `ncg_compile_to_obj` in `backend/ncg_native.c`
2. Lower each `IrFunc` to `NcgInst` (`codegen/lowering/lower.c`)
3. Linear-scan-ish register assignment with spill slots
4. Local instruction opts: constfold, peephole, DCE
5. Encode bytes (`codegen/machine/encoder.c`)
6. Write ELF64 relocatable object (`object/formats/elf/elf_writer.c`)
7. Link with `gcc -no-pie` and `src/backend/cute/runtime/rmox_rt.c`

### Calling convention

System V AMD64:

- args: `rdi rsi rdx rcx r8 r9`
- return: `rax`
- callee-saved used by allocator: `rbx r12-r15` (saved in frame slots)

### Object file

- `.text` code
- `.rodata` string literals (escapes decoded before emit)
- symbols + `R_X86_64_PC32` / PLT relocs for calls and RIP-relative LEA

### Runtime (`rmox_rt.c`)

Native objects do **not** embed the giant asm runtime from `emit.c`.  
They link a C runtime that provides at least:

| symbol | role |
|--------|------|
| `print` / `print_int` / `print_char` | console output |
| `__rmox_exit` | abrupt exit (throw path) |
| `__rmox_strbuf_ptr` | scratch string buffers |
| `__rmox_await` / task_* / `__rmox_fork` | async placeholders |
| `__rmox_bounds` / `__rmox_div0` | trap helpers |
| `rand` / `input_int` | small builtins |

Async helpers are stubs: programs link and run basic control flow, but there is no real scheduler yet.

### Known gaps vs NASM path

Tracked in native bug reports. Highest impact remaining:

- indexed array / some pointer addressing vs spill layout
- function pointers / indirect calls
- full parity of emit builtins and float edge cases

Default builds stay on NASM. `-native` is documented in docs/NATIVE.md.

## GC

Policy: memory is unmanaged unless a function is marked for GC.

- Programmer opts in with `gc` on the function (see language guide / README).
- Inside a `gc` function, manual memory ops that conflict with GC are compile-time errors.
- Implementation lives under `backend/cute/gc/` (heap, mark, sweep, roots, barriers).
- First versions are small and explicit; not a hidden global collector for all code.

## Modules

Modules 2.0 (front-end / semantic):

- `export` visibility
- import search via `RMOX_PATH`
- hard error on missing import

Codegen still emits a single linked image per compile invocation unless the driver is extended for separate objects.

## Driver flags (relevant)

| flag | meaning |
|------|---------|
| `-o path` | output path |
| `-S` | assembly only (default backend) |
| `-c` / object-only | stop at `.o` where supported |
| `-native` | machine codegen + ELF, link with `rmox_rt.c` |
| `-v` / `--version` | version string (2.3) |
| `-run` | compile then execute |

Exact flag parsing lives in `src/main.c`.

## Testing strategy

1. **NASM path** remains the oracle when `nasm` is available.
2. **Native path** should be compared on `examples/` for stdout and exit code.
3. Focused regressions from native bug reports: strings, args, shifts, floats, runtime link.

Suggested command shape:

```bash
./rmoxc examples/e_arith.rmx -native -o /tmp/e_arith
/tmp/e_arith
```

## Design rules for the native tree

- Prefer many small files over another `ir.c`-sized unit.
- Prefix public native APIs with `ncg_`.
- Comments are single-line `//` only.
- Folder name `cute/` is historical; do not leak that word into symbol names.

## Versioning note

2.3 ships:

- shared IR + default NASM backend
- `-native` ELF path with rmox_rt.c
- runtime link for native
- GC and modules pieces as documented in README

Later 2.x work is expected to harden native parity and expand GC / codegen, not to replace the front-end.
## Package helper (2.1)

`tools/rmh/rmh.sh` is a local helper:

- reads `rmox.toml` (`name`, `version`, `entry`, optional `native`)
- runs `rmoxc` for build/run
- vendors directories into `deps/` via `rmh add`

It does not resolve remote packages. Compiler module search still uses `RMOX_PATH`.


## Target portability (cute)

Layers:

1. **IR** — shared, arch-neutral
2. **NcgInst** — portable-ish ops (mov/add/jmp/…); physical regs assigned by regalloc
3. **NcgTarget** (`include/cute/target.h`) — vtable: `encode`, ptr size, stack align
4. **targets/x86_64/** — x86 encoding + ABI (today the only registered target)
5. **targets/aarch64/** — future: new encoder + reg map, same `NcgInst` mid-end

Codegen calls `ncg_encode()`, never `ncg_x86_encode()` directly.
