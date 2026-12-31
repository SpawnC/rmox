# rMox Language Guide

rMox is a small systems language: explicit types, no C-style null, native codegen only.

Compile with `./rmoxc file.rmx -o prog` or `./rmoxc file.rmx -run`.

## Hello

```rmox
func main() -> int {
    print("Hello, World!\n");
    return 0;
}
```

Every program needs `main` returning `int`.

## Types

```rmox
var int n = 42;
var bool ok = true;
var char c = 'A';
var float f = 3.14;
var string s = "hi";
var array int [3] a = {1, 2, 3};
var ptr[int] p = &n;
```

| Type | Notes |
|------|--------|
| `int` | 64-bit signed (alias of `i64`) |
| `i8` `i16` `i32` `i64` | signed fixed width |
| `u8` `u16` `u32` `u64` | unsigned fixed width |
| `bool` | `true` / `false` |
| `char` | byte character |
| `float` | IEEE-754 binary32 in codegen (stored as 32-bit bits; literals parsed as f64 then narrowed) |
| `string` | string literal / runtime string |
| `void` | no value |
| `array T [N]` | fixed length |
| `ptr[T]` | pointer to `T` |
| `any` / `voidptr` | untyped pointer |

There is no `NULL` / `null`. Use `zero` for a null-like pointer value. Writing `NULL` is a moral error.

## Variables and constants

```rmox
var int x = 1;
const int MAX = 100;
```

Globals other than `const int` literals are not supported yet.

Shadowing in the same function gets a unique IR name; prefer clear names.

## Functions

```rmox
func add(int a, int b) -> int {
    return a + b;
}

func main() -> int {
    print_int(add(2, 3));
    print("\n");
    return 0;
}
```

Parameters and the return type are always written. Use `-> void` for functions that return nothing; a body is still required.

## Control flow

```rmox
if (x > 0) {
    print("pos\n");
} else {
    print("non-pos\n");
}

while (x > 0) {
    x = x - 1;
}

for (var int i = 0; i < 10; i = i + 1) {
    print_int(i);
}
```

`break` and `continue` only inside loops (or `break` in `switch`).

```rmox
switch (x) {
    case 1: { print("one\n"); }
    case 2: { print("two\n"); }
    default: { print("other\n"); }
}
```

## Pointers and arrays

```rmox
var int n = 10;
var ptr[int] p = &n;
print_int(p^);   // or dereference form supported by the dialect

var array int [4] a = {1, 2, 3, 4};
print_int(a[0]);
a[1] = 9;
```

Index checks may trap at runtime on out-of-range access.

## Structs and enums

```rmox
struct Point {
    int x;
    int y;
}

enum Color {
    Red,
    Green,
    Blue
}

func main() -> int {
    var Point pt;
    pt.x = 1;
    pt.y = 2;
    return 0;
}
```

Array fields inside structs are not supported yet.

## Print

```rmox
print("text\n");
print_int(42);
print_float(3.14);

// format-style helper (keeps print_int working too)
var int x = 50;
print("%int", x);
```

## Modules and headers

```rmox
import "util";
include "math";
include "math.rmh";
include <stdio>;     // system/stdlib header
```

`include <name>` searches `RMOX_INCLUDE`, `src/stdlibc/`, `/usr/local/include/rmox/`, `/usr/include/rmox/`.

I/O (`print`, `print_int`, …) lives in `stdlibc` and is linked only when needed.

`.rmh` files hold prototypes (no body, ends with `;`):

```rmox
//math.rmh
func abs(int x) -> int;
```

Provide the definition in a `.rmx` file. Package search uses the importer directory, `RMOX_PATH`, `lib/`, `deps/`, `RMOX_DEPS`, and `rmox.toml` paths.

## Memory and GC

Default: stack locals and managed helpers. Low-level allocation is **tier2**:

```rmox
unsafe {
    var ptr[int] p = raw_alloc(8);
    p^ = 42;
    raw_free(p);
}
```

`raw_alloc` / `raw_free` need either an `unsafe { }` block or a function marked `tier2`.
Without that the compiler errors.

Optional GC on a function:

```rmox
gc func work() -> int {
    var ptr[int] p = gc_alloc(8);
    // ...
    return 0;
}
```

Inside a `gc func`, do not mix manual free of GC objects. `gc_collect()` and `gc_used()` are available when GC is linked.

## Generators (`yield`)

Any function that uses `yield` becomes a generator (the `gen` keyword is optional).
Each call resumes after the last `yield`; a final `return` resets state so the next call starts over.
`yield` is not allowed in `main`.

```rmox
func g() -> int {
    yield 1;
    yield 2;
    return 9;
}

func main() -> int {
    print_int(g()); // 1
    print_int(g()); // 2
    print_int(g()); // 9
    return 0;
}
```

## Concurrency (`spawn` / `await`)

`spawn expr` forks a child process, evaluates `expr` there, and returns a handle.
`await handle` waits and returns the full `int` result (shared memory; not truncated to a byte).

```rmox
func work(int n) -> int { return n * 2; }

func main() -> int {
    var int h = spawn work(21);
    print_int(await h); // 42
    return 0;
}
```

`await 5` (a literal) is rejected. Semantics live in `src/backend/cute/runtime/rmox_rt.c`.

## Inline assembly

Only under the x86_64 native path, restricted dialect (not full assembler). One instruction per line; `;` starts a comment. Not available for `-target aarch64`.

## Compiler flags

| Flag | Meaning |
|------|---------|
| `-o path` | output binary or `.o` |
| `-run` | compile, link, run |
| `-c` | object only |
| `-target x86_64` \| `aarch64` | ISA (default x86_64) |

## Further reading

- [Architecture](architecture.md) — pipeline and `cute/` layout
- [Native backend](NATIVE.md) — RA, targets, runtime, GC notes
- [README](../README.md) — build and packages
