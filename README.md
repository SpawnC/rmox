# rMox

**rMox**

<p align="center">
  <img src="assets/logo.svg" alt="rMox" width="720">
</p>

is a statically typed systems language for Linux x86-64.

The compiler is written in C11. It turns `.rmx` source into native ELF binaries through an IR backend, NASM, and GNU `ld`.

Current release: **2.2**

## Features

- Static types; C-style `NULL` / `null` is rejected (moral error)
- Readable zero: keyword `zero` (int 0; usable where a null pointer is needed)
- Native x86-64 code generation (System V AMD64)
- Functions, recursion, structs, enums
- Typed pointers `ptr[T]`, fixed arrays `array T [N]`
- Array pointers `ptr[array T [N]]` (`&a`, `p[i]`)
- Human-readable untyped pointers `any` / `voidptr`
- Typed function pointers `ptr[func(T...) -> R]`
- `if` / `elif` / `else`, `while`, C-style `for`, `for ... in`
- `switch` with multi-case arms
- `defer`, generators (`yield`)
- Real async: `spawn` / `await` (fork + wait, simple task table)
- Modules 2.0: `export` visibility, `RMOX_PATH` search, hard error on missing import
- Inline NASM
- Built-in stdlib (`print`, `print_int`, `print_float`, `len`, ...)
- Constant folding and peephole opts
- Shift operators `<<` `>>`
- Compile-time `len` for fixed arrays
- `float` type, IEEE754 arithmetic, `print_float`
- Managed strings: `string + string`, `s += t` (concat into rotating buffers)
- `rmh` helper: init / build / run / vendor local deps (`tools/rmh/rmh.sh`)
- Package search: `deps/`, `RMOX_DEPS`, paths from `rmox.toml`
- Stdlib: `min`, `max`, `clamp`, `sign`, `assert`

## In development

| Version | Planned |
|---------|---------|
| **2.2** | released: `deps/` + `RMOX_DEPS` + `rmox.toml` path imports; `clamp`/`sign`/`assert`/`min`/`max` |
| **2.3** | native parity polish + docs |
| **2.4** | richer package manifests |

Default pipeline stays IR -> NASM -> `ld`. Optional direct machine-code path: `rmoxc file.rmx -native -o a.out` (experimental, ELF64 via `ncg_`).

## Requirements

- Linux x86-64
- C11 compiler (`gcc` or `clang`)
- GNU Make
- NASM
- GNU binutils (`ld`)

## Building

```bash
git clone https://github.com/SpawnC/rmox.git
make
```

Or:

```bash
./build.sh
```

This produces the `rmoxc` binary.

## Getting started

`hello.rmx`:

```rmox
func main() -> int {
    print("Hello, World!\n");
    return 0;
}
```

Compile and run:

```bash
./rmoxc hello.rmx          # writes a.out (or similar)
./a.out

./rmoxc hello.rmx -run     # compile, link, and execute
./rmoxc hello.rmx -S -o hello.asm   # emit NASM only
```

Every program needs a `main` that returns an `int` exit code.

## Language overview

### Types and variables

Types are explicit. Variables are declared with `var` and initialized.

```rmox
var int age = 18;
var bool enabled = true;
var char letter = 'A';
var string message = "Hello";
var float ratio = 3.14;
var int z = zero;
```

| Type | Meaning |
|------|---------|
| `int` | signed 64-bit integer |
| `bool` | `true` / `false` |
| `char` | one byte |
| `string` | pointer to zero-terminated bytes |
| `void` | return type only |
| `ptr[T]` | pointer to `T` |
| `array T [N]` | fixed array of `N` elements |
| `ptr[array T [N]]` | pointer to a fixed array |
| `float` | IEEE754 single-precision float |
| `any` / `voidptr` | untyped pointer (compatible with any `ptr[T]`) |
| `ptr[func(...)->R]` | function pointer |

Structs and enums are user-defined. C-style `NULL` / `null` is rejected with a moral error. Use `zero` instead of a null pointer or null integer.

### Operators

Arithmetic `+ - * / %`, comparison, `&&` `||` `!`, bitwise `& | ^ ~ << >>`, compound assignment, `&` / `*` / `^` for addresses and deref.

`&&` and `||` short-circuit and evaluate to `0` or `1`. Division or remainder by zero traps at runtime.

### Control flow

`if` / `elif` / `else`, `while`, C-style `for`, `for-in` over arrays or ranges, `switch` with multi-value `case` and one `default`.

`break`, `continue`, and `return` work as usual.

### Functions

```rmox
func int add(int a, int b) {
    return a + b;
}

func main() -> int {
    return add(2, 3);
}
```

### Arrays, len, array pointers

```rmox
var array int [5] a = {1, 2, 3, 4, 5};
print_int(len(a));

var ptr[array int [5]] p = &a;
print_int(p[0]);
p[1] = 99;
```

### Pointers

```rmox
var int x = 10;
var ptr[int] p = &x;
print_int(p^);
p^ = 99;

var any q = zero;
```

### Structs and enums

```rmox
struct Point {
    int x;
    int y;
}

enum Color {
    Red,
    Green = 10,
    Blue
}
```

Structs are passed and returned by value.

### defer

```rmox
{
    defer print("after\n");
    print("before\n");
}
```

Defers run when the enclosing block exits (including via `return`), in reverse order.

### Generators and async

```rmox
gen func int seq() {
    yield 1;
    yield 2;
    return 0;
}

func int work(int n) {
    return n * 2;
}

func main() -> int {
    print_int(seq());
    var int t = spawn work(21);
    print_int(await t);
    return 0;
}
```

`spawn` forks a child task; `await` waits for the result (simple task table, not a full scheduler).

### Modules

```rmox
import "lib/util.rmx";

export func int helper(int x) {
    return x + 1;
}
```

Circular imports are not supported.

### Inline assembly

```rmox
asm {
    "nop"
}
```

NASM syntax. Register clobbers are not fully analyzed.

## Standard library

| Category | Functions |
|----------|-----------|
| I/O | `print`, `print_int`, `print_float`, `print_char`, `input`, `input_int` |
| Numbers | `abs`, `min`, `max`, `rand`, `len` |
| Strings | `strlen`, `strcmp`, `strcpy`, `strcat`, `strbuf` |

No import is required for these.

## Runtime and diagnostics

Runtime traps:

- division / remainder by zero
- array index out of bounds

Compiler diagnostics use codes `r1`-`r9` plus a source caret. Example:

```text
file.rmx:4:5: error (r3): type mismatch in assignment: cannot assign 'string' to 'int'
```

`NULL` / `null` is rejected with a moral error. Prefer the keyword `zero`.

## Compiler architecture

1. Lexical analysis
2. Parsing
3. Import processing
4. Checking
5. Semantic analysis
6. IR
7. NASM emission
8. `nasm -f elf64`
9. `ld`

<p align="center">
  <img src="assets/pipeline.svg" alt="rMox compiler pipeline" width="460">
</p>

## Limitations

- Linux x86-64 only
- Explicit GC available (`gc` functions / `backend/cute/gc`); default code stays unmanaged
- No ownership / borrow checker
- No circular imports
- Async is a simple task model, not a full scheduler
- Default backend still uses NASM; `-native` emits machine code without NASM

## Project structure

```text
src/           # compiler sources
├── backend/   # ir / lower / emit / opt
└── runtime/   # runtime support
examples/      # sample programs
assets/        # logo and pipeline diagrams
Makefile
build.sh
LanguageGuide.md
README.md
```

## Documentation

- [LanguageGuide.md](LanguageGuide.md) - syntax and semantics
- [WikiBooks (RU)](https://ru.wikibooks.org/wiki/RMox)

## License

MIT. See [LICENSE](LICENSE).
