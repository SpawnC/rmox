# rMox

<p align="center">
  <img src="assets/logo.svg" alt="rMox" width="720">
</p>

**rMox** is a statically typed systems language for Linux x86-64.

The compiler is written in C11. Pipeline: source → IR → machine code → ELF → link.

**Current release: 2.6**

## Features

- Explicit types, no C-style `NULL` / `null` (use `zero`)
- `int`, `bool`, `char`, `string`, `float`, `void`
- `ptr[T]`, `array T [N]`, `any` / `voidptr`, function pointers
- Structs, enums, `defer`, generators (`yield`), `spawn` / `await`
- Modules with `import` / `include` and `.rmh` headers
- Package search: `deps/`, `RMOX_PATH`, `RMOX_DEPS`, `rmox.toml` paths
- Stdlib: `print`, `print_int`, `print_float`, `len`, `min`, `max`, `clamp`, `sign`, `assert`, strings
- Optional GC on `gc func` regions
- Native codegen for **x86_64** and **aarch64**
- `rmh` local project helper (`tools/rmh/`)

## Requirements

- Linux x86-64 (host)
- `gcc` or `clang` (C11)
- GNU Make

## Build

```bash
git clone https://github.com/SpawnC/rmox.git
cd rmox
make
# or: bash build.sh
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
./rmoxc hello.rmx -c -o hello.o
./rmoxc hello.rmx -target aarch64 -c -o hello.o
```

Every program needs `main` returning `int`.

## Language snapshot

```rmox
var int n = 42;
var float f = 3.14;
var string s = "hi";
var array int [3] a = {1, 2, 3};
var ptr[int] p = &n;

func add(int a, int b) -> int {
    return a + b;
}

include "math";
```

Full syntax and stdlib:

- **[Language guide](docs/LanguageGuide.md)**
- **[Architecture](docs/architecture.md)**

## Packages

```bash
deps/util/src/main.rmx
app.rmx                  # import "util";
```

Search order includes the importer directory, `RMOX_PATH`, `deps/`, `RMOX_DEPS`, and `path = "..."` entries in `rmox.toml`.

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

If `rmoxc` cannot find the runtime outside the tree:

```bash
export RMOX_RT=/path/to/rmox/src/backend/cute/runtime/rmox_rt.c
```

## Compiler flags

| Flag | Meaning |
|------|---------|
| `-o path` | output binary or object |
| `-run` | compile, link, execute |
| `-c` | object only (no link) |
| `-target x86_64` \| `aarch64` | ISA (default `x86_64`) |
| `-v` / `--version` | version |
| `-h` / `--help` | help |

## Project layout

```text
src/                 front-end
src/backend/         IR + native driver
src/backend/cute/    machine codegen, ELF, GC, runtime
src/runtime/         host helpers
examples/            samples
docs/                language guide, architecture
tools/rmh/           package helper
```

## Releases

| Version | Notes |
|---------|--------|
| **2.6** | `.rmh` headers, `include`, function prototypes |
| **2.5** | aarch64 target, linear-scan RA |
| **2.4** | x86 encoder under `targets/x86_64/` |
| **2.3** | native runtime parity |
| **2.2** | package paths + stdlib helpers |
| **2.1** | `rmh` helper |
| **2.0** | native codegen, GC, modules |

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).  
Issues use templates under [`.github/ISSUE_TEMPLATE/`](.github/ISSUE_TEMPLATE/).

## License

See repository license file.
