# rMox architecture

Compiler structure for **2.5**: source → IR → NASM (default) or `-native` ELF.

## Goals

- C-like systems language, readable syntax
- Explicit memory by default; optional `gc` regions
- One IR, two backends:
  - **default:** IR → NASM → `nasm` → `ld` / `gcc`
  - **optional:** IR → `ncg_` machine code → ELF64 → link with `rmox_rt.c`

## Pipeline

```text
source.rmx
  → lexer / parser / checker / semantic
  → IR (src/backend/ir.c)
  → either:
       emit.c  → .asm → nasm → .o → link
       or -native:
       lower.c (+ regalloc) → encode(target) → ELF .o → link + runtime
```

## Source layout (backend)

```text
src/backend/
  ir.c emit.c lower_*.c opt.c
  ncg_native.c          -native driver
  cute/
    codegen/
      lowering/         IR → NcgInst (lower.c, asm_native)
      machine/          regalloc, patches, target_dispatch
      optimizations/    peephole, fold, dce
      targets/
        x86_64/         encode + ABI
        aarch64/        same file set
    object/             ELF writer (e_machine from target)
    runtime/            rmox_rt.c
    gc/                 optional collector
    include/cute/       target.h, machine.h, regalloc.h, …
```

## Target abstraction

`NcgTarget` (`include/cute/target.h`) carries:

- `encode` function pointer
- pointer size, stack align, arg count
- role regs: `r_ret`, `r_ret_hi`, `r_scratch*`, `r_fp`, `r_sp`, `r_arg[]`
- callee-saved list and **RA pool** (callee-saved phys regs)

`ncg_encode()` always dispatches through the current target. x86 bytes do not live in a shared `machine/encoder` hard-coded path.

## Register allocation

`machine/regalloc.c` — linear-scan:

1. Build live intervals from IR order
2. Assign from target `r_ra_pool`
3. Spill to fixed stack homes

Phys assignment is on by default; `RMOX_RA=0` forces full spill.

## Object files

`ncg_object_write_elf` sets `e_machine` from the active target (`62` = x86_64, `183` = aarch64).

## CLI (backend-related)

| flag | meaning |
|------|---------|
| (default) | NASM path |
| `-native` | machine codegen + ELF |
| `-target x86_64` \| `aarch64` | ISA for `-native` |
| `-c` | object only |
| `-S` | leave assembly (NASM path) |

## Examples

Curated suite under `examples/e_*.rmx` (hello, arith, control, functions, arrays, …).

```bash
./rmoxc examples/e_arith.rmx -native -o /tmp/e_arith
/tmp/e_arith
# 13 7 30 3 1
```
