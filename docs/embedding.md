# Embedding Plumlang in C

libplum puts Plumlang inside a C or C++ program. The program can run
Plumlang code, call its functions with C values and read their results.
It can also give the code C functions of its own to call. The API is one
header, [`include/plum/embed.h`](../include/plum/embed.h), and one library.

This is the other direction from [foreign functions](ffi.md) (#128),
where a Plumlang program calls C in a shared library. Here a C program
holds Plumlang.

## Building libplum

With make (Linux, macOS, and MinGW on Windows):

```sh
make lib            # build/release/libplum.a
make embed-example  # builds examples/embed against it, runs it, checks its output
```

`libplum.a` holds everything: the compiler, the VM, the standard library
and the vendored Mbed TLS and SQLite. Link it with the system libraries
plum itself uses:

| System | Link with |
|---|---|
| Linux | `libplum.a -lm -ldl -lpthread` |
| macOS | `libplum.a -lm` |
| Windows (MinGW) | `libplum.a -lws2_32 -lbcrypt -lcrypt32` |

```sh
cc -std=c11 -Iinclude app.c build/release/libplum.a -lm -ldl -lpthread -o app
```

`make lib SQLITE=0` leaves SQLite out, and `make lib NANBOX=1` uses the
other value layout. The API is the same in every build.

The only global symbols in `libplum.a` are the functions of `embed.h`.
Everything else, plum's own functions and the vendored SQLite and Mbed
TLS included, is local to the library. A program can link its own
SQLite or Mbed TLS next to it: its calls go to its own copy, not to
plum's. (`make lib` needs `ld -r` and, outside macOS, `objcopy`. It
doesn't work with `LTO=1`.)

With CMake (any system, MSVC included), the target is `plum_embed`. Link
it, and its include directory and dependencies come with it:

```cmake
add_subdirectory(plumlang)
target_link_libraries(app PRIVATE plum_embed)
```

It builds `libplum.a`, or `libplum.lib` with MSVC. `-DPLUM_SHARED=ON`
also builds a shared library, `libplum.so` or `libplum.dylib`
(`libplum_shared.dll` with MSVC). A program using the DLL defines
`PLUM_SHARED` before including the header; the CMake target does it for
you.

The shared library exports the functions of `embed.h` and nothing else.
The static CMake target links plum's internal libraries as they are, so
their symbols stay global. A program with its own SQLite or Mbed TLS
should use the shared library, or `make lib`'s `libplum.a`.

There are no install rules yet: copy `include/plum/` and the library, or
use the CMake target.

## A complete example

[`examples/embed/main.c`](../examples/embed/main.c) is a longer version
of this, and CI builds and runs it on Linux, macOS and Windows.

```c
#include <plum/embed.h>

#include <stdio.h>
#include <string.h>

/* host.greeting(name: str) -> str, written in C */
static PlumStatus greeting(PlumState *S, const PlumRef *const *args,
                           size_t argc, PlumRef **result, void *userdata) {
    (void)argc;
    (void)userdata;
    size_t len = 0;
    const char *name = plum_ref_as_str(args[0], &len);
    if (len == 0) {
        return plum_throw(S, "greeting: the name is empty");
    }
    char text[256];
    int n = snprintf(text, sizeof text, "Hello, %.*s", (int)len, name);
    *result = plum_ref_str(S, text, (size_t)n < sizeof text ? (size_t)n : 0);
    return PLUM_OK;
}

static const char script[] =
    "seed host\n"
    "\n"
    "branch total(prices: list[float], tax: float) -> float {\n"
    "    plant sum = 0.0\n"
    "    for p in prices {\n"
    "        sum += p\n"
    "    }\n"
    "    return sum * (1.0 + tax)\n"
    "}\n"
    "\n"
    "branch welcome(name: str) -> str {\n"
    "    return host.greeting(name) + \"!\"\n"
    "}\n";

int main(void) {
    PlumState *S = plum_state_new();
    plum_register(S, "greeting", "(name: str) -> str", greeting, NULL);

    if (plum_run_string(S, "rules.plum", script, strlen(script)) != PLUM_OK) {
        fprintf(stderr, "%s", plum_error_text(S));
        plum_state_free(S);
        return 1;
    }

    /* total([9.5, 20.5], 0.1) */
    PlumRef *prices = plum_ref_list(S);
    PlumRef *price = plum_ref_float(S, 9.5);
    plum_ref_list_push(prices, price);
    plum_ref_free(price);
    price = plum_ref_float(S, 20.5);
    plum_ref_list_push(prices, price);
    plum_ref_free(price);
    PlumRef *tax = plum_ref_float(S, 0.1);
    PlumRef *args[] = {prices, tax};
    PlumRef *result = NULL;
    if (plum_call(S, "total", args, 2, &result) == PLUM_OK) {
        double sum = 0;
        plum_ref_as_float(result, &sum);
        printf("total: %.2f\n", sum); /* total: 33.00 */
        plum_ref_free(result);
    } else {
        fprintf(stderr, "%s", plum_error_text(S));
    }
    plum_ref_free(tax);
    plum_ref_free(prices);

    /* welcome("Ada") calls back into C */
    PlumRef *name = plum_ref_str(S, "Ada", 3);
    if (plum_call(S, "welcome", &name, 1, &result) == PLUM_OK) {
        printf("%s\n", plum_ref_as_str(result, NULL)); /* Hello, Ada! */
        plum_ref_free(result);
    }
    plum_ref_free(name);

    plum_state_free(S);
    return 0;
}
```

## States and runs

A `PlumState` is one interpreter: its compiled code, its global
variables and its host functions. `plum_state_new` makes one;
`plum_state_free` frees it and everything in it. States share nothing, so
a program can have several.

`plum_run_string(S, name, source, len)` checks, compiles and runs code.
`plum_run_file(S, path)` does the same with a file. Each run sees what the
runs before it declared, like entries in the [REPL](repl.md): one run
can define functions and a later one can use them. A run that fails
declares nothing.

Unlike REPL entries, each run and each call is a whole program run, as
`plum run` is. When its own code ends, the tasks it spawned take their
last turns before it returns. An error in one of them, which nothing
waited for, is the run's error (`PLUM_ERR_RUNTIME`). A task still
waiting then (for a channel, say) is stopped. Nothing carries over to
the next run or call, and nothing runs between them.

`name` names the code in errors, and `seed ./other` imports are found
relative to it. `NULL` means `main.plum`. Names starting with `<` are
refused: they mark modules built into plum.

Output from `drop` and `io` goes to `stdout` and `stderr` unless
`plum_set_output(S, out, err)` says otherwise. With the shared library on
Windows, pass streams from the same C runtime the DLL uses.

## Calling functions

`plum_call(S, "name", args, argc, &result)` calls a top-level function
(or a top-level variable that holds a function) by name.

- Pass every argument. Default values are filled in only by calls
  written in Plumlang.
- Each argument is checked against the parameter's type before anything
  runs. A wrong type or count gives `PLUM_ERR_TYPE`, and the message says
  which argument and why: `total(): argument 2 ('tax'): expected float,
  got a list`.
- An `int` is taken where a `float` is expected, as Plumlang does, and
  inside a `list[float]` too. `none` inside a `Json` becomes a JSON null.
- Parameters of types C can't make (objects of a tree, functions, sets,
  tuples, kinds) can't be called from C: `PLUM_ERR_TYPE`.
- No function of that name gives `PLUM_ERR_NOT_FOUND`.

`result` gets a new reference to the function's result, or `NULL` if the
call failed. Pass `NULL` for `result` to drop the result.

## Values

A `PlumRef *` is a reference to one Plumlang value. The values C can make
and read:

| Plumlang | Make | Read | `plum_ref_kind` |
|---|---|---|---|
| `none` | `plum_ref_none(S)` | | `PLUM_KIND_NONE` |
| `bool` | `plum_ref_bool(S, b)` | `plum_ref_as_bool(r, &b)` | `PLUM_KIND_BOOL` |
| `int` | `plum_ref_int(S, i)` | `plum_ref_as_int(r, &i)` | `PLUM_KIND_INT` |
| `float` | `plum_ref_float(S, f)` | `plum_ref_as_float(r, &f)` | `PLUM_KIND_FLOAT` |
| `str` | `plum_ref_str(S, text, len)` | `plum_ref_as_str(r, &len)` | `PLUM_KIND_STR` |
| `list[T]` | `plum_ref_list(S)`, `plum_ref_list_push` | `plum_ref_len`, `plum_ref_list_get` | `PLUM_KIND_LIST` |
| `map[K, V]` | `plum_ref_map(S)`, `plum_ref_map_set` | `plum_ref_len`, `plum_ref_map_get`, `plum_ref_map_keys` | `PLUM_KIND_MAP` |
| JSON null | `plum_ref_null(S)` | | `PLUM_KIND_NULL` |

A `Json` value is made of the others: `none` (or a JSON null), `bool`,
`int`, `float`, `str`, lists of `Json` and maps from `str` to `Json`. A
`Json` result reads the same way. A JSON null in it is `PLUM_KIND_NULL`.

Anything else a function can return (an object, a set, a tuple, a
function) is `PLUM_KIND_OTHER`. C can hold it, copy it and free it, but
not look inside it. It can't pass it to `plum_call` either: a parameter
of such a type gives `PLUM_ERR_TYPE`, whatever the value.

The readers check the kind. `plum_ref_as_int` on a `str` returns `false`
and leaves its output alone. `plum_ref_as_float` takes an `int` too.
`plum_ref_as_str` gives the text, NUL-terminated, for as long as the
reference lives. `plum_ref_str` copies the text and returns `NULL` if it
isn't UTF-8. Map keys are `int`, `str` or `bool`.

### Who frees what

- Every `PlumRef *` the library gives you is yours. Free it with
  `plum_ref_free` (`NULL` is fine) once you are done with it, and before
  you free the state it came from.
- Functions that take a `PlumRef *` only borrow it. `plum_call`,
  `plum_ref_list_push` and `plum_ref_map_set` take references of their
  own to what they keep; you still free yours.
- `plum_ref_copy` gives a second reference to the same value; each is
  freed on its own.
- In a host function, the arguments are lent to you for the length of
  the call, read-only (`const PlumRef *`): read them, copy them with
  `plum_ref_copy`, but don't free or change them. To change one, change
  a copy. The value you store in `*result` passes to the library. It may
  be a copy of an argument (`plum_ref_copy(args[0])`).
- Error strings (`plum_error_message` and the rest) belong to the state.
  They stay until the next run or call.

Lists and maps are values, as in Plumlang. Two references to one list
share it until one of them changes it. `plum_ref_list_push` and
`plum_ref_map_set` copy a shared list or map first, so only the
reference you changed sees the change. For the same reason a list can't
end up inside itself: pushing a list into itself pushes a copy. A
function that changes a list it was given changes its own copy, not
yours.

Plumlang frees memory by reference counting, so a value goes the moment
its last reference does. A `PlumRef` holds one reference.

## Host functions

`plum_register(S, name, signature, fn, userdata)` gives Plumlang a C
function. Code seeds the module `host` to call it, like any standard
module:

```
seed host
plant n = host.add(2, 3)

seed host { add }
plant m = add(2, 3)
```

Any module of the program can seed `host`: the run's own code, and the
files it imports with `seed ./other`.

The signature is written like Plumlang's. The types are `int`, `float`,
`str`, `bool`, `none`, `Json`, `list[T]`, `map[K, V]` (with `K` an `int`,
`str` or `bool`) and `T?`. Without `-> T` the result is `none`. The
checker checks every call against the signature, so the arguments a
host function gets always fit it. A host function can be registered
between runs, and a later run can use it. A name can be registered only
once.

```c
static PlumStatus add(PlumState *S, const PlumRef *const *args, size_t argc,
                      PlumRef **result, void *userdata) {
    int64_t a = 0, b = 0;
    plum_ref_as_int(args[0], &a);
    plum_ref_as_int(args[1], &b);
    *result = plum_ref_int(S, a + b);
    return PLUM_OK;
}

plum_register(S, "add", "(a: int, b: int) -> int", add, NULL);
```

A host function returns `PLUM_OK` with its result in `*result`, where
`NULL` means `none`. A result that doesn't fit the signature is an
`Error` in the program, not a crash. To fail, return
`plum_throw(S, "message")`. That throws an `Error` with the message where
the program called the function, and a `try` there can catch it.

While a run is under way, a host function can make and read values. It
can't start another run or call, or register functions: those give
`PLUM_ERR_USAGE`.

Host functions run even in a sandboxed state (`plum_set_sandbox`). The
host decides what they may do.

## Errors

Every API function that can fail returns a `PlumStatus`. The last error
stays in the state until the next run or call. Nothing is printed unless
you print it.

| Status | When |
|---|---|
| `PLUM_OK` | It worked. |
| `PLUM_ERR_COMPILE` | A syntax or type error. Nothing ran. |
| `PLUM_ERR_RUNTIME` | An error nothing caught, or a deadlock between tasks. |
| `PLUM_ERR_LIMIT` | Past the step or memory limit. |
| `PLUM_EXITED` | The program called `exit()`; `plum_exit_code(S)` has its code. |
| `PLUM_ERR_NOT_FOUND` | `plum_call`: no function of that name. |
| `PLUM_ERR_TYPE` | `plum_call`: an argument of the wrong type, or the wrong number of them. |
| `PLUM_ERR_IO` | `plum_run_file`: the file can't be read. |
| `PLUM_ERR_USAGE` | The API was misused: a NULL argument, a bad signature, a call from inside a run. |

The details:

- `plum_error_code(S)`: the code of a compile error, as listed in
  [errors.md](errors.md) (`E0402`), or the type of a runtime error
  (`IndexError`, `ValueError`, `Error`). It is `""` when there is no error.
- `plum_error_message(S)`: what went wrong, in one line.
- `plum_error_file(S)`, `plum_error_line(S)`, `plum_error_column(S)`:
  where it is. A runtime error has a line but no column (0). An error in
  a function names the file of the run that declared it, even when a
  later call runs it.
- `plum_error_text(S)`: all of it, as `plum run` would print it. For a
  compile error, every error of the run, one per line
  (`rules.plum:3:16: error[E0402]: ...`). For a runtime error, the error
  and the calls that led to it.

```c
if (plum_run_string(S, "rules.plum", src, len) != PLUM_OK) {
    fprintf(stderr, "%s:%d: %s [%s]\n", plum_error_file(S), plum_error_line(S),
            plum_error_message(S), plum_error_code(S));
}
```

## Limits and the sandbox

`plum_set_limits(S, max_steps, max_memory)` bounds each run and each call
on its own. Each starts again from zero. 0 means no limit, which is the
default.

- `max_steps` counts calls and backward jumps (loops), so it bounds the
  time code can take. An endless loop stops with `PLUM_ERR_LIMIT`.
- `max_memory` is how many bytes a run may have in use beyond what it
  started with. It counts every allocation in the process while the run
  goes on, so use it with one state running at a time.

`max_memory` is checked at each step and when the run ends, not at each
allocation. One operation (`"ab".repeat(n)`, say) can take far more than
the limit before the check sees it. The run still fails with
`PLUM_ERR_LIMIT`, but the memory was taken, and values held in global
variables stay until the state is freed. If the machine can't give that
memory at all, the process ends (see below). So `max_memory` bounds what
a script may keep, not the largest allocation it can ask for. For code
you don't trust, also bound the process itself: run it in a process of
its own, with the system's memory limits (`ulimit -v`, `setrlimit`, a
container or a Windows job object).

`plum_set_sandbox(S, true)` makes the functions that reach outside the
process throw an `IOError`: files, the network, running commands and
sleeping. Foreign functions (`--allow-ffi`) are always off in a state.

A program that calls `exit()` or goes past a limit has ended: the state
is finished (`plum_finished`), and later runs and calls give
`PLUM_ERR_USAGE`. Make a new state to start again.

Running out of memory itself (not the limit, the machine) ends the
process with a message and exit code 1, as it does in plum. The library
can't stop a run halfway through an allocation and leave the state
sound, so it doesn't try.

## Threads

A state, and the values made with it, are used by one thread at a time.
Different states can run on different threads, except with a memory
limit, which counts allocations across the whole process.

## Stability

`PLUM_API_VERSION` is 1 in Plumlang 2.6, the first version of this API.
Within Plumlang 2.x the API only grows:

- Nothing in `embed.h` is removed or renamed, and no function changes
  its parameters or what they mean. A program written against one 2.x
  release compiles against every later 2.x release (source
  compatibility) and works with its library without being rebuilt
  (binary compatibility, for the shared library).
- `PlumState` and `PlumRef` stay opaque, and the numbers of `PlumStatus`
  and `PlumKind` never change. New kinds of value or status may be
  added, so a `switch` over them should have a `default`.
- A release that adds to the API raises `PLUM_API_VERSION` by one.
  `plum_api_version()` gives the version of the library a program is
  linked with. A program can check it at startup:
  `plum_api_version() >= PLUM_API_VERSION`.

The rest of Plumlang's C code (everything under `src/`) is not part of
this promise.

## What it doesn't do yet

- Run precompiled bytecode. A state runs source code. Plumlang has no
  bytecode file format to load yet.
- Read objects of a tree, sets, tuples and kinds from C, or pass them
  in. C can hold such a value it was given and free it, nothing more.
- Turn a `Json` into JSON text or back. A script can do that with the
  `json` module.
- Install rules for the library and header.
