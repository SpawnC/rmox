# Native codegen

rMox compiles IR to machine code and ELF64 under `src/backend/cute/`.

## Use

```bash
./rmoxc file.rmx -o prog
./prog

./rmoxc file.rmx -run
./rmoxc file.rmx -c -o file.o
```

### Target ISA

Default is **x86_64**.

```bash
./rmoxc file.rmx -target x86_64 -o prog
./rmoxc file.rmx -target aarch64 -c -o file.o
```

| flag | effect |
|------|--------|
| `-target x86_64` | SysV x86-64, `e_machine = 62` |
| `-target aarch64` | AArch64, `e_machine = 183` (alias `arm64`) |

On an x86 host, aarch64 objects need a cross toolchain to run.

## Runtime

Binaries link against `src/backend/cute/runtime/rmox_rt.c` and `gc_bundle.c`.

```bash
export RMOX_RT=/path/to/rmox/src/backend/cute/runtime/rmox_rt.c
./rmoxc file.rmx -o prog
```

## Register allocation

Linear-scan allocator: `src/backend/cute/codegen/machine/regalloc.c`.

- Virtual registers have stack homes so arrays stay contiguous.
- Phys regs when `RMOX_RA=1`.

## GC

Optional: mark `gc func`. Manual free of GC objects inside a `gc func` is an error.

## Limits

- Inline asm is a restricted x86_64 subset; not available on aarch64
- aarch64 host run needs cross tools on x86

## Inline asm

Restricted Intel-style subset. One instruction per line; `;` starts a comment.

## Tests

```bash
./rmoxc examples/e_arith.rmx -run
```
