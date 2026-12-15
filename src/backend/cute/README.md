# backend/cute — native codegen

Historical folder name. Symbols use the `ncg_` prefix.

## Role (2.3)

Default builds still use IR → NASM (`emit.c`) → `ld`.

```bash
./rmoxc file.rmx -native -o prog
```

Pipeline:

```text
IR → lower.c → encoder → ELF64 .o → gcc -no-pie + rmox_rt.c → binary
```

## Layout

| Path | Role |
|------|------|
| `core/` | Context, buffers, types, diagnostics |
| `codegen/machine/` | Encoder, registers, patches |
| `codegen/lowering/` | IR → `NcgInst`, stack homes |
| `codegen/optimizations/` | Peephole, constant fold, DCE |
| `codegen/targets/x86_64/` | SysV ABI helpers |
| `object/` | ELF writer, symbols, relocs |
| `runtime/rmox_rt.c` | Native program runtime |
| `gc/` | Opt-in mark-sweep GC library |

## Status (2.3)

Working under `-native`:

- Integers, control flow, calls, stack args 7+
- Arrays + bounds trap, div0 trap
- Structs (RAX/RDX + sret), function pointers
- Generators (BSS state/save)
- Floats (including NaN-aware compares, `print_float`)
- Managed string concat, `len` via libc `strlen`
- Stdlib helpers in `rmox_rt.c` (`min`/`max`/`clamp`/`sign`/`assert`/…)

Still lighter than NASM:

- Async is simplified vs full `fork`/`wait` tables in `emit.c`
- String buffers are fixed rotating pools

User docs: [docs/NATIVE.md](../../../docs/NATIVE.md).
