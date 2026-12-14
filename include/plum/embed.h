/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Embedding Plumlang in a C or C++ program (libplum): docs/embedding.md.
 *
 *   PlumState *S = plum_state_new();
 *   if (plum_run_string(S, "main.plum", source, strlen(source)) != PLUM_OK) {
 *       fprintf(stderr, "%s", plum_error_text(S));
 *   }
 *   plum_state_free(S);
 *
 * Stability: within Plumlang 2.x this API only grows. Nothing here is
 * removed or changed in a way that breaks a program written against it,
 * in source or in binary; PLUM_API_VERSION goes up by one with each
 * release that adds to it. Every type is opaque or an enum whose values
 * keep their numbers.
 *
 * Ownership, in one rule: every PlumRef * the library hands you is yours,
 * and you free it with plum_ref_free. Functions that take a PlumRef *
 * only borrow it, with two exceptions, both in host functions: their
 * arguments are lent to you, read-only, for the length of the call (don't
 * free or change them), and the result you store in *result passes to the
 * library.
 *
 * A state, and the values made with it, are used by one thread at a time.
 * Free every value before freeing its state.
 */
#ifndef PLUM_EMBED_H
#define PLUM_EMBED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The version of this API: 1 is the first, in Plumlang 2.6. */
#define PLUM_API_VERSION 1

/* Building or using libplum as a shared library (DLL) on Windows. */
#if defined(_WIN32) && defined(PLUM_SHARED_BUILD)
#define PLUM_API __declspec(dllexport)
#elif defined(_WIN32) && defined(PLUM_SHARED)
#define PLUM_API __declspec(dllimport)
#elif defined(PLUM_SHARED_BUILD) && (defined(__GNUC__) || defined(__clang__))
#define PLUM_API __attribute__((visibility("default")))
#else
#define PLUM_API
#endif

/* An interpreter: compiled code, its global variables, its host functions. */
typedef struct PlumState PlumState;

/* A reference to one Plumlang value. */
typedef struct PlumRef PlumRef;

/* What a call into the library did. The numbers never change. */
typedef enum PlumStatus {
    PLUM_OK = 0,
    PLUM_ERR_COMPILE = 1,   /* the source has a syntax or type error */
    PLUM_ERR_RUNTIME = 2,   /* an error nothing caught, or a deadlock */
    PLUM_ERR_LIMIT = 3,     /* past the step or memory limit (plum_set_limits) */
    PLUM_EXITED = 4,        /* the program called exit() (plum_exit_code) */
    PLUM_ERR_NOT_FOUND = 5, /* plum_call: there is no such function */
    PLUM_ERR_TYPE = 6,      /* plum_call: an argument of the wrong type or number */
    PLUM_ERR_IO = 7,        /* plum_run_file: the file can't be read */
    PLUM_ERR_USAGE = 8      /* the API was misused: see plum_error_message */
} PlumStatus;

/* What a value is. The numbers never change; more may be added. */
typedef enum PlumKind {
    PLUM_KIND_NONE = 0,
    PLUM_KIND_BOOL = 1,
    PLUM_KIND_INT = 2,
    PLUM_KIND_FLOAT = 3,
    PLUM_KIND_STR = 4,
    PLUM_KIND_LIST = 5,
    PLUM_KIND_MAP = 6,
    PLUM_KIND_NULL = 7, /* a JSON null, in a Json value (not none) */
    PLUM_KIND_OTHER = 8 /* anything else: an object, a set, a tuple, a function, ... */
} PlumKind;

/*
 * A host function: C that Plumlang calls (plum_register). `args` are the
 * call's arguments, lent for the length of the call and read-only: to
 * change one, plum_ref_copy it and change the copy. Return PLUM_OK with
 * the result in *result (a new value, or a copy of an argument; NULL
 * means none), or the status of plum_throw to throw an Error in the
 * program.
 */
typedef PlumStatus (*PlumHostFn)(PlumState *S, const PlumRef *const *args, size_t argc,
                                 PlumRef **result, void *userdata);

/* PLUM_API_VERSION of the library linked in, and Plumlang's version ("2.6.0"). */
PLUM_API int plum_api_version(void);
PLUM_API const char *plum_version_text(void);

/* ---- States ---------------------------------------------------------- */

/* A new interpreter; NULL only if memory ran out. */
PLUM_API PlumState *plum_state_new(void);
/* Free it and everything it holds. NULL is fine. */
PLUM_API void plum_state_free(PlumState *S);

/* Where the program's output (drop, io) goes: stdout and stderr unless set. */
PLUM_API PlumStatus plum_set_output(PlumState *S, FILE *out, FILE *err);
/*
 * Limits for each run and each call, counted from zero every time; 0 is no
 * limit (the default). `max_steps` counts calls and backward jumps, which
 * bounds the time a run takes. `max_memory` is the bytes a run may have in
 * use beyond what it started with; it counts every allocation in the
 * process while it runs, so use it with one state running at a time. Past
 * a limit the program stops with PLUM_ERR_LIMIT. Memory is checked at
 * steps and when the run ends, not at each allocation: one operation can
 * take more before the program stops, and memory the machine can't give
 * ends the process (docs/embedding.md).
 */
PLUM_API PlumStatus plum_set_limits(PlumState *S, uint64_t max_steps, int64_t max_memory);
/* With `on`, functions that reach outside the process (files, the network,
 * running commands, sleeping) throw an IOError instead. */
PLUM_API PlumStatus plum_set_sandbox(PlumState *S, bool on);

/* ---- Running code ---------------------------------------------------- */

/*
 * Compile and run `source` (`len` bytes of UTF-8). Each run sees what the
 * runs before it declared: functions, variables, trees. `name` names the
 * code in errors, and relative imports (`seed ./x`) are found from it;
 * NULL means "main.plum". A run, like a call, is a whole program run: the
 * tasks it spawns end (or are stopped) before it returns.
 */
PLUM_API PlumStatus plum_run_string(PlumState *S, const char *name, const char *source, size_t len);
/* The same with the file at `path`. */
PLUM_API PlumStatus plum_run_file(PlumState *S, const char *path);

/*
 * Call the top-level function `name` that a run declared, with `argc`
 * arguments (borrowed), every one of them: default values aren't filled
 * in. An int is taken where a float is expected, and none where a Json
 * holds null. On PLUM_OK, *result (if `result` isn't NULL) gets the
 * function's result; otherwise it is set to NULL.
 */
PLUM_API PlumStatus plum_call(PlumState *S, const char *name, PlumRef *const *args, size_t argc,
                              PlumRef **result);

/* After PLUM_EXITED: the code the program gave exit(). */
PLUM_API int plum_exit_code(const PlumState *S);

/*
 * Once a program has exited or gone past a limit, the state is finished:
 * runs and calls give PLUM_ERR_USAGE. Make a new state to start again.
 */
PLUM_API bool plum_finished(const PlumState *S);

/* ---- Errors ---------------------------------------------------------- */
/*
 * The error of the last call that failed, until the next run or call.
 * Nothing is printed unless you print it. The strings belong to the state.
 */

/* "E0301" for a compile error (docs/errors.md); the error's type for a
 * runtime one ("ValueError", "Error"); "" if there is no error. */
PLUM_API const char *plum_error_code(const PlumState *S);
PLUM_API const char *plum_error_message(const PlumState *S);
/* The file, line and column it is at; "" and 0 where not known (runtime
 * errors have no column). */
PLUM_API const char *plum_error_file(const PlumState *S);
PLUM_API int plum_error_line(const PlumState *S);
PLUM_API int plum_error_column(const PlumState *S);
/* All of it, as `plum run` would print it: each compile error, or the
 * runtime error with the calls that led to it. */
PLUM_API const char *plum_error_text(const PlumState *S);

/* ---- Host functions -------------------------------------------------- */

/*
 * Make `fn` callable from Plumlang as host.<name>, after `seed host`.
 * `signature` is written like Plumlang: "(name: str, times: int) -> str",
 * with the types int, float, str, bool, none, Json, list[T], map[K, V] (K
 * int, str or bool) and T?; no `-> T` means none. Arguments arrive
 * checked; a result that doesn't fit the signature is an error in the
 * program. Registering a name again is PLUM_ERR_USAGE.
 */
PLUM_API PlumStatus plum_register(PlumState *S, const char *name, const char *signature,
                                  PlumHostFn fn, void *userdata);

/* In a host function: `return plum_throw(S, "what went wrong");` throws an
 * Error with that message, which the program may catch. */
PLUM_API PlumStatus plum_throw(PlumState *S, const char *message);

/* ---- Values ---------------------------------------------------------- */

/* New values. NULL if `S` is NULL, or for a str that isn't UTF-8. */
PLUM_API PlumRef *plum_ref_none(PlumState *S);
PLUM_API PlumRef *plum_ref_bool(PlumState *S, bool b);
PLUM_API PlumRef *plum_ref_int(PlumState *S, int64_t i);
PLUM_API PlumRef *plum_ref_float(PlumState *S, double f);
PLUM_API PlumRef *plum_ref_str(PlumState *S, const char *text, size_t len);
PLUM_API PlumRef *plum_ref_null(PlumState *S); /* a JSON null */
PLUM_API PlumRef *plum_ref_list(PlumState *S); /* empty */
PLUM_API PlumRef *plum_ref_map(PlumState *S);  /* empty */

/* Another reference to the same value. NULL gives NULL. */
PLUM_API PlumRef *plum_ref_copy(const PlumRef *r);
/* Let go of a reference. NULL is fine. */
PLUM_API void plum_ref_free(PlumRef *r);

PLUM_API PlumKind plum_ref_kind(const PlumRef *r);

/*
 * Read a value. Each checks the kind and returns false (or NULL) without
 * touching *out when it is another. plum_ref_as_float takes an int too.
 * plum_ref_as_str's text is NUL-terminated and lives as long as `r`.
 */
PLUM_API bool plum_ref_as_bool(const PlumRef *r, bool *out);
PLUM_API bool plum_ref_as_int(const PlumRef *r, int64_t *out);
PLUM_API bool plum_ref_as_float(const PlumRef *r, double *out);
PLUM_API const char *plum_ref_as_str(const PlumRef *r, size_t *len);

/* The items of a list, or the entries of a map; 0 for anything else. */
PLUM_API size_t plum_ref_len(const PlumRef *r);

/* Item `i` of a list (a new reference), or NULL if out of range. */
PLUM_API PlumRef *plum_ref_list_get(const PlumRef *list, size_t i);
/* Add `item` at the end. Lists are values: a list shared with another
 * reference is copied first, so only this reference sees the change. */
PLUM_API bool plum_ref_list_push(PlumRef *list, const PlumRef *item);

/* The value of `key` (int, str or bool) in a map (a new reference), or NULL. */
PLUM_API PlumRef *plum_ref_map_get(const PlumRef *map, const PlumRef *key);
/* Set key -> value; copied first if shared, like lists. */
PLUM_API bool plum_ref_map_set(PlumRef *map, const PlumRef *key, const PlumRef *value);
/* The keys of a map, in the order they were added, as a new list. */
PLUM_API PlumRef *plum_ref_map_keys(PlumState *S, const PlumRef *map);

#ifdef __cplusplus
}
#endif

#endif /* PLUM_EMBED_H */
