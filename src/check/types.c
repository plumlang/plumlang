/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "check/types.h"

#include "vm/methods.h"

#include <stdio.h>
#include <string.h>

PlumTy *plum_ty_new(PlumTypes *types, PlumTyKind kind) {
    PlumTy *t = plum_arena_alloc_zeroed(types->arena, sizeof *t);
    t->kind = kind;
    return t;
}

void plum_types_init(PlumTypes *types, PlumArena *arena) {
    types->arena = arena;
    types->error = plum_ty_new(types, PLUM_TY_ERROR);
    types->unknown = plum_ty_new(types, PLUM_TY_UNKNOWN);
    types->never = plum_ty_new(types, PLUM_TY_NEVER);
    types->none = plum_ty_new(types, PLUM_TY_NONE);
    types->boolean = plum_ty_new(types, PLUM_TY_BOOL);
    types->integer = plum_ty_new(types, PLUM_TY_INT);
    types->floating = plum_ty_new(types, PLUM_TY_FLOAT);
    types->str = plum_ty_new(types, PLUM_TY_STR);
    types->byte = plum_ty_new(types, PLUM_TY_BYTE);
    types->range = plum_ty_new(types, PLUM_TY_RANGE);
    types->json = plum_ty_new(types, PLUM_TY_JSON);
}

PlumTy *plum_ty_wrap(PlumTypes *types, PlumTyKind kind, PlumTy *elem) {
    if (kind == PLUM_TY_OPTIONAL && elem->kind == PLUM_TY_OPTIONAL) {
        return elem; /* T?? is T? */
    }
    PlumTy *t = plum_ty_new(types, kind);
    t->as.elem = elem;
    return t;
}

PlumTy *plum_ty_map(PlumTypes *types, PlumTy *key, PlumTy *value) {
    PlumTy *t = plum_ty_new(types, PLUM_TY_MAP);
    t->as.map.key = key;
    t->as.map.value = value;
    return t;
}

PlumTy *plum_ty_named(PlumTypes *types, PlumTyKind kind, PlumSymbol *decl) {
    PlumTy *t = plum_ty_new(types, kind);
    t->as.decl = decl;
    return t;
}

PlumTy *plum_ty_tuple(PlumTypes *types, PlumTy *const *items, size_t count) {
    PlumTy *t = plum_ty_new(types, PLUM_TY_TUPLE);
    t->as.tuple.items =
        plum_arena_alloc_zeroed(types->arena, (count ? count : 1) * sizeof(PlumTy *));
    for (size_t i = 0; i < count; i++) {
        t->as.tuple.items[i] = items[i];
    }
    t->as.tuple.count = count;
    return t;
}

bool plum_ty_is_loose(const PlumTy *t) {
    return t == NULL || t->kind == PLUM_TY_ERROR || t->kind == PLUM_TY_UNKNOWN ||
           t->kind == PLUM_TY_NEVER;
}

bool plum_ty_is_numeric(const PlumTy *t) {
    return t->kind == PLUM_TY_INT || t->kind == PLUM_TY_FLOAT || t->kind == PLUM_TY_BYTE;
}

/* The same tree, trait or kind: one declaration, or the same built-in
 * (Error, ValueError, ...), which each module resolves to a symbol of its
 * own (#291). */
static bool same_decl(const PlumSymbol *a, const PlumSymbol *b) {
    return a == b || (a != NULL && b != NULL && a->decl == NULL && b->decl == NULL &&
                      a->kind == b->kind && strcmp(a->name, b->name) == 0);
}

bool plum_ty_equal(const PlumTy *a, const PlumTy *b) {
    if (plum_ty_is_loose(a) || plum_ty_is_loose(b)) {
        return true;
    }
    if (a->kind != b->kind) {
        return false;
    }
    switch (a->kind) {
    case PLUM_TY_LIST:
    case PLUM_TY_SET:
    case PLUM_TY_OPTIONAL:
    case PLUM_TY_TASK:
    case PLUM_TY_CHANNEL:
    case PLUM_TY_DEQUE:
    case PLUM_TY_HEAP:
    case PLUM_TY_COUNTER:
        return plum_ty_equal(a->as.elem, b->as.elem);
    case PLUM_TY_MAP:
        return plum_ty_equal(a->as.map.key, b->as.map.key) &&
               plum_ty_equal(a->as.map.value, b->as.map.value);
    case PLUM_TY_FUNC:
        if (a->as.func.param_count != b->as.func.param_count ||
            !plum_ty_equal(a->as.func.result, b->as.func.result)) {
            return false;
        }
        for (size_t i = 0; i < a->as.func.param_count; i++) {
            if (!plum_ty_equal(a->as.func.params[i].ty, b->as.func.params[i].ty)) {
                return false;
            }
        }
        return true;
    case PLUM_TY_TREE:
    case PLUM_TY_TRAIT:
    case PLUM_TY_KIND:
        return same_decl(a->as.decl, b->as.decl);
    case PLUM_TY_HANDLE:
        return strcmp(a->as.handle, b->as.handle) == 0;
    case PLUM_TY_TUPLE:
        if (a->as.tuple.count != b->as.tuple.count) {
            return false;
        }
        for (size_t i = 0; i < a->as.tuple.count; i++) {
            if (!plum_ty_equal(a->as.tuple.items[i], b->as.tuple.items[i])) {
                return false;
            }
        }
        return true;
    default:
        return true;
    }
}

bool plum_ty_hashable(const PlumTy *t) {
    switch (t->kind) {
    case PLUM_TY_INT:
    case PLUM_TY_STR:
    case PLUM_TY_BOOL:
    case PLUM_TY_BYTE:
    case PLUM_TY_KIND:
        return true;
    case PLUM_TY_TUPLE:
        for (size_t i = 0; i < t->as.tuple.count; i++) {
            if (!plum_ty_is_loose(t->as.tuple.items[i]) &&
                !plum_ty_hashable(t->as.tuple.items[i])) {
                return false;
            }
        }
        return true;
    default:
        return plum_ty_is_loose(t);
    }
}

bool plum_ty_ordered(const PlumTy *t) {
    if (plum_ty_is_loose(t) || plum_ty_is_numeric(t) || t->kind == PLUM_TY_STR) {
        return true;
    }
    if (t->kind != PLUM_TY_TUPLE) {
        return false;
    }
    for (size_t i = 0; i < t->as.tuple.count; i++) {
        if (!plum_ty_ordered(t->as.tuple.items[i])) {
            return false;
        }
    }
    return true;
}

static void lineage_from(const PlumSymbol *decl, bool traits_only, PlumLineage *out, int depth) {
    for (size_t i = 0; i < out->len; i++) {
        if (out->items[i] == decl) {
            return; /* reached before, along another path */
        }
    }
    plum_array_push(out, decl);
    const PlumStmt *s = decl->decl;
    if (s == NULL || (s->kind != PLUM_STMT_TREE && s->kind != PLUM_STMT_TRAIT) || depth > 64) {
        return; /* a built-in error tree; or a hierarchy E0427/E0428 reports */
    }
    for (size_t i = 0; i < s->as.tree.super_count; i++) {
        const PlumType *super = s->as.tree.supers[i];
        const PlumSymbol *up = super->kind == PLUM_TYPE_NAME ? super->as.name.symbol : NULL;
        if (up != NULL &&
            (up->kind == PLUM_SYM_TRAIT || (!traits_only && up->kind == PLUM_SYM_TREE))) {
            lineage_from(up, traits_only, out, depth + 1);
        }
    }
}

void plum_lineage(const PlumSymbol *decl, bool traits_only, PlumLineage *out) {
    out->len = 0;
    lineage_from(decl, traits_only, out, 0);
}

bool plum_tree_extends(const PlumSymbol *decl, const PlumSymbol *ancestor) {
    if (same_decl(decl, ancestor)) {
        return true;
    }
    /* A built-in error tree extends Error, and so does whatever extends one. */
    bool builtin_error = strcmp(ancestor->name, "Error") == 0 && ancestor->decl == NULL;
    PlumLineage all = {0};
    plum_lineage(decl, false, &all);
    bool found = false;
    for (size_t i = 0; i < all.len && !found; i++) {
        found = same_decl(all.items[i], ancestor) || (builtin_error && all.items[i]->decl == NULL &&
                                                      all.items[i]->kind == PLUM_SYM_TREE);
    }
    plum_array_free(&all);
    return found;
}

/* Can a value of type `t` be JSON: plain data, all the way down? */
static bool json_able(const PlumTy *t) {
    switch (t->kind) {
    case PLUM_TY_ERROR:
    case PLUM_TY_UNKNOWN:
    case PLUM_TY_NEVER:
    case PLUM_TY_NONE:
    case PLUM_TY_BOOL:
    case PLUM_TY_INT:
    case PLUM_TY_FLOAT:
    case PLUM_TY_BYTE:
    case PLUM_TY_STR:
    case PLUM_TY_JSON:
    case PLUM_TY_TREE: /* an object is written as its fields */
        return true;
    case PLUM_TY_LIST:
    case PLUM_TY_OPTIONAL:
        return json_able(t->as.elem);
    case PLUM_TY_TUPLE: /* written as an array */
        for (size_t i = 0; i < t->as.tuple.count; i++) {
            if (!json_able(t->as.tuple.items[i])) {
                return false;
            }
        }
        return true;
    case PLUM_TY_MAP:
        return (t->as.map.key->kind == PLUM_TY_STR || plum_ty_is_loose(t->as.map.key)) &&
               json_able(t->as.map.value);
    default:
        return false;
    }
}

/* Can a value of type `t` hold a none, itself or in its lists, map values
 * or tuples? (A Json's nulls are JSON nulls, not none.) */
static bool holds_none(const PlumTy *t) {
    switch (t->kind) {
    case PLUM_TY_NONE:
    case PLUM_TY_OPTIONAL:
        return true;
    case PLUM_TY_LIST:
        return holds_none(t->as.elem);
    case PLUM_TY_MAP:
        return holds_none(t->as.map.value);
    case PLUM_TY_TUPLE:
        for (size_t i = 0; i < t->as.tuple.count; i++) {
            if (holds_none(t->as.tuple.items[i])) {
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

/* Does a value of `from` need changing to be a `to`: an int becoming a
 * float, or a none a JSON null (#271), perhaps inside an optional or a
 * tuple? */
static bool converts(const PlumTy *from, const PlumTy *to) {
    if (plum_ty_is_loose(from) || plum_ty_is_loose(to)) {
        return false;
    }
    if (to->kind == PLUM_TY_JSON) {
        return holds_none(from);
    }
    if (to->kind == PLUM_TY_OPTIONAL) {
        return converts(from->kind == PLUM_TY_OPTIONAL ? from->as.elem : from, to->as.elem);
    }
    if (to->kind == PLUM_TY_FLOAT) {
        return from->kind == PLUM_TY_INT || from->kind == PLUM_TY_BYTE;
    }
    if (to->kind == PLUM_TY_TUPLE && from->kind == PLUM_TY_TUPLE &&
        from->as.tuple.count == to->as.tuple.count) {
        for (size_t i = 0; i < to->as.tuple.count; i++) {
            if (converts(from->as.tuple.items[i], to->as.tuple.items[i])) {
                return true;
            }
        }
    }
    return false;
}

bool plum_ty_assignable(const PlumTy *from, const PlumTy *to) {
    if (plum_ty_is_loose(from) || plum_ty_is_loose(to)) {
        return true;
    }
    if (to->kind == PLUM_TY_JSON) {
        return json_able(from);
    }
    if (to->kind == PLUM_TY_FLOAT && (from->kind == PLUM_TY_INT || from->kind == PLUM_TY_BYTE)) {
        return true; /* the one implicit conversion */
    }
    if (to->kind == PLUM_TY_OPTIONAL) {
        if (from->kind == PLUM_TY_NONE) {
            return true;
        }
        if (from->kind == PLUM_TY_OPTIONAL) {
            return plum_ty_assignable(from->as.elem, to->as.elem);
        }
        return plum_ty_assignable(from, to->as.elem);
    }
    if (from->kind == PLUM_TY_TREE && (to->kind == PLUM_TY_TREE || to->kind == PLUM_TY_TRAIT)) {
        return plum_tree_extends(from->as.decl, to->as.decl);
    }
    if (from->kind == PLUM_TY_TUPLE && to->kind == PLUM_TY_TUPLE) {
        /* A tuple can't change, so (Dog, int) is a (Animal, int?); but an
         * existing (int, int) would need its items changed to be (float, int). */
        if (from->as.tuple.count != to->as.tuple.count) {
            return false;
        }
        for (size_t i = 0; i < to->as.tuple.count; i++) {
            const PlumTy *f = from->as.tuple.items[i], *t = to->as.tuple.items[i];
            if (!plum_ty_assignable(f, t) || converts(f, t)) {
                return false;
            }
        }
        return true;
    }
    if (from->kind == PLUM_TY_LIST && to->kind == PLUM_TY_LIST) {
        /* A list of Dogs where a list of Animals is read (spec 8.4). */
        return plum_ty_assignable(from->as.elem, to->as.elem) &&
               (plum_ty_equal(from->as.elem, to->as.elem) || from->as.elem->kind == PLUM_TY_TREE);
    }
    return plum_ty_equal(from, to);
}

/* Append to buf, tracking the length. */
static void put(char *buf, size_t size, size_t *len, const char *s) {
    size_t n = strlen(s);
    if (*len + n >= size) {
        n = *len + 1 < size ? size - *len - 1 : 0;
    }
    memcpy(buf + *len, s, n);
    *len += n;
    buf[*len] = '\0';
}

static void text(const PlumTy *t, char *buf, size_t size, size_t *len) {
    if (t == NULL) {
        put(buf, size, len, "none");
        return;
    }
    switch (t->kind) {
    case PLUM_TY_ERROR:
        put(buf, size, len, "<error>");
        return;
    case PLUM_TY_UNKNOWN:
        put(buf, size, len, "<unknown>");
        return;
    case PLUM_TY_NEVER:
        put(buf, size, len, "never");
        return;
    case PLUM_TY_NONE:
        put(buf, size, len, "none");
        return;
    case PLUM_TY_BOOL:
        put(buf, size, len, "bool");
        return;
    case PLUM_TY_INT:
        put(buf, size, len, "int");
        return;
    case PLUM_TY_FLOAT:
        put(buf, size, len, "float");
        return;
    case PLUM_TY_STR:
        put(buf, size, len, "str");
        return;
    case PLUM_TY_BYTE:
        put(buf, size, len, "byte");
        return;
    case PLUM_TY_RANGE:
        put(buf, size, len, "range");
        return;
    case PLUM_TY_JSON:
        put(buf, size, len, "Json");
        return;
    case PLUM_TY_HANDLE:
        put(buf, size, len, t->as.handle);
        return;
    case PLUM_TY_LIST:
    case PLUM_TY_SET:
    case PLUM_TY_TASK:
    case PLUM_TY_CHANNEL:
    case PLUM_TY_DEQUE:
    case PLUM_TY_HEAP:
    case PLUM_TY_COUNTER:
        put(buf, size, len,
            t->kind == PLUM_TY_LIST      ? "list["
            : t->kind == PLUM_TY_SET     ? "set["
            : t->kind == PLUM_TY_TASK    ? "Task["
            : t->kind == PLUM_TY_DEQUE   ? "deque["
            : t->kind == PLUM_TY_HEAP    ? "heap["
            : t->kind == PLUM_TY_COUNTER ? "counter["
                                         : "Channel[");
        text(t->as.elem, buf, size, len);
        put(buf, size, len, "]");
        return;
    case PLUM_TY_MAP:
        put(buf, size, len, "map[");
        text(t->as.map.key, buf, size, len);
        put(buf, size, len, ", ");
        text(t->as.map.value, buf, size, len);
        put(buf, size, len, "]");
        return;
    case PLUM_TY_OPTIONAL:
        if (t->as.elem->kind == PLUM_TY_FUNC) {
            put(buf, size, len, "(");
            text(t->as.elem, buf, size, len);
            put(buf, size, len, ")?");
        } else {
            text(t->as.elem, buf, size, len);
            put(buf, size, len, "?");
        }
        return;
    case PLUM_TY_TUPLE:
        put(buf, size, len, "(");
        for (size_t i = 0; i < t->as.tuple.count; i++) {
            if (i > 0) {
                put(buf, size, len, ", ");
            }
            text(t->as.tuple.items[i], buf, size, len);
        }
        put(buf, size, len, ")");
        return;
    case PLUM_TY_FUNC:
        put(buf, size, len, "(");
        for (size_t i = 0; i < t->as.func.param_count; i++) {
            if (i > 0) {
                put(buf, size, len, ", ");
            }
            text(t->as.func.params[i].ty, buf, size, len);
        }
        put(buf, size, len, ") -> ");
        text(t->as.func.result, buf, size, len);
        return;
    case PLUM_TY_TREE:
    case PLUM_TY_TRAIT:
    case PLUM_TY_KIND:
        put(buf, size, len, t->as.decl->name);
        return;
    }
}

int plum_ty_receiver(const PlumTy *t) {
    switch (t != NULL ? t->kind : PLUM_TY_ERROR) {
    case PLUM_TY_LIST:
        return PLUM_RECEIVER_LIST;
    case PLUM_TY_MAP:
        return PLUM_RECEIVER_MAP;
    case PLUM_TY_SET:
        return PLUM_RECEIVER_SET;
    case PLUM_TY_DEQUE:
        return PLUM_RECEIVER_DEQUE;
    case PLUM_TY_HEAP:
        return PLUM_RECEIVER_HEAP;
    case PLUM_TY_COUNTER:
        return PLUM_RECEIVER_COUNTER;
    default:
        return -1;
    }
}

const char *plum_ty_text(const PlumTy *t, char *buf, size_t size) {
    size_t len = 0;
    buf[0] = '\0';
    text(t, buf, size, &len);
    return buf;
}

char plum_ty_ffi_code(const PlumTy *t) {
    bool optional = t->kind == PLUM_TY_OPTIONAL;
    const PlumTy *inner = optional ? t->as.elem : t;
    bool pointer = inner->kind == PLUM_TY_HANDLE && strcmp(inner->as.handle, "Pointer") == 0;
    if (optional) {
        return inner->kind == PLUM_TY_STR ? 'S' : pointer ? 'P' : 0;
    }
    switch (t->kind) {
    case PLUM_TY_INT:
        return 'i';
    case PLUM_TY_FLOAT:
        return 'f';
    case PLUM_TY_BOOL:
        return 'b';
    case PLUM_TY_STR:
        return 's';
    case PLUM_TY_NONE:
        return 'n';
    default:
        return pointer ? 'p' : 0;
    }
}
