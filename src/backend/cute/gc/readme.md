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
| `barriers.c` | Write barriers / dirty slots |
| `roots.c` | Root registration |
| `api.c` / `gc.h` | Public API |
| `selftest.c` | Standalone tests |

## Notes

Linked into experiments as needed; not required for every `rmoxc` build. See mark/sweep comments in sources for capacity and barrier behaviour (hardened in the 2.0–2.2 cycle).
