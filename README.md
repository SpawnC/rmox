# rMox

**rMox** is a statically typed systems programming language targeting Linux x86-64.

It is designed for low-level programming with explicit types, structured syntax, and native code generation.

The compiler is written in C11 and translates `.rmx` source files into native ELF executables using NASM and GNU `ld`.

## Features

- Static type system
- Native x86-64 code generation
- Functions and recursion
- Structures and enumerations
- Typed pointers
- Fixed-size arrays with runtime bounds checking
- Conditional statements and loops
- Switch statements
- Deferred execution with `defer`
- Generators with `yield`
- Asynchronous tasks with `spawn` and `await`
- Modules and imports
- Inline NASM assembly
- Built-in standard library
- Runtime error handling
- Len for arrays
- Shift operators `<<`, `>>`
- Peephole
- Constant folding 
## In development

**1.4**
- Clearer compiler diagnostics
- `for … in` over arrays

**1.5**
- `float` type
- `print_float`

- **1.6** — function pointers, human-readable `any`/`voidptr` (not a stub)
  
## Requirements

- Linux x86-64
- C compiler with C11 support
- GNU Make
- NASM
- GNU binutils (`ld`)

## Building

Clone the repository:

```
git clone https://github.com/SpawnC/rmox.git
cd rmox
```

Build the compiler:

```
make
```

Alternatively, use the build script:

```
./build.sh
```

## Getting Started

Create a file named `hello.rmx`:

```
func main() -> int {
    print("Hello, World!");
    return 0;
}
```

Compile it:

```
./rmoxc hello.rmx
```

Run the resulting executable:

```
./a.out
```

Every executable program must contain a `main` function returning an integer exit code.

# Language Overview

## Variables and Types

rMox is statically typed. Variables require an explicit type and initialization.

```
var int age = 18;
var bool enabled = true;
var char letter = 'A';
var string message = "Hello";
```

Built-in types:

- `int` — signed 64-bit integer.
- `bool` — boolean value.
- `char` — 1-byte character.
- `string` — pointer to a null-terminated byte string.
- `void` — represents the absence of a value.
- `ptr[T]` — typed pointer to `T`.
- `array T [N]` — fixed-size array containing `N` elements.

Custom types can also be defined using structures and enumerations.

There are no built-in nullable types or `NULL` value.

## Operators

Arithmetic operators:

```
+  -  *  /  %
```

Comparison operators:

```
==  !=  <  >  <=  >=
```

Logical operators:

```
&&  ||  !
```

Compound assignment operators are also supported.

Division and remainder by zero cause runtime traps.

## Functions

Functions are declared using the `func` keyword.

```
func add(int a, int b) -> int {
    return a + b;
}

func main() -> int {
    var int result = add(10, 20);
    print_int(result);
    return 0;
}
```

Functions support recursion, typed parameters, and return values.

## Control Flow

### Conditional Statements

Use `if`, `elif`, and `else` to control program execution.

```
if (x > 10) {
    print("Greater than 10");
} elif (x == 10) {
    print("Equal to 10");
} else {
    print("Less than 10");
}
```

### Loops

rMox supports `while` and `for` loops.

```
var int i = 0;

while (i < 5) {
    print_int(i);
    i = i + 1;
}
```

```
for (var int i = 0; i < 10; i = i + 1) {
    print_int(i);
}
```

### Switch

The language also supports `switch` statements for multi-branch control flow.

`break` and `continue` are available for loop control.

## Structures

Structures group multiple fields into a single type.

```
struct Point {
    int x;
    int y;
}
```

Structures can be passed to functions and returned by value.

Small structures may use `rax` and `rdx` for return values.

## Enumerations

Enumerations define named constant values.

```
enum Direction {
    NORTH,
    SOUTH,
    EAST,
    WEST
}
```

## Pointers

rMox supports explicitly typed pointers.

The address-of operator `&` obtains a variable's address.

```
var ptr[int] p = &x;
```

The `^` operator dereferences a pointer.

```
var int value = p^;
```

Pointers are explicitly typed. There is no `void*` or function pointer support.

Pointer validity and memory lifetimes are the programmer's responsibility.

## Arrays

rMox supports fixed-size arrays whose lengths are determined at compile time.

```
var array int [5] numbers;
```

Array accesses are checked at runtime. Accessing an element outside the array bounds causes a runtime trap.

## Deferred Execution

The `defer` statement schedules code to execute when the current block exits.

Multiple deferred operations execute in reverse order of declaration (LIFO).

Deferred operations also execute when leaving a block through `return`.

## Generators

Generators allow functions to suspend execution using `yield` and resume later.

Execution continues from the point where the previous yield occurred.

## Asynchronous Tasks

Asynchronous functions are declared with `async`.

Use `spawn` to start a task and `await` to wait for a task to complete.

The runtime supports up to 16 concurrent tasks and uses `fork` and `pipe` for task execution and communication.

## Inline Assembly

rMox allows embedding NASM assembly directly into source code.

This provides access to low-level processor instructions when ordinary language constructs are insufficient.

The compiler does not fully analyze register clobbers in inline assembly.

## Modules and Imports

The language supports modules, imports, and exported declarations.

Circular imports are not supported.

## Standard Library

rMox includes built-in functions for common operations.

### Input and Output

- `print` — prints a string.
- `print_int` — prints an integer.
- `print_char` — prints a character.
- `input` — reads input.
- `input_int` — reads an integer.

### Numeric Functions

- `abs` — absolute value.
- `min` — minimum of two values.
- `max` — maximum of two values.
- `rand` — random number generation.

### String Functions

- `strlen` — returns string length.
- `strcmp` — compares strings.
- `strcpy` — copies a string.
- `strcat` — concatenates strings.
- `strbuf` — provides string buffer functionality.

## Runtime and Diagnostics

The runtime detects several common errors:

- Division by zero.
- Remainder by zero.
- Array index out of bounds.

The compiler provides diagnostic codes `r1` through `r9` to identify compilation and semantic errors.

## Compiler Architecture

The compilation pipeline consists of the following stages:

1. Lexical analysis.
2. Parsing.
3. Import processing.
4. Type checking.
5. Semantic analysis.
6. Intermediate representation (IR).
7. NASM code generation.
8. Assembly using NASM.
9. Linking using GNU `ld`.

Generated executables use the System V AMD64 calling convention and the Linux ELF format.

## Limitations

The current version has several limitations:

- Linux x86-64 is the only supported target.
- No garbage collector.
- No ownership or borrow checker.
- No nullable types.
- No `void*`.
- No function pointers.
- No circular imports.

## Project Structure

```
rmox/
├── src/
│   └── runtime/
├── examples/
├── Makefile
├── build.sh
└── LanguageGuide.md
```

The project also includes the compiler implementation and supporting source files.

## Documentation

WikiBooks:https://ru.wikibooks.org/wiki/RMox

For a more detailed explanation of the language syntax, semantics, and compiler options, see [LanguageGuide.md](LanguageGuide.md).

## License

rMox is released under the MIT License.

See [LICENSE](LICENSE) for details
