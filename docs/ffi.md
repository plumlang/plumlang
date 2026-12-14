# Foreign functions: calling C

A Plumlang program can call functions written in C, in a shared library:
a `.so` on Linux, a `.dylib` on macOS, a `.dll` on Windows. The language
side is in [spec section 15](spec.md#15-unsafe-code-foreign-functions-c);
this page is the guide.

> **Foreign functions are unsafe.** Plumlang checks everything a Plumlang
> program does, but it can't see into C. A foreign function declared with
> the wrong types, or C code with a bug, can crash the program or corrupt
> its memory. So foreign functions run only when the person running the
> program says so, with `--allow-ffi`. Use them for libraries you trust,
> declared with care.

## A first call

The C runtime's maths library is on every system, under a different name
on each. List the names, and the first that loads is used:

```plum
foreign "libm.so.6", "libm.dylib", "msvcrt" {
    branch cos(x: float) -> float
    branch sqrt(x: float) -> float
    branch pow(x: float, y: float) -> float
}

drop(cos(0.0))                     # 1.0
drop(pow(2.0, 10.0))               # 1024.0
drop([1.0, 4.0, 9.0].map(sqrt))    # [1.0, 2.0, 3.0]
```

```console
$ plum run maths.plum
maths.plum:2: IOError: cos() is a foreign function, in C, and C code runs only when it is allowed: plum run --allow-ffi (docs/ffi.md)
  in cos, line 2
  in <main>, line 7
$ plum run --allow-ffi maths.plum
1.0
1024.0
[1.0, 2.0, 3.0]
```

## Allowing C

| | Foreign functions |
|---|---|
| `plum run --allow-ffi program.plum` | run |
| `plum test --allow-ffi` | run, in every test |
| `plum run program.plum`, `plum test` | throw an `IOError` saying how to allow them |
| the REPL, `plum doc --test` | throw an `IOError` |
| the browser playground, any sandboxed run | throw an `IOError` (sandbox) |

Without permission nothing is loaded: the refusal comes before the
library is opened, at the first call of a foreign function. It is an
`IOError` like any other, so a program that can do without C can catch
it:

```plum
plant fast = try c_checksum(data) ?? checksum_in_plumlang(data)
```

`plum check` and `plum fmt` read foreign blocks like any other code; they
never load a library.

A foreign function's name is the name of the C function it calls, so the
language server won't rename it: a rename would leave every call looking
for a C function that isn't there. Rename it in C first, then in the
`foreign` block. Its parameters are Plumlang's own and can be renamed.

## Declaring foreign functions

```plum
foreign "./geometry", "/opt/geometry/lib/geometry.so" {
    branch area(width: float, height: float) -> float
    branch label(sides: int) -> str
}
```

A `foreign` block goes at the top level of a file (E0801). After the word
come the libraries to try, in order, then the functions, each written
like a `branch` with no body (E0802). The name of each is the name of the
C function. They are ordinary module functions: they can be called before
their declaration, passed as values, and imported by other modules with
`seed`.

`foreign` is a keyword only there, before a string: anywhere else it is
an ordinary name.

### Finding the library

- `"./geometry"`, `"../lib/geometry"`: from the directory of the file
  that declares it, like `seed ./x`. Use this for a library that ships
  with your program.
- A name with a `/` in it (`"lib/geometry"`, `"/opt/x/geometry.so"`): from
  the current directory, or an absolute path.
- A bare name (`"libm.so.6"`, `"msvcrt"`): wherever the system looks for
  libraries (`LD_LIBRARY_PATH` and the system's directories on Linux,
  `DYLD_LIBRARY_PATH` and `/usr/lib` on macOS, the program's directory,
  the system's directories and `PATH` on Windows).
- A file name with no `.` in it gets the system's ending: `"./geometry"`
  loads `geometry.so`, `geometry.dylib` or `geometry.dll`. A name with a
  `.` is used as written.

The library is loaded at the first call of one of its functions, and
then kept until the program ends; the function is looked up in it then.
If no name loads, or the library has no such function, the call throws an
`IOError` that names each library tried with the system's reason.

## Types

| Plumlang | C |
|---|---|
| `int` | `int64_t` |
| `float` | `double` |
| `bool` | `bool` (`_Bool`, `<stdbool.h>`) |
| `str`, `str?` | `const char *` |
| `Pointer`, `Pointer?` | `void *` (or any pointer to a C type) |
| no result | `void` |

A foreign function takes at most 4 arguments, without defaults (E0804).
Any other type is E0803.

The C function must have exactly these types. C's `int`, `long`,
`size_t`, `float` and unsigned types are different types, and calling a
function through the wrong type is undefined in C: on some systems it
happens to work, on others it gives wrong answers or crashes. To call
such a function, write a small C function with the types above that
calls it (see below).

### Who owns what

- **A `str` argument** is lent to C for the call: a NUL-terminated UTF-8
  string that C may read until it returns. To keep the text, C copies it.
  C must not write to it. A `str` that holds a zero byte can't be passed
  (C would see it cut short): that is a `ValueError`.
- **A `str` result** is copied into a new Plumlang `str` as soon as the
  call returns. The C text stays C's: Plumlang doesn't free it, so a
  function that returns text it allocated needs a second function to
  free it, called with the text as a `Pointer`, if it matters.
- **`NULL`**: for a `str?` or `Pointer?` result it gives `none`, and
  `none` passed for a `str?` or `Pointer?` parameter is `NULL`. A `NULL`
  result declared `str` or `Pointer` is a `ValueError`: declare it
  optional when C can return `NULL`.
- **A `Pointer`** is an address C gave: a handle on something of the
  library's. Plumlang keeps it and gives it back, and never reads, writes
  or frees what it points at; it prints as `<Pointer>`, and
  `p.address()` is the address as an `int` ([`pointer.md`](stdlib/pointer.md)).
  Free it through the library's own function, once, and don't use it
  after: Plumlang can't tell that it was freed.

## Writing a library for Plumlang

A C file whose functions use the types above:

```c
/* counter.c */
#include <stdint.h>
#include <stdlib.h>

#if defined(_WIN32)
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif

typedef struct Counter {
    int64_t value;
} Counter;

EXPORT void *counter_new(int64_t start) {
    Counter *c = malloc(sizeof *c);
    if (c != NULL) {
        c->value = start;
    }
    return c;
}

EXPORT int64_t counter_add(void *counter, int64_t by) {
    Counter *c = counter;
    c->value += by;
    return c->value;
}

EXPORT void counter_free(void *counter) {
    free(counter);
}
```

Build it as a shared library next to the program:

```sh
cc -shared -fPIC -o counter.so counter.c        # Linux
cc -shared -o counter.dylib counter.c           # macOS
gcc -shared -o counter.dll counter.c            # Windows, MinGW
cl /LD counter.c /Fe:counter.dll                # Windows, MSVC
```

and declare it:

```plum
foreign "./counter" {
    branch counter_new(start: int) -> Pointer?
    branch counter_add(counter: Pointer, by: int) -> int
    branch counter_free(counter: Pointer)
}

plant c = counter_new(10) ?? exit(1)
drop(counter_add(c, 5))     # 15
counter_free(c)
```

The library the tests use, [`tests/ffi/plumffi.c`](../tests/ffi/plumffi.c),
has a function of every kind; [`tests/ffi`](../tests/ffi) shows the calls.

### Wrapping a function with other types

To call a C function whose types aren't in the table, wrap it:

```c
#include <stdint.h>
#include <string.h>

/* size_t strlen(const char *) -> int64_t */
EXPORT int64_t text_length(const char *s) {
    return (int64_t)strlen(s);
}

/* int abs(int) -> int64_t */
EXPORT int64_t absolute(int64_t n) {
    return n < 0 ? -n : n;
}
```

The same goes for a function that takes more than 4 arguments, a struct,
or a callback: a C function shaped for Plumlang can call it.

## Not in this version

- Structs passed or returned by value.
- Callbacks: C calling Plumlang functions.
- Functions with a variable number of arguments (`printf`).
- More than 4 arguments; integer types other than `int64_t`; `float`
  (C's 32-bit one).
- Buffers: C writing into memory Plumlang gives it, arrays, out-parameters
  (`int *result`).
- C's global variables, and `errno`.

Wrapping in C reaches most of these today.

## Where it works

Foreign functions work in a `plum` that is linked dynamically: built
from source with `make` or CMake on Linux, macOS and Windows, and the
macOS and Windows release binaries. The Linux release binaries are
static (they run on any Linux, whatever its C library), and a static
program can't load libraries: there, a call throws an `IOError` with the
system's reason, `Dynamic loading not supported`. Build `plum` from
source to use foreign functions on Linux.

In the browser playground (WebAssembly) they are always refused.

A call into C runs to its end before anything else in the program does:
while it waits, every task waits (spec 12).

## How it works

There is no libffi and no assembly. A foreign function's C type is one of
a fixed set of shapes: up to 4 arguments, each an `int64_t`, a `double`,
a `bool` or a pointer, and a result of one of those or `void`.
`src/stdlib/ffi_shapes.c`, written by `tools/ffi-shapes.sh` (`make
ffi-shapes`), calls each shape through a C function pointer of exactly
its type, so the C compiler that builds `plum` follows the system's own
calling convention. The library is opened with `dlopen` (POSIX) or
`LoadLibrary` (Windows), in `src/stdlib/platform.c`.

## Errors

| | |
|---|---|
| [E0801](errors.md#e0801) | a `foreign` block not at the top level |
| [E0802](errors.md#e0802) | a `foreign` block written the wrong way |
| [E0803](errors.md#e0803) | a type C can't take or give |
| [E0804](errors.md#e0804) | more than 4 parameters, or a default |
| `IOError` | C isn't allowed in this run; the library can't be loaded; the library has no such function |
| `ValueError` | a `str` argument with a zero byte; `NULL` for a result not declared optional |
