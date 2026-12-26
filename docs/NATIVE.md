# Native backend

rMox **2.6** compiles IR to machine code and ELF64. This is the **only** backend (the old NASM path was removed).

Lowering, register allocation, and encode live under `src/backend/cute/`.

## Use

```bash
./rmoxc file.rmx -o prog
./prog

./rmoxc file.rmx -run
./rmoxc file.rmx -c -o file.o
```

`-native` is optional and always on. `-nasm` and `-S` are rejected.

### Target ISA

Default is **x86_64**.

```bash
./rmoxc file.rmx -target x86_64 -o prog
./rmoxc file.rmx -target aarch64 -c -o file.o
```

| flag | effect |
|------|--------|
| `-target x86_64` | SysV x86-64 encode, `e_machine = 62` |
| `-target aarch64` | AArch64 encode, `e_machine = 183` (alias `arm64`) |

On an x86 host, aarch64 objects need a cross linker/toolchain to run.

## Runtime

Binaries link against `src/backend/cute/runtime/rmox_rt.c` and `gc_bundle.c` (print, math, strings, spawn helpers, GC).

```bash
# if rmoxc cannot find the runtime automatically:
RMOX_RT=/path/to/rmox/src/backend/cute/runtime/rmox_rt.c ./rmoxc file.rmx -o prog
```

## Register allocation

Linear-scan allocator: `src/backend/cute/codegen/machine/regalloc.c`.

- Every virtual register has a stack home so arrays stay contiguous.
- Phys regs are assigned only when `RMOX_RA=1` (default remains stack homes for stability).
- Pool is caller-saved / target-specific so values survive calls when RA is on.

```bash
RMOX_RA=1 ./rmoxc file.rmx -o prog
```

## GC

Optional: mark `gc func` so the function participates in the collector. Manual `raw_alloc` / free inside a `gc func` is an error. Stack is scanned conservatively when GC is active.

## Limits

- Inline asm is a **restricted x86_64 subset**, not full assembler text; not available on aarch64
- aarch64 host run needs cross tools on x86 CI
- RA default is conservative (stack homes)

## Inline asm

Restricted Intel-style subset lowered to `NcgInst` (GPR, simple memory, ALU, `syscall`, jumps/labels). One instruction per line; `;` starts a comment.

## Tests

```bash
bash scripts/run_native_tests.sh
# or:
for f in examples/e_*.rmx examples/native/n_*.rmx; do
  ./rmoxc "$f" -o /tmp/ex && /tmp/ex
done
```
