# rMox Language Guide

Statically typed systems language for Linux x86-64. Source files use `.rmx`.

Compiler version: **1.8**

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

ptr[T]           // pointer to T
array T [N]      // fixed array of N elements of type T
```

No `NULL`. Writing `null` or `NULL` is a moral error and is rejected.

Structs and enums are user-defined types (see below).

---

## Variables

```rmox
var int x = 10;
var float f = 3.14;
var bool ok = true;
var string s = "hello";
var char c = 'A';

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
```

Compound assignment: `+= -= *= /= %= &= |= ^= <<= >>=`.

String `==` / `!=` compare contents (not pointers).

`int` and `float` promote automatically in mixed arithmetic.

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

`break` and `continue` work in loops. `var` is allowed inside case bodies.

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

## Structs

```rmox
struct Point {
    int x;
    int y;
}

struct Vec3 {
    int x;
    int y;
    int z;
}

func Vec3 mk() {
    return {1, 2, 3};
}

func main() -> int {
    var Vec3 v = {10, 20, 30};
    print_int(v.x + v.y + v.z);
    print_int(mk().y);
    return 0;
}
```

Nested structs:

```rmox
struct Line {
    Point a;
    Point b;
}

var Line L = { {1, 2}, {3, 4} };
print_int(L.a.x);
```

---

## Enums

```rmox
enum Color {
    Red,
    Green = 5,
    Blue
}
```

---

## Arrays

```rmox
var array int [4] xs = {1, 2, 3, 4};
xs[0] = 99;
print_int(len(xs));   // 4
```

The length of the initializer must match `[N]`.  
Out-of-bounds access aborts at runtime.

---

## Pointers

```rmox
var int x = 10;
var ptr[int] p = &x;
print_int(*p);
*p = 20;
```

Function pointers:

```rmox
func int double(int x) { return x * 2; }

func main() -> int {
    var ptr[func int(int)] f = &double;
    print_int(f(21));
    return 0;
}
```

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
| `sizeof` | size in bytes |
| `strbuf` | temporary mutable string buffer |
| `assert` | abort if condition is false |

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

- `r2` — undefined name
- `r3` — type / arity mismatch
- `r5` — moral error (for example `NULL`)
- `r6` — tier / unsafe rule
- `r7` — unused variable (warning)

Any form of `NULL` / `null` is rejected:

> What kind of nonsense is that? It's not 1972 anymore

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

    for (var int v in xs) {
        print_int(v);
        print(" ");
    }
    print("\n");

    print_int(len(xs));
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
async await bool break case char continue default
defer elif else enum export false float for func gen
if import int return spawn string struct switch
true var void while yield asm sizeof ptr array
```
