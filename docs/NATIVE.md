# Native backend (`-native`)

rMox **2.5** optional path: IR → machine code → ELF64, without NASM.

Front-end and IR are shared with the default pipeline. Lowering, register allocation, and encode live under `src/backend/cute/`.

## Use

```bash
./rmoxc file.rmx -native -o prog
./prog
```

Object only (no link):

```bash
./rmoxc file.rmx -native -c -o file.o
```

### Target ISA

Default is **x86_64**.

```bash
./rmoxc file.rmx -native -target x86_64 -o prog
./rmoxc file.rmx -native -target aarch64 -c -o file.o
```

| flag | effect |
|------|--------|
| `-target x86_64` | SysV x86-64 encode, `e_machine = 62` |
| `-target aarch64` | AArch64 encode, `e_machine = 183` (alias `arm64`) |

On an x86 host, aarch64 objects need a cross linker/toolchain to run.

## Runtime

Native binaries link against `src/backend/cute/runtime/rmox_rt.c` (print, div0, strings, spawn helpers, …).

```bash
# if rmoxc cannot find the runtime automatically:
RMOX_RT=/path/to/rmox/src/backend/cute/runtime/rmox_rt.c ./rmoxc file.rmx -native -o prog
```

## Register allocation

Linear-scan allocator: `src/backend/cute/codegen/machine/regalloc.c`.

- Every virtual register still has a stack home `[fp - 8*(v+1)]` so arrays stay contiguous.
- Phys regs are assigned from a **callee-saved** pool so values survive calls like `print_int`:
  - x86_64: `RBX`, `R12`–`R15`
  - aarch64: `x19`–`x28`
- Scratch / return / arg regs are never in the pool (`RAX`/`RCX`/`RDX` on x86, `x0`/`x1` on aarch64).
- Prologue saves only the callee-saved regs that RA actually used.

```bash
# default: phys assignment on
./rmoxc file.rmx -native -o prog

# force all stack homes (debug / bisect)
RMOX_RA=0 ./rmoxc file.rmx -native -o prog
```

## Target layout

Both ISAs use the same file set under `targets/<arch>/`:

```text
targets/x86_64/
targets/aarch64/
  abi.c
  calling_convention.c
  encode.c
  encoding.c
  instructions.c
  registers.c
  target.c
  <arch>.c
```

Mid-end emits `NcgInst`. Encode is only through `NcgTarget.encode` (`ncg_encode`), so a new ISA is mostly a new `targets/` directory plus target init.

## What works

- Integers, arithmetic, compares, control flow
- Functions, calls, recursion
- Arrays, strings (runtime helpers)
- Inline asm subset (see below)
- Floats (x86 SSE path; aarch64 scalar FP ops encoded)
- `-target aarch64` integer-heavy encode + correct ELF machine

## Limits

- aarch64: no full on-host run without cross tools
- Inline asm is a restricted subset, not full NASM text
- GC / async native paths are still evolving

## Pipeline

```text
AST → IR → ncg lower (+ regalloc) → ncg_encode(target) → ELF .o → ld + rmox_rt
```

## Inline asm (`-native`)

Full NASM body is **not** accepted under `-native`. A restricted Intel-style subset is lowered to `NcgInst` (GPR, simple memory, ALU, `syscall`, jumps/labels).

On `-target aarch64`, the same IR path is used; unsupported ops fail at encode.

## Examples

```bash
for f in examples/e_*.rmx; do
  ./rmoxc "$f" -native -o /tmp/ex && /tmp/ex
done
```
