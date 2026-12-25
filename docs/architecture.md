# rMox architecture

Compiler structure for **2.5**: source → IR → native machine code → ELF → link.

## Goals

- C-like systems language, readable syntax
- Explicit memory by default; optional `gc` regions
- One IR, one backend: native codegen under `src/backend/cute/`
- Targets: **x86_64** and **aarch64** via `NcgTarget` vtable

## Pipeline

```text
source.rmx
  → lexer / parser / checker / semantic
  → IR (src/backend/ir.c, lower_expr/stmt, opt)
  → ncg_native.c
       lower.c (+ regalloc)
       encode(target x86_64 | aarch64)
       ELF .o
  → gcc links .o + rmox_rt.c + gc_bundle.c
```

The NASM / `emit.c` path was removed.

## Source layout (backend)

```text
src/backend/
  ir.c lower_*.c opt.c
  ncg_native.c          native driver
  cute/
    codegen/
      lowering/         IR → NcgInst (lower.c, asm_native)
      machine/          regalloc, patches, target_dispatch
      optimizations/    peephole, fold, dce
      targets/
        x86_64/         encode + ABI
        aarch64/        same file set
    object/             ELF writer (e_machine from target)
    runtime/            rmox_rt.c, gc_bundle.c
    gc/                 mark-sweep collector
    include/cute/       target.h, machine.h, regalloc.h, …
```

## Target abstraction

`NcgTarget` (`include/cute/target.h`) carries:

- `encode` function pointer
- pointer size, stack align, arg count
- role regs: `r_ret`, `r_ret_hi`, `r_scratch*`, `r_fp`, `r_sp`, `r_arg[]`
- callee-saved list and RA pool

`ncg_encode()` always dispatches through the current target. Encoding is not hard-coded to x86 in shared machine code.

## Register allocation

`machine/regalloc.c` — linear-scan:

1. Build live intervals from IR order
2. Assign from target pool when `RMOX_RA=1`
3. Otherwise spill all to fixed stack homes

## Object files

`ncg_object_write_elf` sets `e_machine` from the active target (`62` = x86_64, `183` = aarch64).

## CLI (backend-related)

| flag | meaning |
|------|---------|
| (default) | native codegen + link |
| `-native` | same (compat) |
| `-target x86_64` \| `aarch64` | ISA |
| `-c` | object only |
| `-run` | compile, link, run |
| `-nasm` / `-S` | removed |

## Examples

```bash
./rmoxc examples/e_arith.rmx -o /tmp/e_arith
/tmp/e_arith
```

Native suite: `scripts/run_native_tests.sh`.
