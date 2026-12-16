# rMox 2.4

## cute / targets
- x86-64 byte encoder moved to `src/backend/cute/codegen/targets/x86_64/encode.c`
- Mid-end uses `ncg_encode()` via `NcgTarget` vtable only
- `machine/encoder.c` is a stub pointer, not an arch implementation

## Notes
Default backend remains IR → NASM. `-native` unchanged for users.
