# backend/cute/

Native machine-code backend for rMox.

Pipeline: IR → lower → encode (x86_64 / aarch64) → ELF `.o` → link with `runtime/rmox_rt.c`.

```bash
./rmoxc file.rmx -o prog
./rmoxc file.rmx -target aarch64 -c -o file.o
```

## Layout

| Path | Role |
|------|------|
| `codegen/lowering/` | IR → `NcgInst` |
| `codegen/machine/` | regalloc, patches, dispatch |
| `codegen/targets/x86_64/` | encode + ABI |
| `codegen/targets/aarch64/` | encode + ABI |
| `object/` | ELF writer |
| `runtime/` | linked C runtime |
| `gc/` | optional mark-sweep |
| `include/cute/` | public headers for this backend |

See [docs/architecture.md](../../../docs/architecture.md) and [docs/NATIVE.md](../../../docs/NATIVE.md).
