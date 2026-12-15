# Native backend (`-native`)

Experimental ELF64 codegen that skips NASM. Shared front-end and IR; lowering lives under `src/backend/cute/`.

## Use

```bash
./rmoxc file.rmx -native -o prog
./prog
```

Object only:

```bash
./rmoxc file.rmx -native -c -o file.o
```

## Runtime

Native objects are linked with:

```text
src/backend/cute/runtime/rmox_rt.c
```

Search order (compiler):

1. `RMOX_RT` environment variable
2. `src/backend/cute/runtime/rmox_rt.c` relative to cwd
3. Path next to the `rmoxc` binary

```bash
export RMOX_RT=$PWD/src/backend/cute/runtime/rmox_rt.c
```

### Provided symbols

| Symbol | Role |
|--------|------|
| `print` / `print_int` / `print_char` / `print_float` | I/O |
| `input` / `input_int` | stdin |
| `__rmox_exit` / `panic` | exit paths |
| `__rmox_bounds` / `__rmox_div0` | traps |
| `str_concat` / `__rmox_strbuf_ptr` | managed strings |
| `min` / `max` / `clamp` / `sign` / `assert` / `abs` | stdlib |
| `__rmox_sret` | multi-field struct return scratch |
| `gen_*_state` / `gen_*_save` | generators (BSS in object) |
| task / await helpers | async (simplified) |

`strlen`, `strcmp`, `strcpy`, `strcat` come from libc when linking with `gcc`.

## What works

- Arithmetic, control flow, functions, pointers, arrays with bounds traps
- Structs (RAX/RDX + sret), function pointers
- Generators (`yield` / resume via BSS state)
- Floats (SSE moves / ucomiss, NaN-aware compares)
- Strings: concat, `len` via `strlen`
- Package imports (`deps/`, `RMOX_DEPS`, …)

## Limits vs NASM path

- Async is cooperative stubs, not full `fork`/`wait` parity
- String buffers are fixed-size rotating pools (256 bytes × 64)
- Default still recommended for maximum compatibility: omit `-native`

## Architecture sketch

```text
AST → IR → ncg lower → encode → ELF .o → gcc link + rmox_rt.c → binary
```

See also `docs/architecture.md`.
