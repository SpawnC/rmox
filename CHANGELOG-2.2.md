# rMox 2.2

## Package paths
- Import search adds `deps/`, `<source_dir>/deps/`, package layout `deps/<name>/src/main.rmx`
- `RMOX_DEPS=path:path` (same style as `RMOX_PATH`)
- Paths from `rmox.toml` lines with `path = "..."`

## Stdlib
- `min(a,b)`, `max(a,b)` (runtime)
- `clamp(x, lo, hi)`
- `sign(x)` -> -1 / 0 / 1
- `assert(cond)` exits with message on failure

## Version
- Compiler reports 2.2
