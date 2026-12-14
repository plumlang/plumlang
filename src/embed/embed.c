/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The embedding API (include/plum/embed.h, docs/embedding.md).
 *
 * A state is a REPL session without the prompt: every run is an entry,
 * checked and compiled against the names the entries before it declared
 * (src/repl), and run on one VM that keeps the globals. plum_call finds a
 * function among those names and calls its value from its global slot.
 * Host functions are a native module of the state's own, "host", which
 * entries seed like a standard module (src/stdlib/native.h).
 *
 * Plumlang is statically typed, and the VM trusts the checker: a value
 * crossing from C is checked against the type the program expects, and
 * converted where Plumlang converts (an int to a float, none to a JSON
 * null inside a Json), before any Plumlang code sees it.
 */
#include "plum/embed.h"

#include "check/flow.h"
#include "check/resolve.h"
#include "check/typecheck.h"
#include "check/types.h"
#include "compiler/compiler.h"
#include "module/loader.h"
#include "orchard/toml.h"
#include "plum/version.h"
#include "stdlib/native.h"
#include "util/alloc.h"
#include "util/random.h"
#include "vm/table.h"
#include "vm/vm.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* How deep a value from C may nest, and how many parameters a host
 * function may have (the checker reads at most 32). */
#define MAX_DEPTH  200
#define MAX_PARAMS 32
/* CALL_NATIVE numbers from PLUM_NATIVE_HOST_ID to 0xFFFF. */
#define MAX_HOST_FUNCTIONS (0x10000 - PLUM_NATIVE_HOST_ID)

struct PlumRef {
    PlumValue v; /* holds one reference */
};

/* A type a value from C can be checked against. */
typedef enum TyKind {
    TY_NONE,
    TY_BOOL,
    TY_INT,
    TY_FLOAT,
    TY_STR,
    TY_JSON,
    TY_LIST,     /* of a */
    TY_MAP,      /* from a to b */
    TY_OPTIONAL, /* a or none */
} TyKind;

typedef struct Ty {
    TyKind kind;
    struct Ty *a;
    struct Ty *b;
} Ty;

typedef struct HostFunction {
    char *name;
    char *signature; /* as written out again, for the checker */
    Ty *result;
    PlumHostFn fn;
    void *userdata;
} HostFunction;

struct PlumState {
    PlumModules modules; /* every run and import; their arena holds the syntax trees */
    PlumReplScope scope; /* the names runs declared, for the next ones */
    PlumReplCompiler *compiler;
    PlumVM *vm;
    /* The program so far, as the last run's compile described it: the VM
     * keeps pointers into it (its error trees) for later calls. */
    PlumCompiled compiled;
    PlumRunOptions options;
    bool busy;     /* running: a host function can't start another run */
    bool finished; /* exited, or past a limit */
    int exit_code;
    /* host functions */
    PlumNativeModule host;
    PlumNativeFunction *natives; /* host.functions */
    HostFunction *hosted;
    size_t host_count;
    char *thrown; /* plum_throw's message, while a host function runs */
    /* the last error */
    PlumStatus status;
    char code[64];
    char *message;
    char *file;
    int line;
    int column;
    char *text;
};

/* ------------------------------------------------------------------ */
/* Errors                                                              */
/* ------------------------------------------------------------------ */

PLUM_PRINTF(1, 0)
static char *vformat(const char *fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    size_t size = n > 0 ? (size_t)n + 1 : 1;
    char *text = plum_alloc(size);
    text[0] = '\0';
    vsnprintf(text, size, fmt, args);
    return text;
}

PLUM_PRINTF(1, 2)
static char *format(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    char *text = vformat(fmt, args);
    va_end(args);
    return text;
}

static void clear_error(PlumState *S) {
    plum_free(S->message);
    plum_free(S->file);
    plum_free(S->text);
    S->status = PLUM_OK;
    S->code[0] = '\0';
    S->message = NULL;
    S->file = NULL;
    S->line = 0;
    S->column = 0;
    S->text = NULL;
}

/* An error of the API's own (not the program's): the message is the text. */
PLUM_PRINTF(3, 4)
static PlumStatus fail(PlumState *S, PlumStatus status, const char *fmt, ...) {
    clear_error(S);
    va_list args;
    va_start(args, fmt);
    S->message = vformat(fmt, args);
    va_end(args);
    S->status = status;
    snprintf(S->code, sizeof S->code, "%s", "Error");
    S->text = format("error: %s\n", S->message);
    return status;
}

/* The program's error that ended a run or call, as the VM kept it. */
static PlumStatus runtime_failure(PlumState *S, PlumStatus status) {
    const PlumVMError *e = plum_vm_error(S->vm);
    if (!e->set) {
        return fail(S, status, "the program failed");
    }
    clear_error(S);
    S->status = status;
    snprintf(S->code, sizeof S->code, "%s", e->kind);
    S->message = plum_strdup(e->message != NULL ? e->message : "");
    S->file = plum_strdup(e->path != NULL ? e->path : "");
    S->line = (int)e->line;
    S->text = plum_strdup(e->trace != NULL ? e->trace : "");
    return status;
}

/* What a run or call that ended with `code` means. */
static PlumStatus after_run(PlumState *S, int code) {
    if (plum_vm_exited(S->vm)) {
        S->finished = true;
        const PlumVMError *e = plum_vm_error(S->vm);
        if (e->set && e->limit) {
            return runtime_failure(S, PLUM_ERR_LIMIT);
        }
        S->exit_code = code;
        PlumStatus status = fail(S, PLUM_EXITED, "the program called exit(%d)", code);
        S->code[0] = '\0';
        return status;
    }
    return code == 0 ? PLUM_OK : runtime_failure(S, PLUM_ERR_RUNTIME);
}

static int by_offset(const void *a, const void *b) {
    const PlumDiag *x = *(const PlumDiag *const *)a;
    const PlumDiag *y = *(const PlumDiag *const *)b;
    return x->span.offset < y->span.offset ? -1 : x->span.offset > y->span.offset ? 1 : 0;
}

/* The errors of the modules a run brought: the first is the error, all of
 * them its text. */
static PlumStatus compile_failure(PlumState *S, PlumModule *const *mods, size_t count) {
    clear_error(S);
    S->status = PLUM_ERR_COMPILE;
    PLUM_ARRAY(char) text = {0};
    for (size_t m = 0; m < count; m++) {
        const PlumDiagList *list = &mods[m]->diags;
        size_t n = list->items.len;
        const PlumDiag **errors = plum_alloc_zeroed(n + 1, sizeof *errors);
        size_t found = 0;
        for (size_t i = 0; i < n; i++) {
            if (list->items.items[i].severity == PLUM_ERROR) {
                errors[found++] = &list->items.items[i];
            }
        }
        qsort(errors, found, sizeof *errors, by_offset);
        for (size_t i = 0; i < found; i++) {
            const PlumDiag *d = errors[i];
            if (S->message == NULL) {
                snprintf(S->code, sizeof S->code, "%s", d->code);
                S->message = plum_strdup(d->message);
                S->file = plum_strdup(mods[m]->path);
                S->line = (int)d->span.line;
                S->column = (int)d->span.column;
            }
            char *line = format("%s:%u:%u: error[%s]: %s\n", mods[m]->path, (unsigned)d->span.line,
                                (unsigned)d->span.column, d->code, d->message);
            for (const char *c = line; *c != '\0'; c++) {
                plum_array_push(&text, *c);
            }
            plum_free(line);
        }
        plum_free(errors);
    }
    if (S->message == NULL) {
        S->message = plum_strdup("the program has errors");
        snprintf(S->code, sizeof S->code, "%s", "Error");
    }
    plum_array_push(&text, '\0');
    S->text = plum_strdup(text.items);
    plum_array_free(&text);
    return PLUM_ERR_COMPILE;
}

/* Can a run or call start now? */
static PlumStatus ready(PlumState *S) {
    if (S->busy) {
        return fail(S, PLUM_ERR_USAGE,
                    "a run or call is under way: a host function can't start another");
    }
    if (S->finished) {
        return fail(S, PLUM_ERR_USAGE,
                    "the program has ended (it exited or went past a limit); make a new state");
    }
    clear_error(S);
    return PLUM_OK;
}

/* ------------------------------------------------------------------ */
/* Types                                                               */
/* ------------------------------------------------------------------ */

static Ty *ty_new(TyKind kind, Ty *a, Ty *b) {
    Ty *t = plum_alloc_zeroed(1, sizeof *t);
    t->kind = kind;
    t->a = a;
    t->b = b;
    return t;
}

static void ty_free(Ty *t) {
    if (t != NULL) {
        ty_free(t->a);
        ty_free(t->b);
        plum_free(t);
    }
}

static bool key_kind(TyKind k) {
    return k == TY_INT || k == TY_STR || k == TY_BOOL;
}

/* A checker type as one C can pass, or NULL for one it can't (a tree, a
 * function, a set, ...). */
static Ty *ty_from(const PlumTy *t, int depth) {
    if (t == NULL || depth > MAX_DEPTH) {
        return NULL;
    }
    switch (t->kind) {
    case PLUM_TY_NONE:
        return ty_new(TY_NONE, NULL, NULL);
    case PLUM_TY_BOOL:
        return ty_new(TY_BOOL, NULL, NULL);
    case PLUM_TY_INT:
        return ty_new(TY_INT, NULL, NULL);
    case PLUM_TY_FLOAT:
        return ty_new(TY_FLOAT, NULL, NULL);
    case PLUM_TY_STR:
        return ty_new(TY_STR, NULL, NULL);
    case PLUM_TY_JSON:
        return ty_new(TY_JSON, NULL, NULL);
    case PLUM_TY_LIST:
    case PLUM_TY_OPTIONAL: {
        Ty *a = ty_from(t->as.elem, depth + 1);
        return a == NULL ? NULL : ty_new(t->kind == PLUM_TY_LIST ? TY_LIST : TY_OPTIONAL, a, NULL);
    }
    case PLUM_TY_MAP: {
        Ty *k = ty_from(t->as.map.key, depth + 1);
        Ty *v = k != NULL && key_kind(k->kind) ? ty_from(t->as.map.value, depth + 1) : NULL;
        if (v == NULL) {
            ty_free(k);
            return NULL;
        }
        return ty_new(TY_MAP, k, v);
    }
    default:
        return NULL;
    }
}

typedef PLUM_ARRAY(char) Text;

static void put(Text *t, const char *s) {
    while (*s != '\0') {
        plum_array_push(t, *s++);
    }
}

/* A type as Plumlang writes it. */
static void ty_write(Text *out, const Ty *t) {
    static const char *const names[] = {"none", "bool", "int", "float", "str", "Json"};
    switch (t->kind) {
    case TY_LIST:
        put(out, "list[");
        ty_write(out, t->a);
        put(out, "]");
        break;
    case TY_MAP:
        put(out, "map[");
        ty_write(out, t->a);
        put(out, ", ");
        ty_write(out, t->b);
        put(out, "]");
        break;
    case TY_OPTIONAL:
        ty_write(out, t->a);
        put(out, "?");
        break;
    default:
        put(out, names[t->kind]);
        break;
    }
}

/* What a value is, for messages. */
static const char *value_text(PlumValue v) {
    switch (plum_value_type(v)) {
    case PLUM_VAL_NONE:
        return "none";
    case PLUM_VAL_BOOL:
        return "a bool";
    case PLUM_VAL_INT:
        return "an int";
    case PLUM_VAL_FLOAT:
        return "a float";
    default:
        break;
    }
    switch (plum_as_obj(v)->type) {
    case PLUM_OBJ_STRING:
        return "a str";
    case PLUM_OBJ_LIST:
        return "a list";
    case PLUM_OBJ_MAP:
        return plum_as_table(v)->is_set ? "a set" : "a map";
    case PLUM_OBJ_JSON_NULL:
        return "a JSON null";
    default:
        return "a value C can't pass";
    }
}

/* Why a value didn't fit: written once, at the innermost place. */
typedef struct Why {
    char text[256];
} Why;

static bool mismatch(Why *why, const Ty *t, PlumValue v) {
    Text want = {0};
    ty_write(&want, t);
    plum_array_push(&want, '\0');
    snprintf(why->text, sizeof why->text, "expected %s, got %s", want.items, value_text(v));
    plum_array_free(&want);
    return false;
}

static bool is_table(PlumValue v) {
    return plum_is_obj(v, PLUM_OBJ_MAP) && !plum_as_table(v)->is_set &&
           !plum_as_table(v)->is_counter;
}

static bool conform(const Ty *t, PlumValue v, PlumValue *out, Why *why, int depth);

/* A value as a Json: none becomes a JSON null; anything JSON can't hold
 * doesn't fit. */
static bool conform_json(PlumValue v, PlumValue *out, Why *why, int depth) {
    static const Ty json = {TY_JSON, NULL, NULL};
    if (depth > MAX_DEPTH) {
        snprintf(why->text, sizeof why->text, "a value nested more than %d deep", MAX_DEPTH);
        return false;
    }
    if (plum_is_none(v)) {
        *out = plum_json_null();
        return true;
    }
    if (plum_is_bool(v) || plum_is_int(v) || plum_is_float(v) || plum_is_obj(v, PLUM_OBJ_STRING) ||
        plum_is_json_null(v)) {
        *out = plum_retain(v);
        return true;
    }
    if (plum_is_obj(v, PLUM_OBJ_LIST)) {
        const PlumList *from = plum_as_list(v);
        PlumList *to = plum_list_new(from->len);
        for (size_t i = 0; i < from->len; i++) {
            PlumValue item;
            if (!conform_json(from->items[i], &item, why, depth + 1)) {
                plum_release(plum_obj(&to->obj));
                return false;
            }
            plum_list_push(to, item);
        }
        *out = plum_obj(&to->obj);
        return true;
    }
    if (is_table(v)) {
        const PlumTable *from = plum_as_table(v);
        PlumTable *to = plum_table_new(false, from->seed);
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(from, &pos)) != NULL) {
            PlumValue value;
            if (!plum_is_obj(e->key, PLUM_OBJ_STRING)) {
                plum_release(plum_obj(&to->obj));
                snprintf(why->text, sizeof why->text, "a Json map's keys are str, not %s",
                         value_text(e->key));
                return false;
            }
            if (!conform_json(e->value, &value, why, depth + 1)) {
                plum_release(plum_obj(&to->obj));
                return false;
            }
            plum_table_put(to, plum_retain(e->key), value);
        }
        *out = plum_obj(&to->obj);
        return true;
    }
    return mismatch(why, &json, v);
}

/*
 * `v` checked against `t`, as a new reference in *out: the same value, or
 * a copy with ints made floats where `t` has a float and nones made JSON
 * nulls in a Json. False, with the reason in `why`, if it doesn't fit.
 */
static bool conform(const Ty *t, PlumValue v, PlumValue *out, Why *why, int depth) {
    if (depth > MAX_DEPTH) {
        snprintf(why->text, sizeof why->text, "a value nested more than %d deep", MAX_DEPTH);
        return false;
    }
    switch (t->kind) {
    case TY_NONE:
        if (!plum_is_none(v)) {
            return mismatch(why, t, v);
        }
        *out = plum_none();
        return true;
    case TY_BOOL:
    case TY_INT:
    case TY_STR: {
        bool fits = t->kind == TY_BOOL  ? plum_is_bool(v)
                    : t->kind == TY_INT ? plum_is_int(v)
                                        : plum_is_obj(v, PLUM_OBJ_STRING);
        if (!fits) {
            return mismatch(why, t, v);
        }
        *out = plum_retain(v);
        return true;
    }
    case TY_FLOAT:
        if (plum_is_int(v)) {
            *out = plum_float((double)plum_as_int(v));
            return true;
        }
        if (!plum_is_float(v)) {
            return mismatch(why, t, v);
        }
        *out = v;
        return true;
    case TY_OPTIONAL:
        if (plum_is_none(v)) {
            *out = plum_none();
            return true;
        }
        return conform(t->a, v, out, why, depth + 1);
    case TY_JSON:
        return conform_json(v, out, why, depth);
    case TY_LIST: {
        if (!plum_is_obj(v, PLUM_OBJ_LIST)) {
            return mismatch(why, t, v);
        }
        const PlumList *from = plum_as_list(v);
        PlumList *to = plum_list_new(from->len);
        for (size_t i = 0; i < from->len; i++) {
            PlumValue item;
            if (!conform(t->a, from->items[i], &item, why, depth + 1)) {
                plum_release(plum_obj(&to->obj));
                return false;
            }
            plum_list_push(to, item);
        }
        *out = plum_obj(&to->obj);
        return true;
    }
    case TY_MAP: {
        if (!is_table(v)) {
            return mismatch(why, t, v);
        }
        const PlumTable *from = plum_as_table(v);
        PlumTable *to = plum_table_new(false, from->seed);
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(from, &pos)) != NULL) {
            PlumValue key, value;
            if (!conform(t->a, e->key, &key, why, depth + 1)) {
                plum_release(plum_obj(&to->obj));
                return false;
            }
            if (!conform(t->b, e->value, &value, why, depth + 1)) {
                plum_release(key);
                plum_release(plum_obj(&to->obj));
                return false;
            }
            plum_table_put(to, key, value);
        }
        *out = plum_obj(&to->obj);
        return true;
    }
    }
    return mismatch(why, t, v);
}

/* ------------------------------------------------------------------ */
/* Host function signatures                                            */
/* ------------------------------------------------------------------ */

typedef struct Sig {
    const char *p;
    char error[160];
} Sig;

static void sig_space(Sig *s) {
    while (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r') {
        s->p++;
    }
}

static bool is_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_alnum(char c) {
    return is_alpha(c) || (c >= '0' && c <= '9');
}

/* A word (letters, digits, _) at s->p, or 0. */
static size_t sig_word(Sig *s) {
    sig_space(s);
    size_t n = 0;
    if (is_alpha(s->p[0])) {
        while (is_alnum(s->p[n])) {
            n++;
        }
    }
    return n;
}

static bool sig_punct(Sig *s, char c) {
    sig_space(s);
    if (*s->p == c) {
        s->p++;
        return true;
    }
    return false;
}

static bool sig_fail(Sig *s, const char *what) {
    if (s->error[0] == '\0') {
        snprintf(s->error, sizeof s->error, "%s", what);
    }
    return false;
}

static Ty *sig_type(Sig *s, int depth) {
    if (depth > 16) {
        sig_fail(s, "a type nested too deeply");
        return NULL;
    }
    size_t n = sig_word(s);
    static const struct {
        const char *name;
        TyKind kind;
    } simple[] = {{"none", TY_NONE},   {"bool", TY_BOOL}, {"int", TY_INT},
                  {"float", TY_FLOAT}, {"str", TY_STR},   {"Json", TY_JSON}};
    Ty *t = NULL;
    for (size_t i = 0; i < sizeof simple / sizeof simple[0] && t == NULL; i++) {
        if (n == strlen(simple[i].name) && strncmp(s->p, simple[i].name, n) == 0) {
            t = ty_new(simple[i].kind, NULL, NULL);
        }
    }
    if (t != NULL) {
        s->p += n;
    } else if (n == 4 && strncmp(s->p, "list", 4) == 0) {
        s->p += n;
        if (!sig_punct(s, '[')) {
            sig_fail(s, "expected '[' after list");
            return NULL;
        }
        Ty *a = sig_type(s, depth + 1);
        if (a == NULL || !sig_punct(s, ']')) {
            ty_free(a);
            sig_fail(s, "expected ']' after list[T");
            return NULL;
        }
        t = ty_new(TY_LIST, a, NULL);
    } else if (n == 3 && strncmp(s->p, "map", 3) == 0) {
        s->p += n;
        if (!sig_punct(s, '[')) {
            sig_fail(s, "expected '[' after map");
            return NULL;
        }
        Ty *k = sig_type(s, depth + 1);
        Ty *v = k != NULL && sig_punct(s, ',') ? sig_type(s, depth + 1) : NULL;
        if (v == NULL || !sig_punct(s, ']')) {
            ty_free(k);
            ty_free(v);
            sig_fail(s, "expected map[K, V]");
            return NULL;
        }
        if (!key_kind(k->kind)) {
            ty_free(k);
            ty_free(v);
            sig_fail(s, "a map's keys are int, str or bool");
            return NULL;
        }
        t = ty_new(TY_MAP, k, v);
    } else {
        sig_fail(s, "expected a type: int, float, str, bool, none, Json, list[T] or map[K, V]");
        return NULL;
    }
    if (sig_punct(s, '?')) {
        if (t->kind == TY_NONE) {
            ty_free(t);
            sig_fail(s, "none? is just none");
            return NULL;
        }
        t = ty_new(TY_OPTIONAL, t, NULL);
        if (sig_punct(s, '?')) {
            ty_free(t);
            sig_fail(s, "T?? is just T?");
            return NULL;
        }
    }
    return t;
}

/* Read `text`; on success, `out` gets the signature written out again,
 * the way the checker reads it, and *result its result type. */
static bool parse_signature(const char *text, Text *out, Ty **result, char *error, size_t size) {
    Sig s = {text, ""};
    Ty *r = NULL;
    const char *names[MAX_PARAMS];
    size_t lens[MAX_PARAMS];
    size_t count = 0;
    bool ok = sig_punct(&s, '(') || sig_fail(&s, "a signature starts with '('");
    put(out, "(");
    if (ok && !sig_punct(&s, ')')) {
        do {
            size_t n = sig_word(&s);
            if (n == 0) {
                ok = sig_fail(&s, "expected a parameter's name");
                break;
            }
            if (count == MAX_PARAMS) {
                ok = sig_fail(&s, "more than 32 parameters");
                break;
            }
            for (size_t i = 0; i < count; i++) {
                if (lens[i] == n && strncmp(names[i], s.p, n) == 0) {
                    ok = sig_fail(&s, "two parameters with the same name");
                }
            }
            if (n == 4 && strncmp(s.p, "self", 4) == 0) {
                ok = sig_fail(&s, "a parameter can't be called self");
            }
            if (!ok) {
                break;
            }
            names[count] = s.p;
            lens[count++] = n;
            if (count > 1) {
                put(out, ", ");
            }
            for (size_t i = 0; i < n; i++) {
                plum_array_push(out, s.p[i]);
            }
            s.p += n;
            if (!sig_punct(&s, ':')) {
                ok = sig_fail(&s, "expected ':' and a type after a parameter's name");
                break;
            }
            put(out, ": ");
            Ty *t = sig_type(&s, 0);
            if (t == NULL) {
                ok = false;
                break;
            }
            ty_write(out, t);
            ty_free(t);
        } while (sig_punct(&s, ','));
        ok = ok && (sig_punct(&s, ')') || sig_fail(&s, "expected ',' or ')'"));
    }
    put(out, ")");
    if (ok) {
        sig_space(&s);
        if (s.p[0] == '-' && s.p[1] == '>') {
            s.p += 2;
            r = sig_type(&s, 0);
            ok = r != NULL;
        } else {
            r = ty_new(TY_NONE, NULL, NULL);
        }
    }
    if (ok) {
        sig_space(&s);
        ok = *s.p == '\0' || sig_fail(&s, "unexpected text after the signature");
    }
    if (ok) {
        put(out, " -> ");
        ty_write(out, r);
        plum_array_push(out, '\0');
        *result = r;
        return true;
    }
    ty_free(r);
    snprintf(error, size, "%s", s.error[0] != '\0' ? s.error : "not a signature");
    return false;
}

/* ------------------------------------------------------------------ */
/* States                                                              */
/* ------------------------------------------------------------------ */

int plum_api_version(void) {
    return PLUM_API_VERSION;
}

const char *plum_version_text(void) {
    return PLUM_VERSION;
}

PlumState *plum_state_new(void) {
    PlumState *S = plum_alloc_zeroed(1, sizeof *S);
    plum_modules_init(&S->modules);
    plum_repl_scope_init(&S->scope);
    S->compiler = plum_repl_compiler_new(&S->modules.names);
    S->options.keep_errors = true;
    S->host.name = "host";
    S->host.doc = "the functions of the program Plumlang is embedded in";
    S->scope.host = &S->host;
    S->vm = plum_vm_new(&S->options, stdout, stderr);
    plum_vm_set_host(S->vm, &S->host, S);
    plum_vm_whole_runs(S->vm);
    return S;
}

void plum_state_free(PlumState *S) {
    if (S == NULL) {
        return;
    }
    /* The VM first: the values in its globals point at trees and methods
     * the compiler holds. */
    plum_vm_free(S->vm);
    plum_repl_compiler_free(S->compiler);
    plum_repl_scope_free(&S->scope);
    plum_modules_free(&S->modules);
    for (size_t i = 0; i < S->host_count; i++) {
        plum_free(S->hosted[i].name);
        plum_free(S->hosted[i].signature);
        ty_free(S->hosted[i].result);
    }
    plum_free(S->hosted);
    plum_free(S->natives);
    plum_free(S->thrown);
    clear_error(S);
    plum_free(S);
}

PlumStatus plum_set_output(PlumState *S, FILE *out, FILE *err) {
    if (S == NULL) {
        return PLUM_ERR_USAGE;
    }
    if (S->busy) {
        return fail(S, PLUM_ERR_USAGE, "the output can't change while a run is under way");
    }
    plum_vm_set_output(S->vm, out != NULL ? out : stdout, err != NULL ? err : stderr);
    return PLUM_OK;
}

PlumStatus plum_set_limits(PlumState *S, uint64_t max_steps, int64_t max_memory) {
    if (S == NULL) {
        return PLUM_ERR_USAGE;
    }
    if (S->busy) {
        return fail(S, PLUM_ERR_USAGE, "the limits can't change while a run is under way");
    }
    if (max_memory < 0) {
        return fail(S, PLUM_ERR_USAGE, "max_memory is 0 (no limit) or more, not %lld",
                    (long long)max_memory);
    }
    S->options.max_steps = max_steps;
    S->options.max_memory = max_memory;
    return PLUM_OK;
}

PlumStatus plum_set_sandbox(PlumState *S, bool on) {
    if (S == NULL) {
        return PLUM_ERR_USAGE;
    }
    if (S->busy) {
        return fail(S, PLUM_ERR_USAGE, "the sandbox can't change while a run is under way");
    }
    S->options.sandbox = on;
    return PLUM_OK;
}

int plum_exit_code(const PlumState *S) {
    return S != NULL ? S->exit_code : 0;
}

bool plum_finished(const PlumState *S) {
    return S != NULL && S->finished;
}

/* ------------------------------------------------------------------ */
/* Running                                                             */
/* ------------------------------------------------------------------ */

/* Check what a run brought: the new imports, then the run itself, which
 * sees the names of the runs before it (as the REPL checks an entry). */
static bool check_run(PlumState *S, PlumModule *entry, PlumModule **added, size_t count,
                      PlumReplScope *names) {
    for (size_t i = 0; i < count; i++) {
        if (added[i]->diags.errors > 0) {
            return false; /* it doesn't lex or parse */
        }
    }
    for (size_t i = 0; i < count; i++) {
        PlumModule *m = added[i];
        if (m == entry) {
            plum_resolve_entry(&m->program, &S->modules.arena, &S->modules.names, &m->diags,
                               &S->scope, names);
        } else {
            plum_resolve_hosted(&m->program, &S->modules.arena, &S->modules.names, &m->diags,
                                &m->exports, &S->host);
        }
        if (m->diags.errors == 0 && m == entry) {
            plum_typecheck_entry(&m->program, &S->modules.arena, &S->modules.names, &m->diags);
        } else if (m->diags.errors == 0) {
            plum_typecheck(&m->program, &S->modules.arena, &S->modules.names, &m->diags);
        }
        if (m->diags.errors == 0) {
            plum_check_flow(&m->program, &m->diags);
        }
        if (m->diags.errors > 0) {
            return false;
        }
    }
    return true;
}

/* Run `text` (malloc'd; it moves here) as the module `path`. */
static PlumStatus run_text(PlumState *S, const char *path, char *text, size_t len) {
    PlumModule **added = NULL;
    size_t count = 0;
    PlumModule *entry = plum_modules_add(&S->modules, path, text, len, &added, &count);
    PlumReplScope names;
    plum_repl_scope_init(&names);
    PlumStatus status = PLUM_OK;
    PlumCompiled compiled;
    memset(&compiled, 0, sizeof compiled);
    if (!check_run(S, entry, added, count, &names)) {
        status = compile_failure(S, added, count);
    } else {
        PlumCompileModule *list = plum_alloc_zeroed(count, sizeof *list);
        for (size_t i = 0; i < count; i++) {
            list[i].program = &added[i]->program;
            list[i].diags = &added[i]->diags;
            /* The entry's path too (plum and the REPL leave it NULL, for
             * the program's own file): its functions outlive the run, and
             * their errors must name their own file, not a later run's. */
            list[i].path = added[i]->path;
        }
        bool ok = plum_repl_compile(S->compiler, list, count, false, &compiled);
        plum_free(list);
        if (!ok) {
            status = compile_failure(S, added, count);
        }
    }
    if (status == PLUM_OK) {
        S->compiled = compiled;
        S->busy = true;
        int code = plum_vm_run_entry(S->vm, &S->compiled, &entry->source);
        S->busy = false;
        plum_release(plum_obj(&S->compiled.main->obj));
        S->compiled.main = NULL;
        status = after_run(S, code);
    }
    if (status == PLUM_OK) {
        plum_repl_scope_merge(&S->scope, &names);
    } else {
        /* a run that fails leaves nothing declared */
        plum_modules_forget(&S->modules, added, count);
    }
    plum_repl_scope_free(&names);
    plum_free(added);
    return status;
}

PlumStatus plum_run_string(PlumState *S, const char *name, const char *source, size_t len) {
    if (S == NULL) {
        return PLUM_ERR_USAGE;
    }
    PlumStatus status = ready(S);
    if (status != PLUM_OK) {
        return status;
    }
    if (source == NULL && len > 0) {
        return fail(S, PLUM_ERR_USAGE, "plum_run_string: source is NULL");
    }
    if (name == NULL) {
        name = "main.plum";
    }
    if (name[0] == '\0' || name[0] == '<') {
        /* "<...>" marks the modules built into plum (src/module/loader.h) */
        return fail(S, PLUM_ERR_USAGE, "plum_run_string: a name can't be empty or start with '<'");
    }
    /* The loader frees the text with free(). */
    char *text = malloc(len + 1);
    if (text == NULL) {
        plum_fatal("out of memory");
    }
    if (len > 0) {
        memcpy(text, source, len);
    }
    text[len] = '\0';
    return run_text(S, name, text, len);
}

PlumStatus plum_run_file(PlumState *S, const char *path) {
    if (S == NULL) {
        return PLUM_ERR_USAGE;
    }
    PlumStatus status = ready(S);
    if (status != PLUM_OK) {
        return status;
    }
    if (path == NULL || path[0] == '\0' || path[0] == '<') {
        return fail(S, PLUM_ERR_USAGE, "plum_run_file: no file named");
    }
    size_t len = 0;
    int err = 0;
    char *text = plum_read_file(path, &len, &err);
    if (text == NULL) {
        status = fail(S, PLUM_ERR_IO, "cannot read '%s': %s", path, strerror(err));
        plum_free(S->file);
        S->file = plum_strdup(path);
        return status;
    }
    return run_text(S, path, text, len);
}

PlumStatus plum_call(PlumState *S, const char *name, PlumRef *const *args, size_t argc,
                     PlumRef **result) {
    if (result != NULL) {
        *result = NULL;
    }
    if (S == NULL) {
        return PLUM_ERR_USAGE;
    }
    PlumStatus status = ready(S);
    if (status != PLUM_OK) {
        return status;
    }
    if (name == NULL || (argc > 0 && args == NULL)) {
        return fail(S, PLUM_ERR_USAGE, "plum_call: no function named, or no arguments given");
    }
    void *found = NULL;
    const PlumSymbol *sym = plum_map_get(&S->scope.names, name, strlen(name), &found)
                                ? (const PlumSymbol *)found
                                : NULL;
    const PlumTy *fty = sym != NULL ? sym->ty : NULL;
    PlumValue fn;
    if (fty == NULL || fty->kind != PLUM_TY_FUNC || !sym->global || !sym->has_slot ||
        !plum_vm_global(S->vm, sym->slot, &fn) || !plum_is_callable(fn)) {
        return fail(S, PLUM_ERR_NOT_FOUND, "there is no function '%s'", name);
    }
    size_t want = fty->as.func.param_count;
    if (argc != want) {
        return fail(S, PLUM_ERR_TYPE, "%s() takes %zu argument%s, not %zu", name, want,
                    want == 1 ? "" : "s", argc);
    }
    PlumValue local[8];
    PlumValue *values = argc <= 8 ? local : plum_alloc_zeroed(argc, sizeof(PlumValue));
    size_t made = 0;
    for (; made < argc && status == PLUM_OK; made++) {
        const PlumTyParam *p = &fty->as.func.params[made];
        Ty *t = ty_from(p->ty, 0);
        Why why;
        if (t == NULL) {
            char buf[128];
            status =
                fail(S, PLUM_ERR_TYPE, "%s(): parameter '%s' is a %s, which C can't pass", name,
                     p->name != NULL ? p->name : "?", plum_ty_text(p->ty, buf, sizeof buf));
        } else if (args[made] == NULL) {
            status = fail(S, PLUM_ERR_TYPE, "%s(): argument %zu is NULL", name, made + 1);
        } else if (!conform(t, args[made]->v, &values[made], &why, 0)) {
            status = fail(S, PLUM_ERR_TYPE, "%s(): argument %zu ('%s'): %s", name, made + 1,
                          p->name != NULL ? p->name : "?", why.text);
        }
        ty_free(t);
        if (status != PLUM_OK) {
            break;
        }
    }
    if (status == PLUM_OK) {
        PlumValue out = plum_none();
        S->busy = true;
        int code = plum_vm_call(S->vm, fn, values, (int)argc, &out);
        S->busy = false;
        status = after_run(S, code);
        if (status == PLUM_OK && result != NULL) {
            *result = plum_alloc(sizeof **result);
            (*result)->v = out;
        } else {
            plum_release(out);
        }
    }
    for (size_t i = 0; i < made; i++) {
        plum_release(values[i]);
    }
    if (values != local) {
        plum_free(values);
    }
    return status;
}

/* ------------------------------------------------------------------ */
/* Host functions                                                      */
/* ------------------------------------------------------------------ */

/* What every host function's CALL_NATIVE calls: the C function behind it. */
static bool call_host(PlumNative *n, const PlumValue *args, int argc, PlumValue *result) {
    size_t index = 0;
    PlumState *S = plum_native_host(n, &index);
    const HostFunction *h = &S->hosted[index];
    /* Each box holds a reference of its own, so a host function that
     * changes an argument anyway (casting away its const) changes a copy,
     * never the program's value under the program's feet. */
    PlumRef boxes[MAX_PARAMS];
    const PlumRef *lent[MAX_PARAMS];
    size_t count = argc > 0 && argc <= MAX_PARAMS ? (size_t)argc : 0;
    for (size_t i = 0; i < count; i++) {
        boxes[i].v = plum_retain(args[i]);
        lent[i] = &boxes[i];
    }
    PlumRef *out = NULL;
    plum_free(S->thrown);
    S->thrown = NULL;
    PlumStatus status = h->fn(S, lent, count, &out, h->userdata);
    /* The result may be one of the arguments (`*result = args[0]`): its
     * box isn't the host function's to give, so its value is taken with
     * a reference of its own and the box stays. */
    bool out_lent = false;
    for (size_t i = 0; i < count && out != NULL; i++) {
        out_lent = out_lent || out == &boxes[i];
    }
    PlumValue v = plum_none();
    if (out != NULL && out_lent) {
        v = plum_retain(out->v);
    } else if (out != NULL) {
        v = out->v;
        plum_free(out);
    }
    for (size_t i = 0; i < count; i++) {
        plum_release(boxes[i].v);
    }
    if (status != PLUM_OK) {
        plum_release(v);
        char *message = S->thrown;
        S->thrown = NULL;
        bool ok = plum_native_throw(n, PLUM_ERROR_ERROR, "%s",
                                    message != NULL ? message : "the host function failed");
        plum_free(message);
        return ok;
    }
    Why why;
    bool ok = conform(h->result, v, result, &why, 0);
    plum_release(v);
    if (!ok) {
        return plum_native_throw(n, PLUM_ERROR_ERROR,
                                 "host.%s returned a value that doesn't fit: %s", h->name,
                                 why.text);
    }
    return true;
}

PlumStatus plum_register(PlumState *S, const char *name, const char *signature, PlumHostFn fn,
                         void *userdata) {
    if (S == NULL) {
        return PLUM_ERR_USAGE;
    }
    if (S->busy) {
        return fail(S, PLUM_ERR_USAGE, "plum_register: a run is under way");
    }
    if (name == NULL || signature == NULL || fn == NULL) {
        return fail(S, PLUM_ERR_USAGE, "plum_register: name, signature and function are needed");
    }
    bool word = is_alpha(name[0]);
    for (const char *c = name; *c != '\0' && word; c++) {
        word = is_alnum(*c);
    }
    if (!word) {
        return fail(S, PLUM_ERR_USAGE,
                    "plum_register: '%s' isn't a name (letters, digits and _, not first a digit)",
                    name);
    }
    for (size_t i = 0; i < S->host_count; i++) {
        if (strcmp(S->hosted[i].name, name) == 0) {
            return fail(S, PLUM_ERR_USAGE, "plum_register: host.%s is already registered", name);
        }
    }
    if (S->host_count == MAX_HOST_FUNCTIONS) {
        return fail(S, PLUM_ERR_USAGE, "plum_register: more than %d host functions",
                    MAX_HOST_FUNCTIONS);
    }
    Text written = {0};
    Ty *result = NULL;
    char error[160];
    if (!parse_signature(signature, &written, &result, error, sizeof error)) {
        plum_array_free(&written);
        return fail(S, PLUM_ERR_USAGE, "plum_register: host.%s: '%s': %s", name, signature, error);
    }
    size_t n = S->host_count + 1;
    S->hosted = plum_realloc_array(S->hosted, n, sizeof *S->hosted);
    S->natives = plum_realloc_array(S->natives, n, sizeof *S->natives);
    HostFunction *h = &S->hosted[S->host_count];
    h->name = plum_strdup(name);
    h->signature = plum_strdup(written.items);
    h->result = result;
    h->fn = fn;
    h->userdata = userdata;
    plum_array_free(&written);
    /* The checker and the VM see host.functions; their strings are h's. */
    for (size_t i = 0; i < n; i++) {
        S->natives[i].name = S->hosted[i].name;
        S->natives[i].signature = S->hosted[i].signature;
        S->natives[i].fn = call_host;
        S->natives[i].doc = "";
    }
    S->host.functions = S->natives;
    S->host.function_count = n;
    S->host_count = n;
    return PLUM_OK;
}

PlumStatus plum_throw(PlumState *S, const char *message) {
    if (S == NULL) {
        return PLUM_ERR_USAGE;
    }
    plum_free(S->thrown);
    S->thrown = plum_strdup(message != NULL ? message : "");
    return PLUM_ERR_RUNTIME;
}

/* ------------------------------------------------------------------ */
/* Errors, read                                                        */
/* ------------------------------------------------------------------ */

const char *plum_error_code(const PlumState *S) {
    return S != NULL ? S->code : "";
}

const char *plum_error_message(const PlumState *S) {
    return S != NULL && S->message != NULL ? S->message : "";
}

const char *plum_error_file(const PlumState *S) {
    return S != NULL && S->file != NULL ? S->file : "";
}

int plum_error_line(const PlumState *S) {
    return S != NULL ? S->line : 0;
}

int plum_error_column(const PlumState *S) {
    return S != NULL ? S->column : 0;
}

const char *plum_error_text(const PlumState *S) {
    return S != NULL && S->text != NULL ? S->text : "";
}

/* ------------------------------------------------------------------ */
/* Values                                                              */
/* ------------------------------------------------------------------ */

static PlumRef *ref_of(PlumValue v) {
    PlumRef *r = plum_alloc(sizeof *r);
    r->v = v;
    return r;
}

PlumRef *plum_ref_none(PlumState *S) {
    return S != NULL ? ref_of(plum_none()) : NULL;
}

PlumRef *plum_ref_bool(PlumState *S, bool b) {
    return S != NULL ? ref_of(plum_bool(b)) : NULL;
}

PlumRef *plum_ref_int(PlumState *S, int64_t i) {
    return S != NULL ? ref_of(plum_int(i)) : NULL;
}

PlumRef *plum_ref_float(PlumState *S, double f) {
    return S != NULL ? ref_of(plum_float(f)) : NULL;
}

PlumRef *plum_ref_str(PlumState *S, const char *text, size_t len) {
    if (S == NULL || (text == NULL && len > 0) || len > PLUM_MAX_STRING ||
        (len > 0 && !plum_utf8_valid(text, len))) {
        return NULL;
    }
    return ref_of(plum_str_value(len > 0 ? text : "", len));
}

PlumRef *plum_ref_null(PlumState *S) {
    return S != NULL ? ref_of(plum_json_null()) : NULL;
}

PlumRef *plum_ref_list(PlumState *S) {
    return S != NULL ? ref_of(plum_obj(&plum_list_new(0)->obj)) : NULL;
}

PlumRef *plum_ref_map(PlumState *S) {
    if (S == NULL) {
        return NULL;
    }
    uint64_t seed[2];
    plum_random_key(seed);
    return ref_of(plum_obj(&plum_table_new(false, seed)->obj));
}

PlumRef *plum_ref_copy(const PlumRef *r) {
    return r != NULL ? ref_of(plum_retain(r->v)) : NULL;
}

void plum_ref_free(PlumRef *r) {
    if (r != NULL) {
        plum_release(r->v);
        plum_free(r);
    }
}

PlumKind plum_ref_kind(const PlumRef *r) {
    if (r == NULL) {
        return PLUM_KIND_OTHER;
    }
    switch (plum_value_type(r->v)) {
    case PLUM_VAL_NONE:
        return PLUM_KIND_NONE;
    case PLUM_VAL_BOOL:
        return PLUM_KIND_BOOL;
    case PLUM_VAL_INT:
        return PLUM_KIND_INT;
    case PLUM_VAL_FLOAT:
        return PLUM_KIND_FLOAT;
    default:
        break;
    }
    switch (plum_as_obj(r->v)->type) {
    case PLUM_OBJ_STRING:
        return PLUM_KIND_STR;
    case PLUM_OBJ_LIST:
        return PLUM_KIND_LIST;
    case PLUM_OBJ_MAP:
        return is_table(r->v) ? PLUM_KIND_MAP : PLUM_KIND_OTHER;
    case PLUM_OBJ_JSON_NULL:
        return PLUM_KIND_NULL;
    default:
        return PLUM_KIND_OTHER;
    }
}

bool plum_ref_as_bool(const PlumRef *r, bool *out) {
    if (r == NULL || out == NULL || !plum_is_bool(r->v)) {
        return false;
    }
    *out = plum_as_bool(r->v);
    return true;
}

bool plum_ref_as_int(const PlumRef *r, int64_t *out) {
    if (r == NULL || out == NULL || !plum_is_int(r->v)) {
        return false;
    }
    *out = plum_as_int(r->v);
    return true;
}

bool plum_ref_as_float(const PlumRef *r, double *out) {
    if (r == NULL || out == NULL || !(plum_is_float(r->v) || plum_is_int(r->v))) {
        return false;
    }
    *out = plum_is_int(r->v) ? (double)plum_as_int(r->v) : plum_as_float(r->v);
    return true;
}

const char *plum_ref_as_str(const PlumRef *r, size_t *len) {
    if (r == NULL || !plum_is_obj(r->v, PLUM_OBJ_STRING)) {
        return NULL;
    }
    const PlumString *s = plum_as_string(r->v);
    if (len != NULL) {
        *len = s->len;
    }
    return s->chars;
}

size_t plum_ref_len(const PlumRef *r) {
    if (r != NULL && plum_is_obj(r->v, PLUM_OBJ_LIST)) {
        return plum_as_list(r->v)->len;
    }
    if (r != NULL && is_table(r->v)) {
        return plum_as_table(r->v)->count;
    }
    return 0;
}

PlumRef *plum_ref_list_get(const PlumRef *list, size_t i) {
    if (list == NULL || !plum_is_obj(list->v, PLUM_OBJ_LIST) || i >= plum_as_list(list->v)->len) {
        return NULL;
    }
    return ref_of(plum_retain(plum_as_list(list->v)->items[i]));
}

bool plum_ref_list_push(PlumRef *list, const PlumRef *item) {
    if (list == NULL || item == NULL || !plum_is_obj(list->v, PLUM_OBJ_LIST) ||
        plum_as_list(list->v)->len >= PLUM_MAX_LIST) {
        return false;
    }
    /* The item's reference first: pushing a list into itself then copies
     * it (copy-on-write), so no list ever holds itself. */
    PlumValue v = plum_retain(item->v);
    plum_list_push(plum_list_unique(&list->v), v);
    return true;
}

static bool is_key(PlumValue v) {
    return plum_is_int(v) || plum_is_bool(v) || plum_is_obj(v, PLUM_OBJ_STRING);
}

PlumRef *plum_ref_map_get(const PlumRef *map, const PlumRef *key) {
    if (map == NULL || key == NULL || !is_table(map->v) || !is_key(key->v)) {
        return NULL;
    }
    const PlumValue *found = plum_table_find(plum_as_table(map->v), key->v);
    return found != NULL ? ref_of(plum_retain(*found)) : NULL;
}

bool plum_ref_map_set(PlumRef *map, const PlumRef *key, const PlumRef *value) {
    if (map == NULL || key == NULL || value == NULL || !is_table(map->v) || !is_key(key->v)) {
        return false;
    }
    /* References first, as in plum_ref_list_push. */
    PlumValue k = plum_retain(key->v);
    PlumValue v = plum_retain(value->v);
    plum_table_put(plum_table_unique(&map->v), k, v);
    return true;
}

PlumRef *plum_ref_map_keys(PlumState *S, const PlumRef *map) {
    if (S == NULL || map == NULL || !is_table(map->v)) {
        return NULL;
    }
    const PlumTable *t = plum_as_table(map->v);
    PlumList *keys = plum_list_new(t->count);
    int64_t pos = 0;
    const PlumTableEntry *e;
    while ((e = plum_table_next(t, &pos)) != NULL) {
        plum_list_push(keys, plum_retain(e->key));
    }
    return ref_of(plum_obj(&keys->obj));
}
