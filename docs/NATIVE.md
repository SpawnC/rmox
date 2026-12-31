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
./rmoxc file.rmx -target aarch64 -o prog
./rmoxc file.rmx -target aarch64 -c -o file.o
```

| flag | effect |
|------|--------|
| `-target x86_64` | SysV x86-64, `e_machine = 62`, link with host `gcc` |
| `-target aarch64` | AArch64, `e_machine = 183` (alias `arm64`) |

## AArch64 on an x86 host

Object generation is always available. To **link and run**:

```bash
# debian/ubuntu
sudo apt install gcc-aarch64-linux-gnu qemu-user

./rmoxc examples/e_hello.rmx -target aarch64 -run
./rmoxc examples/e_fib.rmx -target aarch64 -o fib.a64
qemu-aarch64 ./fib.a64
```

What `rmoxc` does for `-target aarch64`:

1. emits AArch64 ELF relocatable (`.o`)
2. links with `aarch64-linux-gnu-gcc -static` (or clang `--target=aarch64-linux-gnu`)
3. on `-run`, invokes `qemu-aarch64` / `qemu-aarch64-static` when not on a native arm64 host

Static link avoids needing an aarch64 dynamic loader under qemu.

If the cross compiler is missing, `rmoxc` still writes the `.o` and prints how to install the toolchain.

Note: plain `clang --target=aarch64-linux-gnu` without an aarch64 sysroot is **not** used — it pulls host headers and fails. Prefer `gcc-aarch64-linux-gnu`.

## Runtime

Binaries link against `src/backend/cute/runtime/rmox_rt.c` and `gc_bundle.c`.

```bash
export RMOX_RT=/path/to/rmox/src/backend/cute/runtime/rmox_rt.c
./rmoxc file.rmx -o prog
```

`RMOX_SRC_ROOT` is baked in at build time so includes and runtime resolve even if `rmoxc` is copied outside the tree.

## Register allocation

Linear-scan allocator: `src/backend/cute/codegen/machine/regalloc.c`.

- Virtual registers have stack homes so arrays stay contiguous.
- Phys regs when `RMOX_RA=1`.

To compare the two modes on deterministic host examples:

```bash
make
bash tests/ra_differential.sh
```

Both modes must compile and exit successfully with byte-identical stdout and
stderr. The script prints its fresh output directory for inspection. It is a
host differential check, not a replacement for the existing golden tests.

## GC

Optional: mark `gc func`. Manual free of GC objects inside a `gc func` is an error.

## Limits

- Inline asm is a restricted x86_64 subset; not available on aarch64
- Float lowering uses scalar FP ops on both targets; coverage still thinner than integer path
- aarch64 `-run` on x86 needs `qemu-user`

## Tests

```bash
./rmoxc examples/e_arith.rmx -run
./rmoxc examples/e_arith.rmx -target aarch64 -run   # needs cross + qemu
bash ./test.sh
bash ./tests/elf_objects.sh                       # needs GNU readelf (binutils), no cross linker
```

