# cute/gc — opt-in mark-and-sweep GC

## Language model

- Default `ptr[T]`: unmanaged; GC does not track it
- `gc` on a function: allocations in that scope may use the collector
- Mixing manual free with GC-managed objects in a `gc` function is an error at the language level

## Files

| File | Role |
|------|------|
| `heap.c` | Segments, freelist, block allocate |
| `alloc.c` | High-level alloc / realloc |
| `mark.c` | Mark phase, interior pointers |
| `sweep.c` | Sweep |
| `collect.c` | Collection orchestration |
| `policy.c` | Collection policy / thresholds |
| `typeinfo.c` | Type metadata for tracing |
| `barriers.c` | Write barriers / dirty slots |
| `roots.c` | Root registration |
| `debug.c` | Debug helpers |
| `api.c` / `gc.h` | Public API |
| `selftest.c` | Standalone tests |

## Notes

`gc_bundle.c` under `cute/runtime/` pulls these units together. The driver links `gc_bundle.c` into every executable build (alongside `rmox_rt.c`). Standalone GC tests: `make gc-test` when available.
