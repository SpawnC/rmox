# rMox

<p align="center">
  <img src="assets/logo.svg" alt="rMox" width="720">
</p>

**rMox** is a statically typed systems language for Linux x86-64.

The compiler is written in C11. Default pipeline: source → IR → NASM → `ld`. Optional `-native` path emits ELF objects without NASM.

**Current release: 2.3**

## Features

- Explicit types, no C-style `NULL` / `null` (use `zero`)
- `int`, `bool`, `char`, `string`, `float`, `void`
- `ptr[T]`, `array T [N]`, `any` / `voidptr`, function pointers
- Structs, enums, `defer`, generators (`yield`), `spawn` / `await`
- Modules with `import` / `export`
- Package search: `deps/`, `RMOX_PATH`, `RMOX_DEPS`, `rmox.toml` paths
- Stdlib: `print`, `print_int`, `print_float`, `len`, `min`, `max`, `clamp`, `sign`, `assert`, strings
- `rmh` local project helper (`tools/rmh/`)
- Experimental `-native` machine codegen (`backend/cute/`)

## Requirements

- Linux x86-64
- `gcc` or `clang` (C11)
- GNU Make, NASM, `ld`

## Build

```bash
git clone https://github.com/SpawnC/rmox.git
cd rmox
make
# or: ./build.sh
```

Produces `./rmoxc`.

## Quick start

```rmox
func main() -> int {
    print("Hello, World!\n");
    return 0;
}
```

```bash
./rmoxc hello.rmx -run
./rmoxc hello.rmx -o hello
./rmoxc hello.rmx -S -o hello.asm
./rmoxc hello.rmx -native -o hello   # experimental, no NASM
```

Every program needs `main` returning `int`.

## Language snapshot

```rmox
var int n = 42;
var float f = 3.14;
var string s = "hi";
var array int [3] a = {1, 2, 3};
var ptr[int] p = &n;

func int add(int a, int b) {
    return a + b;
}

import "util";
```

Full syntax, types, control flow, modules, and stdlib:

- **[Language guide](docs/LanguageGuide.md)**
- **[Architecture](docs/architecture.md)**

## Packages

```bash
# layout
deps/util/src/main.rmx   # export func ...
app.rmx                  # import "util";
```

Search order includes the importer directory, `RMOX_PATH`, `lib/`, `deps/`, `RMOX_DEPS`, and `path = "..."` entries in `rmox.toml`.

```bash
export RMOX_DEPS=/path/to/extra/packages
```

## rmh

```bash
sh tools/rmh/rmh.sh init myapp
sh tools/rmh/rmh.sh build
sh tools/rmh/rmh.sh run
```

See [tools/rmh/README.md](tools/rmh/README.md).

For `-native` outside the repo tree:

```bash
export RMOX_RT=/path/to/rmox/src/backend/cute/runtime/rmox_rt.c
```

## Compiler flags

| Flag | Meaning |
|------|---------|
| `-o path` | output binary or object |
| `-run` | compile, link, execute |
| `-S` | emit NASM only |
| `-c` | object only (native path) |
| `-native` | ELF backend without NASM (see docs/NATIVE.md) |
| `-v` / `--version` | version |
| `-h` / `--help` | help |

## Project layout

```text
src/                 compiler front-end and IR
src/backend/         NASM emit + -native (cute/)
src/runtime/         host runtime helpers
examples/            sample programs
docs/                LanguageGuide.md, architecture.md
tools/rmh/           package helper
```

## Releases

| Version | Notes |
|---------|--------|
| **2.3** | native runtime parity + `docs/NATIVE.md`; expanded architecture notes |
| **2.2** | `deps/` / `RMOX_DEPS` / toml paths; `clamp`, `sign`, `assert`, `min`, `max` |
| **2.1** | `rmh` helper |
| **2.0** | `-native`, small GC, modules 2.0, managed strings |

Next: **2.4** deeper `backend/cute/` work (async parity, encoder coverage, GC wiring)


## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).  
Issues use templates under [`.github/ISSUE_TEMPLATE/`](.github/ISSUE_TEMPLATE/).

## License

See repository license file.
