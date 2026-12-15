# rmh — rMox helper

Introduced in **2.1**; current compiler series **2.3**.

Small local package helper. No remote registry yet.

## Install

```bash
cp tools/rmh/rmh.sh /usr/local/bin/rmh
```

Finds `rmoxc` via `PATH`, `./rmoxc`, `./build/rmoxc`, or `RMOXC=`.

For `-native` outside the repo tree set:

```bash
export RMOX_RT=/path/to/rmox/src/backend/cute/runtime/rmox_rt.c
```

## Commands

| Command | Meaning |
|---------|---------|
| `rmh init [name]` | `rmox.toml` + `src/main.rmx` + `deps/` |
| `rmh build [out]` | compile `entry` (default `a.out`) |
| `rmh run` | build temp binary and run |
| `rmh add <path>` | copy package into `deps/` |
| `rmh info` | print manifest |
| `rmh check` | verify `rmoxc` + entry |
| `rmh version` | prints helper version |

## Manifest

```toml
name = "app"
version = "0.1.0"
entry = "src/main.rmx"
# native = true
```

## Example

```bash
mkdir hello && cd hello
rmh init hello
rmh check
rmh run
```
