# rMox

A small statically typed systems language. Source files use `.rmx`. Target: Linux x86-64.

---

## Types

```rmox
int       // 64-bit integer
bool      // true / false
char      // single byte
string    // pointer to zero-terminated bytes
void      // return type only

ptr[T]           // pointer to T
array T [N]      // array of N elements of type T
```

There is no `NULL`. Writing `null` / `NULL` is rejected.

---

## Variables

```rmox
var int x = 10;
var bool ok = true;
var string s = "hello";
var char c = 'A';

x = 20;
x += 1;
x -= 1;
x *= 2;
x /= 2;
x %= 3;
```

Scope is block-structured (`{ }`).

---

## Operators

```rmox
+  -  *  /  %
==  !=  <  <=  >  >=
&&  ||  !
&  |  ^  ~  <<  >>
-x  !b  ~n
&x      // address of
p^      // dereference
a[i]    // index
p.x     // field
sizeof(T)
```

`&&` and `||` short-circuit. Division by zero is a runtime trap.

---

## Control flow

```rmox
if (x > 0) {
    print("pos\n");
} elif (x < 0) {
    print("neg\n");
} else {
    print("zero\n");
}

while (n > 0) {
    n = n - 1;
}

for (var int i = 0; i < 10; i++) {
    print_int(i);
    print("\n");
}

switch (x) {
    case 1:
        print("one\n");
    case 2, 3:
        print("two or three\n");
    default:
        print("other\n");
}

break;
continue;
return;
return expr;
```

---

## Functions

```rmox
func int add(int a, int b) {
    return a + b;
}

func main() {
    print_int(add(2, 3));
    return 0;
}
```

Return type before the name or after an arrow:

```rmox
func int foo() { return 1; }
func foo() -> int { return 1; }
```

Arguments and results are passed by value. Recursion is allowed.

Every program must define `main`. The value returned from `main` is the process exit code.

---

## Structs

```rmox
struct Point {
    int x;
    int y;
}

func make_pt(int a, int b) -> Point {
    var Point p = {a, b};
    return p;
}

func main() {
    var Point p = {3, 7};
    print_int(p.x);
    p.y += 1;
    var Point q = make_pt(10, 20);
    return 0;
}
```

Structs are passed and returned by value. No methods, no inheritance.

---

## Enums

```rmox
enum Color {
    Red,
    Green = 10,
    Blue
}

// Red == 0, Green == 10, Blue == 11
print_int(Green);
```

---

## Arrays

```rmox
var array int [5] a = {10, 20, 30, 40, 50};
print_int(a[0]);
a[1] = 99;
var int i = 3;
print_int(a[i]);
```

Length is fixed at compile time. Out-of-bounds access is a trap.

---

## Pointers

```rmox
var int x = 42;
var ptr[int] p = &x;
print_int(p^);   // 42
p^ = 99;         // x == 99
```

---

## Strings

```rmox
var string s = "hello";
print(s);
print_int(strlen(s));
```

Built-ins: `strlen`, `strcmp`, `strcpy`, `strcat`, `strbuf`.

A string is a pointer to bytes, not a managed container.

---

## defer

```rmox
func main() {
    print("start\n");
    {
        defer print("inner\n");
        print("body\n");
    }
    defer print("outer\n");
    print("before return\n");
    return 0;
}
```

Output:

```
start
body
inner
before return
outer
```

`defer` runs when the enclosing block exits (including `return`). Multiple defers in one block run in reverse order.

---

## Generators

```rmox
gen func int seq() {
    yield 1;
    yield 2;
    yield 3;
    return 0;
}

func main() {
    print_int(seq());  // 1
    print_int(seq());  // 2
    print_int(seq());  // 3
    return 0;
}
```

Each call resumes after the last `yield`.

---

## async / spawn / await

```rmox
async func int work(int n) {
    return n * 2;
}

func main() {
    var int t = spawn work(21);
    print_int(await t);   // 42

    var int a = spawn work(3);
    var int b = spawn work(4);
    print_int(await a);   // 6
    print_int(await b);   // 8
    return 0;
}
```

`spawn` returns a handle (`int`). `await` waits and yields the integer result. Up to 16 concurrent tasks.

---

## Standard library

```rmox
print(s)
print_int(n)
print_char(c)
input()
input_int()

abs(x)
min(a, b)
max(a, b)
rand()

strlen(s)
strcmp(a, b)
strcpy(dst, src)
strcat(dst, src)
strbuf()
```

No import required.

---

## Modules

```rmox
import "lib/util.rmx";

export func int helper(int x) {
    return x + 1;
}
```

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

---

## Errors

The compiler reports code `rN` and points at the source with a caret.

Any `NULL` / `null` is a moral error:

> What kind of nonsense is that? It's not 1972 anymore

At runtime the process aborts on division by zero and on out-of-bounds array access.

---

## Full example

```rmox
func int fib(int n) {
    if (n <= 1) {
        return n;
    }
    return fib(n - 1) + fib(n - 2);
}

func main() {
    for (var int i = 0; i < 10; i++) {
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
defer elif else enum export false for func gen
if import int return spawn string struct switch
true var void while yield asm sizeof ptr array
```
