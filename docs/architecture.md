# rMox architecture

Pipeline: source → IR → machine code → ELF → link.

## Goals

- C-like systems language, readable syntax
- Explicit memory by default; optional `gc` regions
- Targets: **x86_64** and **aarch64** via `NcgTarget`

## Pipeline

```text
source.rmx
  → lexer / parser/ / checker / semantic/
  → IR (backend/ir.c, backend/lower/*, opt.c)
  → ncg_native.c
       cute/codegen/lowering (+ regalloc)
       encode(target x86_64 | aarch64)
       ELF .o
  → gcc links .o + cute/runtime/rmox_rt.c + cute/gc_bundle.c
```

## Source layout (backend)

```text
src/backend/
  ir.c  opt.c  ncg_native.c  priv.h
  lower/
  cute/
    codegen/
      lowering/
      machine/
      optimizations/
      targets/
        x86_64/
        aarch64/
    object/
    runtime/
    gc/
    include/cute/
```

## Target abstraction

`NcgTarget` carries encode, ABI roles, RA pool, and stack rules. Encoding is not hard-coded to one ISA in shared machine code.

## Register allocation

`cute/codegen/machine/regalloc.c` — linear-scan with stack homes; phys assignment when `RMOX_RA=1`.

## Object files

ELF `e_machine` comes from the active target (`62` = x86_64, `183` = aarch64).

## CLI

| flag | meaning |
|------|---------|
| `-o path` | output |
| `-target x86_64` \| `aarch64` | ISA |
| `-c` | object only |
| `-run` | compile, link, run |

## Examples

```bash
./rmoxc examples/e_arith.rmx -o /tmp/e_arith
/tmp/e_arith
```
