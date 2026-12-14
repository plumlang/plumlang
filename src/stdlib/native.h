/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The native layer: standard-library modules written in C.
 *
 * A module is a table of functions and constants. Each function has a
 * signature written like Plumlang (`(x: float, digits: int = 0) -> float`),
 * which is all the type checker and compiler need: a module is added by
 * writing its C functions and listing them, nothing else.
 *
 * In signatures, `num` means int or float: a parameter takes either, and a
 * `num` result is an int when every `num` argument is an int, else a float.
 * A parameter with `= default` may be left out; the function then sees
 * none in its place. The methods of str are a module named "str" whose
 * functions take `self: str` first.
 *
 * A native function gets its arguments (borrowed) and stores its result
 * with a reference of its own. On failure it calls plum_native_throw and
 * returns false.
 */
#ifndef PLUM_STDLIB_NATIVE_H
#define PLUM_STDLIB_NATIVE_H

#include "diag/diag.h"
#include "vm/value.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* The running program, as native functions see it. */
typedef struct PlumNative PlumNative;

typedef bool (*PlumNativeFn)(PlumNative *n, const PlumValue *args, int argc, PlumValue *result);

typedef struct PlumNativeFunction {
    const char *name;
    const char *signature;
    PlumNativeFn fn;
    const char *doc; /* one line, for `plum stdlib` */
} PlumNativeFunction;

typedef enum PlumNativeConstKind {
    PLUM_NATIVE_INT,
    PLUM_NATIVE_FLOAT,
    PLUM_NATIVE_INFINITY, /* not a constant expression everywhere (MSVC) */
    PLUM_NATIVE_STR,
} PlumNativeConstKind;

typedef struct PlumNativeConstant {
    const char *name;
    PlumNativeConstKind kind;
    int64_t i;
    double f;
    const char *s; /* PLUM_NATIVE_STR's text; NULL for the others */
    const char *doc;
} PlumNativeConstant;

typedef struct PlumNativeModule {
    const char *name;
    const char *doc;
    const PlumNativeFunction *functions;
    size_t function_count;
    const PlumNativeConstant *constants;
    size_t constant_count;
} PlumNativeModule;

/* ---- Looking modules up (compile time) ---------------------------- */

/* The methods of the handle type `name` (Listener, Connection, UdpSocket,
 * Pointer), or NULL. */
const PlumNativeModule *plum_native_handle_methods(const char *name);

/* Is `m` the methods of a type (str, Json, Task) rather than a module to seed? */
bool plum_native_is_methods(const PlumNativeModule *m);

/*
 * Is `m` internal: a helper of plum's own tools written in Plumlang
 * (plum.pkg), or the C under one (plum.bigint), which only modules built
 * (plum.pkg), or the C under one (plum.decimal), which only modules built
 * into plum may seed, and which
 * (plum.pkg, plum.zone), which only modules built into plum may seed, and which
 * (plum.pkg, plum.process), which only modules built into plum may seed, and which
 * `plum stdlib` doesn't list?
 */
bool plum_native_is_internal(const PlumNativeModule *m);

/* The standard module `name` ("math"), or NULL. */
const PlumNativeModule *plum_native_module(const char *name);
/* Every module but the internal ones, for listing; NULL past the end. */
const PlumNativeModule *plum_native_module_at(size_t i);
const PlumNativeFunction *plum_native_function(const PlumNativeModule *m, const char *name);
const PlumNativeConstant *plum_native_constant(const PlumNativeModule *m, const char *name);
/* A constant's type as Plumlang writes it: "int", "float" or "str". */
const char *plum_native_constant_type(const PlumNativeConstant *k);

/* Is `fn` a method, taking `self` first? (str.from_code doesn't.) */
bool plum_native_takes_self(const PlumNativeFunction *fn);

/* A function's number for CALL_NATIVE, and back. */
int plum_native_id(const PlumNativeFunction *fn);
const PlumNativeFunction *plum_native_by_id(int id);

/*
 * The CALL_NATIVE numbers from here up are the host program's functions,
 * when Plumlang is embedded (include/plum/embed.h): the module the
 * embedding gives the VM (plum_vm_set_host), which programs seed as
 * `seed host`. The standard library's numbers stay below it.
 */
#define PLUM_NATIVE_HOST_ID 0xF000

/* Is parameter `i` of `fn`'s signature a `num`? Is its result? */
bool plum_native_param_is_num(const PlumNativeFunction *fn, size_t i);
bool plum_native_result_is_num(const PlumNativeFunction *fn);

/* ---- What native functions can ask of the running program ---------- */

/* Throw a built-in error with a formatted message; returns false. */
PLUM_PRINTF(3, 4)
bool plum_native_throw(PlumNative *n, PlumErrorKind kind, const char *fmt, ...);

FILE *plum_native_out(PlumNative *n);
FILE *plum_native_err(PlumNative *n);

/* The text of a value, through its to_str(); NULL if that threw. */
PlumString *plum_native_text(PlumNative *n, PlumValue v);

/* A new, empty map, hashed with the program's key (so input can't choose
 * colliding keys). */
struct PlumTable *plum_native_new_map(PlumNative *n);

/* 64 random bits from the program's generator, and seeding it. */
uint64_t plum_native_random(PlumNative *n);
void plum_native_seed_random(PlumNative *n, uint64_t seed);

/* The program's own command-line arguments (after the file). */
/*
 * Sleep `seconds`. In a task this lets the other tasks run: it returns
 * false the first time (the call is made again when the time is up, and
 * then returns true). Inside a callback it simply waits.
 */
bool plum_native_sleep(PlumNative *n, double seconds);

/*
 * Wait until `fd` can be read (or, with `write`, written), for at most
 * `timeout` seconds (0: no limit). Returns 1 when the caller should try
 * again now, 0 when the task gave way (return false; the call is made
 * again once the socket is ready), and -1 when the time ran out.
 */
int plum_native_wait_io(PlumNative *n, intptr_t fd, bool write, double timeout);

/*
 * The number of the task making the call: different for each task of the
 * run (never reused), never 0. For a module that has to know which task
 * holds something it shares between them.
 */
uint64_t plum_native_task_id(PlumNative *n);

/*
 * A place a native call can keep things across its waits (how much of a
 * write is sent, a connection under way). Starts NULL; when the call ends,
 * `free_fn` is called on what's there.
 */
void **plum_native_call_state(PlumNative *n, void (*free_fn)(void *));

/*
 * A place a module can keep something for the whole run of the program
 * (the trusted CA certificates, loaded once), one for each `key`: the
 * address of something of the module's own. Starts NULL; when the program
 * ends, `free_fn` is called on what's there.
 */
void **plum_native_program_data(PlumNative *n, const void *key, void (*free_fn)(void *));

/* May foreign functions call C in this run (plum run --allow-ffi)? Is the
 * run sandboxed (PlumRunOptions.sandbox), which refuses them anyway? */
bool plum_native_ffi_allowed(PlumNative *n);
bool plum_native_sandboxed(PlumNative *n);

/* In a host function (PLUM_NATIVE_HOST_ID): the VM's host context, and
 * in *index the number of the function called. */
void *plum_native_host(PlumNative *n, size_t *index);

int plum_native_argc(PlumNative *n);
const char *plum_native_arg(PlumNative *n, int i);

/* ---- Helpers for writing them -------------------------------------- */

static inline double plum_num(PlumValue v) {
    return plum_is_int(v) ? (double)plum_as_int(v) : plum_as_float(v);
}

static inline PlumValue plum_str_value(const char *s, size_t len) {
    return plum_obj(&plum_string_new(s, len)->obj);
}

/* The code point of a one-character str, and the str of a code point, as
 * utf8.code and utf8.char give them; `who` names the function in errors. */
bool plum_utf8_code_of(PlumNative *n, const char *who, PlumValue text, PlumValue *result);
bool plum_utf8_char_of(PlumNative *n, const char *who, int64_t code, PlumValue *result);

/* The modules. */
extern const PlumNativeModule plum_module_math;
extern const PlumNativeModule plum_module_str;
extern const PlumNativeModule plum_module_io;
extern const PlumNativeModule plum_module_os;
extern const PlumNativeModule plum_module_time;
extern const PlumNativeModule plum_module_fs;
extern const PlumNativeModule plum_module_json;
extern const PlumNativeModule plum_module_json_value; /* the methods of Json values */
extern const PlumNativeModule plum_module_tasks;      /* Task and Channel methods (vm.c) */
extern const PlumNativeModule plum_module_net;
extern const PlumNativeModule plum_module_listener;   /* the methods of Listener */
extern const PlumNativeModule plum_module_connection; /* the methods of Connection */
extern const PlumNativeModule plum_module_udp;        /* the methods of UdpSocket */
extern const PlumNativeModule plum_module_hash;
extern const PlumNativeModule plum_module_pkg; /* plum.pkg, internal (src/orchard/native.c) */
extern const PlumNativeModule
    plum_module_pathlib; /* the path module (plum_module_path is the loader function) */
extern const PlumNativeModule plum_module_base64;
extern const PlumNativeModule plum_module_hex;
extern const PlumNativeModule plum_module_utf8;
extern const PlumNativeModule plum_module_csv;
extern const PlumNativeModule plum_module_uuid;
extern const PlumNativeModule plum_module_semver;
extern const PlumNativeModule plum_module_url;
extern const PlumNativeModule plum_module_toml;
extern const PlumNativeModule plum_module_crypto;
extern const PlumNativeModule plum_module_diff;
extern const PlumNativeModule plum_module_stats;
extern const PlumNativeModule plum_module_dotenv;
extern const PlumNativeModule plum_module_ini;
extern const PlumNativeModule plum_module_compress;
extern const PlumNativeModule plum_module_archive;
extern const PlumNativeModule plum_module_bigint_core; /* plum.bigint, internal: under bigint */
extern const PlumNativeModule plum_module_random;
extern const PlumNativeModule plum_module_regex;
extern const PlumNativeModule plum_module_decimal_core; /* plum.decimal, internal: under decimal */
extern const PlumNativeModule plum_module_html;
extern const PlumNativeModule plum_module_zone;    /* plum.zone, internal: under datetime */
extern const PlumNativeModule plum_module_process; /* plum.process, internal: under process */
extern const PlumNativeModule plum_module_mime;
extern const PlumNativeModule plum_module_terminal;
extern const PlumNativeModule plum_module_text;
extern const PlumNativeModule plum_module_yaml;
extern const PlumNativeModule plum_module_xml;
extern const PlumNativeModule plum_module_markdown;
extern const PlumNativeModule plum_module_template;
extern const PlumNativeModule plum_module_websocket_core; /* plum.websocket, internal */
extern const PlumNativeModule plum_module_sqlite_core;    /* plum.sqlite, internal */
extern const PlumNativeModule plum_module_ffi_core; /* plum.ffi, internal: foreign functions */
extern const PlumNativeModule plum_module_pointer;  /* the methods of Pointer */

#endif /* PLUM_STDLIB_NATIVE_H */
