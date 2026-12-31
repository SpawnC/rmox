
<p align="center">
  <img src="assets/logo.svg" alt="rMox programming language logo" width="720">
</p>

<h1 align="center">rMox</h1>

<p align="center">
  A statically typed systems language with a native compiler written in C11.
</p>

<p align="center">
  <strong>Release 2.7</strong> · <strong>Linux</strong> · <strong>x86-64 / AArch64 code generation</strong> · <strong>MIT License</strong>
</p>

---

rMox is a systems programming language built around explicit types, a C-like syntax, and a native compilation pipeline. Its compiler translates source code through an intermediate representation (IR) into machine code and ELF object files, then uses the system toolchain to link the final program.

The project is developed independently. This repository contains the compiler, native backend, runtime components, examples, and language documentation.

## At a glance

- **Native compilation:** source → frontend → IR → machine code → ELF → link.
- **Two code-generation targets:** x86-64 and AArch64.
- **Explicit types:** variables, function parameters, and return types are declared; fixed-width integers `i8`…`u64`.
- **Low-level building blocks:** pointers, fixed-size arrays, structs, enums, and function pointers.
- **Memory control:** manual allocation by default, with optional garbage-collected `gc func` regions.
- **Modules and headers:** `import`, `include`, and `.rmh` function-prototype headers.
- **Project helper:** `rmh` for initializing and building local projects.

## Example

```rmox
func add(int a, int b) -> int {
    return a + b;
}

func main() -> int {
    var int result = add(20, 22);
    print("The answer is: ");
    print_int(result);
    print("\n");
    return 0;
}
```

Save this as `hello.rmx`, then compile and run it:

```bash
./rmoxc hello.rmx -run
```

## Features

### Language

| Area | Current capabilities |
|---|---|
| Built-in types | `int` (=`i64`), `i8`/`i16`/`i32`/`i64`, `u8`/`u16`/`u32`/`u64`, `bool`, `char`, `string`, `float`, `void` |
| Compound types | `ptr[T]`, fixed-size `array T [N]`, `any`, `voidptr` |
| User-defined types | `struct`, `enum` |
| Functions | Explicit parameter and return types; function pointers |
| Control flow | `if` / `else`, `while`, `for`, `switch`, `break`, `continue` |
| Other constructs | `defer`, `yield`, `spawn`, `await` |
| Modules | `import`, `include`, `.rmh` prototype headers |

rMox does not use C-style `NULL` or `null`; the language uses `zero` for a null-like pointer value.

### Runtime and memory

- Manual memory management is the default model.
- Optional garbage collection is available for functions marked with `gc func`.
- Runtime and standard-library helpers include printing, string operations, `len`, `min`, `max`, `clamp`, `sign`, and `assert`.

### Native backend

- x86-64 and AArch64 machine-code generation.
- ELF64 object-file output.
- Linear-scan register allocation.
- Native executable linking through the host C toolchain.
- Restricted inline-assembly support on the x86-64 path.

Some capabilities are target- or runtime-specific. For example, the documented inline-assembly subset is not available for AArch64. See the [native backend notes](docs/NATIVE.md) for details.

## Requirements

The currently documented build environment is:

- Linux x86-64
- GCC or Clang with C11 support
- GNU Make
- A working system linker/toolchain

AArch64 object generation is supported. Running AArch64 binaries on an x86-64 host requires an appropriate cross-toolchain or target environment.


## Prebuilt binaries

If you do not want to build the compiler from source, download a ready `rmoxc` for your machine from the companion binary repository:

| Host | Download |
|------|----------|
| **Linux x86-64** | [rmoxc](https://github.com/SpawnC/rMoxbin/raw/main/x86_64/rmoxc) |
| **Linux AArch64** | [rmoxc](https://github.com/SpawnC/rMoxbin/raw/main/aarch64/rmoxc) |

```bash
# example: x86-64
curl -L -o rmoxc https://github.com/SpawnC/rMoxbin/raw/main/x86_64/rmoxc
chmod +x rmoxc
./rmoxc --help
```

```bash
# example: AArch64
curl -L -o rmoxc https://github.com/SpawnC/rMoxbin/raw/main/aarch64/rmoxc
chmod +x rmoxc
./rmoxc --help
```

These binaries are the compiler host builds (the machine that runs `rmoxc`). Cross-compiling user programs is separate: `./rmoxc file.rmx -target aarch64` still needs a cross linker on x86 hosts — see [NATIVE.md](docs/NATIVE.md).

Repo: [SpawnC/rMoxbin](https://github.com/SpawnC/rMoxbin).

## Build from source

```bash
git clone https://github.com/SpawnC/rmox.git
cd rmox
make
```

The build produces the compiler executable:

```text
./rmoxc
```

## Compile a program

Compile and link an executable:

```bash
./rmoxc hello.rmx -o hello
./hello
```

Compile and run in one step:

```bash
./rmoxc hello.rmx -run
```

Generate an object file:

```bash
./rmoxc hello.rmx -c -o hello.o
```

Select a code-generation target:

```bash
./rmoxc hello.rmx -target x86_64 -c -o hello-x86_64.o
./rmoxc hello.rmx -target aarch64 -c -o hello-aarch64.o
```

The default target is `x86_64`.

### Compiler options

| Option | Description |
|---|---|
| `-o <path>` | Set the output executable or object-file path |
| `-run` | Compile, link, and run the program |
| `-c` | Generate an object file without linking |
| `-target x86_64` | Generate x86-64 machine code |
| `-target aarch64` | Generate AArch64 machine code |
| `-v`, `--version` | Print compiler version |
| `-h`, `--help` | Show command-line help |

## Packages and modules

A project can keep local packages in `deps/`:

```text
my-project/
├── app.rmx
└── deps/
    └── util/
        └── src/
            └── main.rmx
```

A source file can import a module by name:

```rmox
import "util";
```

Package lookup can use the importing file's directory, `RMOX_PATH`, `lib/`, `deps/`, `RMOX_DEPS`, and paths configured in `rmox.toml`.

For additional package directories, set:

```bash
export RMOX_DEPS=/path/to/extra/packages
```

## `rmh` project helper

The repository includes `rmh`, a small helper for local rMox projects.

```bash
sh tools/rmh/rmh.sh init myapp
cd myapp
sh ../tools/rmh/rmh.sh check
sh ../tools/rmh/rmh.sh run
```

It supports project initialization, building, running, adding local package directories, and inspecting the project manifest. It currently uses local packages; the helper README notes that there is no remote package registry yet.

See the [`rmh` documentation](tools/rmh/README.md) for installation and command details.

## Examples

The [`examples/`](examples/) tree:

| Path | Content |
|------|---------|
| `examples/*.rmx` | small programs (arith, arrays, control flow, strings, …) |
| `examples/native/` | native-codegen smoke cases |
| `examples/gc/` | GC-related programs |
| `examples/hard/` | heavier stress cases |
| `examples/rmh/` | `.rmh` header + import demo |

```bash
./rmoxc examples/e_hello.rmx -run
./rmoxc examples/gc/g_basic.rmx -run
./rmoxc examples/native/n_fib.rmx -run
```

## Tests

Build and run the repository's test script:

```bash
make
bash ./test.sh
```

The test script compiles example programs and checks the output of selected golden tests.

The CI workflow also builds the compiler on Ubuntu and runs a smoke test. The garbage collector has a separate self-test target:

```bash
make gc-test
```

The native constant folder has a separate UBSan regression target:

```bash
make constfold-test
```

## Documentation

- [Language guide](docs/LanguageGuide.md) — syntax, types, language constructs, and standard-library usage.
- [Architecture](docs/architecture.md) — compiler pipeline, IR, native backend, and object generation.
- [Native backend notes](docs/NATIVE.md) — targets, register allocation, runtime, GC, and current backend limitations.
- [`rmh` helper](tools/rmh/README.md) — local project workflow.

## Project status

rMox is actively developed, and its feature set and implementation details may change. Some language and backend features have target-specific constraints or incomplete documentation. Check the language guide and backend notes before relying on a feature in a production project.

The project is currently focused on the compiler and local development workflow; `rmh` does not yet provide a remote package registry.

## Contributing

Contributions, bug reports, and feature suggestions are welcome.

- Read [CONTRIBUTING.md](CONTRIBUTING.md) before opening a pull request.
- Use the [issue templates](.github/ISSUE_TEMPLATE/) for bug reports and feature requests.
- For security-sensitive reports, see [SECURITY.md](SECURITY.md).

## Release history

| Version | Highlights |
|---|---|
| **2.7** | Fixed-width integers `i8`…`i64` / `u8`…`u64`; compound assign / `++` side effects fixed once |
| **2.6** | `.rmh` headers, `include`, and function prototypes |
| **2.5** | AArch64 target and linear-scan register allocation |
| **2.4** | x86 encoder under `targets/x86_64/` |
| **2.3** | Native runtime parity |
| **2.2** | Package paths and standard-library helpers |
| **2.1** | `rmh` project helper |
| **2.0** | Native code generation, GC, and modules |

## License

rMox is distributed under the [MIT License](LICENSE).
