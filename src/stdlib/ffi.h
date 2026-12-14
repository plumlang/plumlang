/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Calling C functions in shared libraries (spec 15, docs/ffi.md).
 *
 * A foreign function's C type is one of a fixed set of shapes: up to
 * PLUM_FFI_MAX_ARGS arguments, each an int64_t, a double, a bool or a
 * pointer, and a result of one of those or void. Each shape is called
 * through a function pointer of exactly its type (src/stdlib/ffi_shapes.c,
 * written by tools/ffi-shapes.sh), so no assembly and no libffi.
 */
#ifndef PLUM_STDLIB_FFI_H
#define PLUM_STDLIB_FFI_H

#include <stdbool.h>
#include <stdint.h>

/* The most arguments a foreign function takes. */
#define PLUM_FFI_MAX_ARGS 4

/* The C types a value travels as. */
typedef enum PlumFfiClass {
    PLUM_FFI_VOID, /* results only */
    PLUM_FFI_INT64,
    PLUM_FFI_DOUBLE,
    PLUM_FFI_BOOL,
    PLUM_FFI_POINTER, /* const char * and void * alike */
} PlumFfiClass;

typedef union PlumFfiValue {
    int64_t i;
    double d;
    bool b;
    void *p;
} PlumFfiValue;

/* A C function, whatever its type; cast to its real type to call it. */
typedef void (*PlumFfiFn)(void);

/* The number of a shape: its result's class and its arguments' classes
 * (none of them PLUM_FFI_VOID); -1 for too many arguments. */
int plum_ffi_shape(PlumFfiClass result, const PlumFfiClass *args, int argc);

/* Call `fn` as shape `shape` with `args`; its result goes in *result.
 * False for a shape that doesn't exist. */
bool plum_ffi_invoke(int shape, PlumFfiFn fn, const PlumFfiValue *args, PlumFfiValue *result);

#endif /* PLUM_STDLIB_FFI_H */
