# rMox Language Guide

Statically typed systems language for Linux x86-64. Source files use `.rmx`.

Compiler version: **2.3**

Build the compiler:

```bash
make -j        # or: make fast
./rmoxc file.rmx -run
./rmoxc file.rmx -S -o out.asm
```

---

## Types

```rmox
int       // 64-bit signed integer
float     // IEEE754 single precision
bool      // true / false
char      // one byte
string    // pointer to zero-terminated bytes
void      // only as a return type

ptr[T]              // pointer to T
array T [N]         // fixed array of N elements of type T
ptr[array T [N]]    // pointer to a fixed array
any / voidptr       // untyped pointer
ptr[func(...)->R]   // function pointer
```

Keyword `zero` is int `0` and is the readable stand-in for a null pointer value.

C-style `NULL` / `null` is a moral error and is rejected.

Structs and enums are user-defined types (see below).

---

## Variables

```rmox
var int x = 10;
var float f = 3.14;
var bool ok = true;
var string s = "hello";
var char c = 'A';
var int z = zero;

x = 20;
x += 1;
x -= 1;
x *= 2;
x /= 2;
x %= 3;
x <<= 1;
x >>= 1;
```

Names live in block scopes `{ }`. `for` and `for-in` introduce their own scope.

---

## Operators

Arithmetic:

```rmox
+  -  *  /  %
```

Comparison:

```rmox
==  !=  <  <=  >  >=
```

Logical:

```rmox
&&  ||  !
```

`&&` and `||` short-circuit. Their value is always `0` or `1` (not the operand value).

Bitwise:

```rmox
&  |  ^  ~  <<  >>
```

Other:

```rmox
-x      // negate
!b      // logical not
&x      // address of
*p      // dereference
p^      // postfix dereference
```

Compound assignment: `+= -= *= /= %= &= |= ^= <<= >>=`.

String `==` / `!=` compare contents (not pointers).

`int` and `float` promote automatically in mixed arithmetic.

Precedence is C-like: `* / %` bind tighter than `+ -`, which bind tighter than `<< >>`, then comparisons, then `&`, `^`, `|`, then `&&`, then `||`.

---

## Control flow

```rmox
if (cond) {
    ...
} elif (other) {
    ...
} else {
    ...
}

while (cond) {
    ...
}

for (var int i = 0; i < 10; i = i + 1) {
    ...
}

// assignment form without a new variable
for (i = 0; i < 10; i = i + 1) {
    ...
}
```

### for-in

Over a fixed array (elements) or an integer range `0 .. n-1`:

```rmox
var array int [3] a = {10, 20, 30};
for (var int x in a) {
    print_int(x);
}

for (var int i in 3) {
    // i = 0, 1, 2
}
```

### switch

```rmox
switch (x) {
    case 1:
        print("one\n");
    case 2, 3:
        print("two or three\n");
    default:
        print("other\n");
}
```

Only one `default` is allowed. `break` and `continue` work in loops. `var` is allowed inside case bodies.

---

## Functions

```rmox
func int add(int a, int b) {
    return a + b;
}

func main() -> int {
    return 0;
}
```

Return type may be written before the name or after `->`.
`func main()` without a type defaults to `int`.
`->` must be followed by a type.

Mutual recursion is supported. More than six arguments are passed on the stack.

```rmox
export func int helper(int x) {
    return x + 1;
}
```

---

## Arrays and len

```rmox
var array int [4] xs = {1, 2, 3, 4};
print_int(xs[0]);
xs[1] = 20;
print_int(len(xs));   // 4
```

The length of the initializer must match `[N]`.
`len` of a fixed array is folded at compile time when the size is known.

### Array pointers

```rmox
var array int [4] a = {10, 20, 30, 40};
var ptr[array int [4]] p = &a;
print_int(p[0]);
print_int(p[2]);
p[1] = 99;
```

`&` on an array yields `ptr[array T [N]]` (no silent decay to element pointer). Indexing through that pointer yields the element type.

---

## Pointers

```rmox
var int x = 10;
var ptr[int] p = &x;
print_int(*p);
*p = 20;
print_int(p^);

var any q = zero;
```

Function pointers:

```rmox
func int double(int x) { return x * 2; }

func main() -> int {
    var ptr[func(int) -> int] f = &double;
    print_int(f(21));
    return 0;
}
```

---

## Structs and enums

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

func main() -> int {
    var Point p = {1, 2};
    var Point q = p;
    q.y = 5;
    print_int(p.x + q.y);
    return 0;
}
```

Structs are passed and returned by value. Enum variant values must fit in a 32-bit signed integer.

---

## Float

```rmox
var float a = 1.5;
var float b = 2.0;
print_float(a + b);
print_float(a * b);
if (a < b) {
    print("less\n");
}
```

Use `print_float` for output. Integer operands promote to float when mixed.
Comparisons involving NaN are ordered only when both values are ordered (IEEE-style).

---

## defer

```rmox
{
    defer print("after\n");
    print("before\n");
}
```

Defers run when the enclosing block exits (including via `return`), in reverse order.

---

## Generators and async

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

`spawn` starts a child task (fork). `await` waits for the handle and returns the result.
This is a simple task table, not a full async runtime or scheduler.

---

## Builtins

| Name | Role |
|------|------|
| `print` | write a string |
| `print_int` | write an integer |
| `print_float` | write a float |
| `print_char` | write one character |
| `input` / `input_int` | read from stdin |
| `len` | array length (compile-time when known) |
| `sizeof (operand expression / variable; `sizeof(int)` type form is not parsed)` | size in bytes |
| `strbuf` | temporary mutable string buffer |
| `assert` | abort if condition is false |
| `zero` | integer 0 / readable null stand-in |

---

## Modules

```rmox
import "lib/util.rmx";

export func int helper(int x) {
    return x + 1;
}
```

Imported helpers stay available even when not marked `export`.
Circular imports are not supported.

---

## #override

```rmox
#override MAX 100
#override DOUBLE(x) ((x) * 2)
```

Function-like overrides take exactly one parameter.

---

## Inline assembly

```rmox
asm {
    "nop"
}
```

NASM syntax. Register clobbers are not fully analyzed by the compiler.

---

## Errors

The compiler prints a code `rN`, a message, and a caret under the source.

- `r2` - undefined name
- `r3` - type / arity mismatch
- `r5` - moral error (for example `NULL`)
- `r6` - tier / unsafe rule
- `r7` - unused variable (warning)

Any form of `NULL` / `null` is rejected:

> What kind of nonsense is that? It's not 1972 anymore

Use `zero` instead.

Division by zero and out-of-bounds array access abort at runtime.

---

## Full example

```rmox
func int fib(int n) {
    if (n <= 1) {
        return n;
    }
    return fib(n - 1) + fib(n - 2);
}

func main() -> int {
    var array int [5] xs = {1, 2, 3, 4, 5};
    var float pi = 3.14;
    var ptr[array int [5]] p = &xs;

    for (var int v in xs) {
        print_int(v);
        print(" ");
    }
    print("\n");

    print_int(len(xs));
    print(" ");
    print_int(p[0]);
    print("\n");

    print_float(pi * 2.0);
    print("\n");

    for (var int i = 0; i < 8; i = i + 1) {
        print_int(fib(i));
        print("\n");
    }
    return 0;
}
```

---

## Reserved words

```
any async await bool break case char continue default
defer elif else enum export false float for func gen
if import int return spawn string struct switch true
var void voidptr while yield asm sizeof (operand expression / variable; `sizeof(int)` type form is not parsed) ptr array zero
```


---

## Package search

`import "name"` resolves against, in order:

1. Directory of the importing file
2. `RMOX_PATH` entries (colon-separated)
3. `examples/`, `lib/`
4. `deps/`, `<importer>/deps/`
5. Package layout `deps/<name>/src/main.rmx`
6. `RMOX_DEPS` (colon-separated)
7. Paths from `rmox.toml` lines with `path = "..."`

Use `export` on declarations that other files may import.

---

## Extra stdlib

```rmox
min(a, b)
max(a, b)
clamp(x, lo, hi)
sign(x)      // -1, 0, or 1
assert(cond) // exits with message if cond is 0
```

---

## Tooling

- `rmoxc` — compiler (`-run`, `-S`, `-native`, `-v`)
- `tools/rmh/rmh.sh` — local helper (`init`, `build`, `run`, `add`)
