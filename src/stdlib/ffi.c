/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Foreign functions: calling C in shared libraries (spec 15, docs/ffi.md).
 *
 * The compiler gives each foreign function a body that calls plum.ffi's
 * `call` with a description of the function and its own arguments. The
 * description is text, made once by the compiler:
 *
 *     NAME \x1e CODES \x1e WRITTEN \x1f PATH \x1e WRITTEN \x1f PATH ...
 *
 * NAME is the C function's name; CODES its result's code then its
 * parameters' (plum_ty_ffi_code: 'i' int, 'f' float, 'b' bool, 's' str,
 * 'S' str?, 'p' Pointer, 'P' Pointer?, 'n' none); then each library to
 * try, as the program wrote it (for messages) and the path to load.
 *
 * The first call of each function loads its library and finds the
 * function; later calls find both in this run's cache.
 *
 * Ownership: a str argument is lent to C for the call only (C copies it
 * to keep it); a str result is copied, and stays C's. A Pointer is an
 * address C gave: Plumlang never reads, writes or frees what is there.
 */
#include "stdlib/ffi.h"

#include "stdlib/native.h"
#include "stdlib/platform.h"
#include "util/alloc.h"
#include "util/map.h"

#include <stdio.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#define FIELD_SEP '\x1e'
#define PATH_SEP  '\x1f'

/* A foreign function, found. */
typedef struct FfiFunction {
    char *key; /* its description; the cache's key */
    size_t key_len;
    PlumFfiFn fn;
    int shape;
    char result;
    char params[PLUM_FFI_MAX_ARGS];
    int param_count;
    char name[128];
} FfiFunction;

/* What a run has loaded: libraries by path, functions by description. */
typedef struct FfiState {
    PlumMap libraries; /* path (owned copy) -> library */
    PlumMap functions; /* description -> FfiFunction */
} FfiState;

static const int state_key = 0;

static void state_free(void *p) {
    FfiState *st = p;
    size_t cursor = 0;
    const PlumMapEntry *e;
    while ((e = plum_map_next(&st->functions, &cursor)) != NULL) {
        FfiFunction *f = e->value;
        plum_free(f->key);
        plum_free(f);
    }
    cursor = 0;
    while ((e = plum_map_next(&st->libraries, &cursor)) != NULL) {
        plum_os_library_close(e->value);
        plum_free((char *)e->key);
    }
    plum_map_free(&st->functions);
    plum_map_free(&st->libraries);
    plum_free(st);
}

static FfiState *state_of(PlumNative *n) {
    void **slot = plum_native_program_data(n, &state_key, state_free);
    if (*slot == NULL) {
        FfiState *st = plum_alloc_zeroed(1, sizeof *st);
        plum_map_init(&st->libraries);
        plum_map_init(&st->functions);
        *slot = st;
    }
    return *slot;
}

static PlumFfiClass class_of(char code) {
    switch (code) {
    case 'i':
        return PLUM_FFI_INT64;
    case 'f':
        return PLUM_FFI_DOUBLE;
    case 'b':
        return PLUM_FFI_BOOL;
    case 'n':
        return PLUM_FFI_VOID;
    default:
        return PLUM_FFI_POINTER;
    }
}

/* The library at `path` (with the platform's ending added to a file name
 * that has none), loaded once a run. NULL with the reason in `why`. */
static void *library(FfiState *st, const char *path, size_t len, char *why, size_t size) {
    char full[1024];
    const char *base = path;
    for (size_t i = 0; i < len; i++) {
        if (path[i] == '/' || path[i] == '\\') {
            base = path + i + 1;
        }
    }
    bool dotted = memchr(base, '.', len - (size_t)(base - path)) != NULL;
    const char *suffix = dotted ? "" : plum_os_library_suffix();
    int w = snprintf(full, sizeof full, "%.*s%s", (int)len, path, suffix);
    if (w < 0 || (size_t)w >= sizeof full) {
        snprintf(why, size, "the path is too long");
        return NULL;
    }
    void *lib = NULL;
    if (plum_map_get(&st->libraries, full, (size_t)w, &lib)) {
        return lib;
    }
    lib = plum_os_library_open(full, why, size);
    if (lib != NULL) {
        char *key = plum_alloc((size_t)w + 1);
        memcpy(key, full, (size_t)w + 1);
        plum_map_set(&st->libraries, key, (size_t)w, lib);
    }
    return lib;
}

/* The function a description names: from the cache, or loaded now.
 * Throws (and returns NULL) if it can't be found. */
static FfiFunction *find_function(PlumNative *n, FfiState *st, const PlumString *desc) {
    void *found = NULL;
    if (plum_map_get(&st->functions, desc->chars, desc->len, &found)) {
        return found;
    }
    const char *p = desc->chars;
    const char *end = desc->chars + desc->len;
    const char *sep = memchr(p, FIELD_SEP, (size_t)(end - p));
    const char *codes = sep != NULL ? sep + 1 : end;
    const char *codes_end = codes < end ? memchr(codes, FIELD_SEP, (size_t)(end - codes)) : NULL;
    if (sep == NULL || codes_end == NULL || codes_end == codes ||
        codes_end - codes - 1 > PLUM_FFI_MAX_ARGS) {
        plum_native_throw(n, PLUM_ERROR_VALUE, "a foreign function's description is damaged");
        return NULL;
    }
    FfiFunction f;
    memset(&f, 0, sizeof f);
    if ((size_t)(sep - p) >= sizeof f.name) {
        plum_native_throw(n, PLUM_ERROR_VALUE,
                          "%.40s...(): a foreign function's name is at most %d "
                          "characters",
                          p, (int)sizeof f.name - 1);
        return NULL;
    }
    snprintf(f.name, sizeof f.name, "%.*s", (int)(sep - p), p);
    f.result = codes[0];
    f.param_count = (int)(codes_end - codes - 1);
    PlumFfiClass classes[PLUM_FFI_MAX_ARGS];
    for (int i = 0; i < f.param_count; i++) {
        f.params[i] = codes[1 + i];
        classes[i] = class_of(f.params[i]);
    }
    f.shape = plum_ffi_shape(class_of(f.result), classes, f.param_count);

    /* Each library in turn, until one loads; then the function in it. */
    char reasons[1024] = "";
    size_t used = 0;
    const char *written = NULL;
    int written_len = 0;
    void *lib = NULL;
    for (const char *at = codes_end + 1; at < end && lib == NULL;) {
        const char *stop = memchr(at, FIELD_SEP, (size_t)(end - at));
        stop = stop != NULL ? stop : end;
        const char *mid = memchr(at, PATH_SEP, (size_t)(stop - at));
        if (mid == NULL) {
            break;
        }
        written = at;
        written_len = (int)(mid - at);
        char why[512];
        lib = library(st, mid + 1, (size_t)(stop - mid - 1), why, sizeof why);
        if (lib == NULL && used < sizeof reasons) {
            int w = snprintf(reasons + used, sizeof reasons - used, "%s'%.*s': %s",
                             used > 0 ? "; " : "", written_len, written, why);
            used += w > 0 ? (size_t)w : 0;
        }
        at = stop < end ? stop + 1 : end;
    }
    if (lib == NULL) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s(): the C library can't be loaded: %s", f.name,
                          reasons);
        return NULL;
    }
    f.fn = plum_os_library_symbol(lib, f.name);
    if (f.fn == NULL) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s(): the C library '%.*s' has no function '%s'",
                          f.name, written_len, written, f.name);
        return NULL;
    }
    FfiFunction *kept = plum_alloc(sizeof *kept);
    *kept = f;
    kept->key = plum_alloc(desc->len + 1);
    memcpy(kept->key, desc->chars, desc->len + 1);
    kept->key_len = desc->len;
    plum_map_set(&st->functions, kept->key, kept->key_len, kept);
    return kept;
}

/*
 * Shapes are numbered by result, then by the number of arguments, then
 * by the arguments' classes as digits in base 4 (the first one the most
 * significant): the order tools/ffi-shapes.sh writes them in.
 */
int plum_ffi_shape(PlumFfiClass result, const PlumFfiClass *args, int argc) {
    if (argc < 0 || argc > PLUM_FFI_MAX_ARGS) {
        return -1;
    }
    int per_result = 0; /* 1 + 4 + 16 + ...: the argument lists of each result */
    int before = 0;     /* the lists with fewer than argc arguments */
    for (int k = 0, count = 1; k <= PLUM_FFI_MAX_ARGS; k++, count *= 4) {
        if (k < argc) {
            before += count;
        }
        per_result += count;
    }
    int digits = 0;
    for (int i = 0; i < argc; i++) {
        if (args[i] == PLUM_FFI_VOID) {
            return -1;
        }
        digits = digits * 4 + ((int)args[i] - 1);
    }
    return (int)result * per_result + before + digits;
}

static PlumValue pointer_value(void *address) {
    PlumHandle *h = plum_alloc_zeroed(1, sizeof *h);
    h->obj.refcount = 1;
    h->obj.type = PLUM_OBJ_HANDLE;
    h->kind = "Pointer";
    h->fd = (intptr_t)address; /* nothing to close: C owns what is there */
    return plum_obj(&h->obj);
}

/* call(description, arguments...): run a foreign function. */
static bool ffi_call(ARGS) {
    const PlumString *desc = plum_as_string(args[0]);
    const char *sep = memchr(desc->chars, FIELD_SEP, desc->len);
    int len = sep != NULL ? (int)(sep - desc->chars) : (int)desc->len;
    if (plum_native_sandboxed(n)) {
        return plum_native_throw(n, PLUM_ERROR_IO,
                                 "%.*s() calls C, which isn't allowed in this run (sandbox)", len,
                                 desc->chars);
    }
    if (!plum_native_ffi_allowed(n)) {
        return plum_native_throw(n, PLUM_ERROR_IO,
                                 "%.*s() is a foreign function, in C, and C code runs only when "
                                 "it is allowed: plum run --allow-ffi (docs/ffi.md)",
                                 len, desc->chars);
    }
    FfiFunction *f = find_function(n, state_of(n), desc);
    if (f == NULL) {
        return false;
    }
    if (argc - 1 != f->param_count || f->shape < 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s(): called with the wrong arguments",
                                 f->name);
    }
    PlumFfiValue in[PLUM_FFI_MAX_ARGS];
    memset(in, 0, sizeof in);
    for (int i = 0; i < f->param_count; i++) {
        PlumValue v = args[1 + i];
        switch (f->params[i]) {
        case 'i':
            in[i].i = plum_as_int(v);
            break;
        case 'f':
            in[i].d = plum_num(v);
            break;
        case 'b':
            in[i].b = plum_as_bool(v);
            break;
        case 's':
        case 'S': {
            if (plum_is_none(v)) {
                in[i].p = NULL;
                break;
            }
            const PlumString *s = plum_as_string(v);
            if (memchr(s->chars, '\0', s->len) != NULL) {
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "%s(): argument %d holds a zero byte, where C's text "
                                         "would end",
                                         f->name, i + 1);
            }
            in[i].p = s->chars; /* lent for the call: NUL-terminated, not to be kept */
            break;
        }
        default: /* 'p', 'P' */
            in[i].p = plum_is_none(v) ? NULL : (void *)plum_as_handle(v)->fd;
            break;
        }
    }
    PlumFfiValue out;
    memset(&out, 0, sizeof out);
    if (!plum_ffi_invoke(f->shape, f->fn, in, &out)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s(): no such shape of C function", f->name);
    }
    switch (f->result) {
    case 'n':
        *result = plum_none();
        break;
    case 'i':
        *result = plum_int(out.i);
        break;
    case 'f':
        *result = plum_float(out.d);
        break;
    case 'b':
        *result = plum_bool(out.b);
        break;
    case 's':
    case 'S':
        if (out.p == NULL) {
            if (f->result == 'S') {
                *result = plum_none();
                break;
            }
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "%s() returned NULL for its str; declare the result 'str?' "
                                     "to get none instead",
                                     f->name);
        }
        *result = plum_str_value(out.p, strlen(out.p)); /* a copy: the text stays C's */
        break;
    default: /* 'p', 'P' */
        if (out.p == NULL) {
            if (f->result == 'P') {
                *result = plum_none();
                break;
            }
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "%s() returned NULL for its Pointer; declare the result "
                                     "'Pointer?' to get none instead",
                                     f->name);
        }
        *result = pointer_value(out.p);
        break;
    }
    return true;
}

static const PlumNativeFunction ffi_functions[] = {
    {"call", "(description: str) -> none", ffi_call,
     "run a foreign function (the compiler writes the calls)"},
};

const PlumNativeModule plum_module_ffi_core = {
    "plum.ffi",    "foreign functions, internal: the calls the compiler writes for them",
    ffi_functions, sizeof ffi_functions / sizeof ffi_functions[0],
    NULL,          0,
};

/* p.address(): the address as a number, to print or compare. */
static bool pointer_address(ARGS) {
    (void)n;
    (void)argc;
    *result = plum_int((int64_t)plum_as_handle(args[0])->fd);
    return true;
}

static const PlumNativeFunction pointer_methods[] = {
    {"address", "(self: Pointer) -> int", pointer_address,
     "the address, as a number: to print or compare, not to do sums with"},
};

const PlumNativeModule plum_module_pointer = {
    "pointer",
    "the methods of Pointer, an address from C (no seed needed)",
    pointer_methods,
    sizeof pointer_methods / sizeof pointer_methods[0],
    NULL,
    0,
};
