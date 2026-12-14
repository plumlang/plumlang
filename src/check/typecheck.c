/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "check/typecheck.h"

#include "parser/parser.h"

#include "stdlib/ffi.h"
#include "stdlib/native.h"

#include "util/alloc.h"
#include "util/array.h"
#include "vm/methods.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

typedef struct Checker {
    PlumTypes t;
    PlumArena *arena;
    PlumInterner *names;
    PlumDiagList *diags;
    PlumTy *result;           /* the current function's result type; NULL at top level */
    PlumSymbol *self_tree;    /* the tree whose method is being checked */
    const PlumExpr *range_ok; /* the one range expression allowed right now */
    const PlumExpr *step_ok;  /* the one range that may have a step: a for loop's, list(...)'s */
    const PlumExpr *slice_ok; /* the one range that may leave out an end: a slice's, xs[1..] */
    const PlumExpr *echoed;   /* the REPL prints this statement's value: it is used */
    PlumTy *num_list;         /* list[num] in a native signature: a list of any numbers */
    struct Returns *returns;  /* a block lambda whose result comes from its returns, or NULL */
    const PlumExpr *match_statement; /* a match whose value isn't used: its arms may differ */
    const PlumProgram *home;         /* the module being checked; NULL for a REPL entry */
    /* Names whose optional type a condition narrowed (spec 3.3), innermost
     * last, with the types they were declared with */
    struct {
        PlumSymbol *sym;
        PlumTy *declared;
    } narrowed[32];
    size_t narrowed_count;
    const PlumExpr *calling; /* the call whose callee is being checked, for hints */
    PlumTy *type_param;      /* T in a native signature: the item type of its list[T] argument */
} Checker;

/*
 * The returns of a block lambda with no result type from its context: the
 * lambda's result is the one type they all agree on (spec 6.4).
 */
typedef struct Returns {
    PlumTy *ty;    /* the type so far; NULL before the first return with a value */
    PlumSpan bare; /* a return without a value, if any */
    bool has_bare;
    bool reported; /* an error was given: no more for this lambda */
} Returns;

#define TYBUF 96

static PlumTy *check_expr(Checker *c, PlumExpr *e, PlumTy *expected);
static void check_stmt(Checker *c, PlumStmt *s);
static PlumTy *from_syntax(Checker *c, const PlumType *type);

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static const char *tx(const PlumTy *t, char *buf) {
    return plum_ty_text(t, buf, TYBUF);
}

/* "expected int, found str" at `span`, unless either side is loose. */
static void mismatch(Checker *c, PlumSpan span, const PlumTy *expected, const PlumTy *found) {
    if (plum_ty_is_loose(expected) || plum_ty_is_loose(found)) {
        return;
    }
    char a[TYBUF], b[TYBUF];
    if (found->kind == PLUM_TY_OPTIONAL && plum_ty_assignable(found->as.elem, expected)) {
        plum_diag_error(c->diags, span, "E0408",
                        "expected %s, found %s, which may be none; use '?\?' to give a default "
                        "or 'if plant' to check it first",
                        tx(expected, a), tx(found, b));
        return;
    }
    if (found->kind == PLUM_TY_FLOAT && expected->kind == PLUM_TY_INT) {
        plum_diag_error(c->diags, span, "E0402",
                        "expected int, found float; convert with int(...) (it rounds toward "
                        "zero)");
        return;
    }
    plum_diag_error(c->diags, span, "E0402", "expected %s, found %s", tx(expected, a),
                    tx(found, b));
}

/* Check `e` against `expected` and report a mismatch. Returns e's type. */
static PlumTy *expect_type(Checker *c, PlumExpr *e, PlumTy *expected) {
    PlumTy *t = check_expr(c, e, expected);
    if (!plum_ty_assignable(t, expected)) {
        mismatch(c, e->span, expected, t);
    }
    return t;
}

static const char *name_of(const PlumExpr *e) {
    if (e->kind == PLUM_EXPR_NAME) {
        return e->as.name;
    }
    if (e->kind == PLUM_EXPR_FIELD) {
        return e->as.field.name;
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Types written in source                                             */
/* ------------------------------------------------------------------ */

static PlumTy *builtin_named(Checker *c, const char *name) {
    if (strcmp(name, "int") == 0)
        return c->t.integer;
    if (strcmp(name, "float") == 0)
        return c->t.floating;
    if (strcmp(name, "bool") == 0)
        return c->t.boolean;
    if (strcmp(name, "str") == 0)
        return c->t.str;
    if (strcmp(name, "byte") == 0)
        return c->t.byte;
    if (strcmp(name, "none") == 0)
        return c->t.none;
    if (strcmp(name, "Json") == 0)
        return c->t.json;
    if (plum_native_handle_methods(name) != NULL) {
        PlumTy *h = plum_ty_new(&c->t, PLUM_TY_HANDLE);
        h->as.handle = plum_intern_cstr(c->names, name);
        return h;
    }
    return NULL;
}

/* The type a type symbol names, with its generic arguments. */
static PlumTy *named_type(Checker *c, PlumSymbol *sym, PlumTy **args, size_t n, PlumSpan span) {
    switch (sym->kind) {
    case PLUM_SYM_TREE:
        return plum_ty_named(&c->t, PLUM_TY_TREE, sym);
    case PLUM_SYM_TRAIT:
        return plum_ty_named(&c->t, PLUM_TY_TRAIT, sym);
    case PLUM_SYM_KIND:
        return plum_ty_named(&c->t, PLUM_TY_KIND, sym);
    case PLUM_SYM_BUILTIN_TYPE:
        break;
    default:
        return c->t.error;
    }
    PlumTy *basic = builtin_named(c, sym->name);
    if (basic != NULL) {
        if (n > 0) {
            plum_diag_error(c->diags, span, "E0414", "'%s' takes no type arguments", sym->name);
        }
        return basic;
    }
    size_t want = strcmp(sym->name, "map") == 0 ? 2 : 1;
    if (n != want) {
        plum_diag_error(c->diags, span, "E0414", "'%s' needs %s, like %s", sym->name,
                        want == 2 ? "two types" : "one type",
                        want == 2 ? "map[str, int]" : "list[int]");
        return c->t.error;
    }
    if (want == 2) {
        return plum_ty_map(&c->t, args[0], args[1]);
    }
    PlumTyKind kind = strcmp(sym->name, "list") == 0      ? PLUM_TY_LIST
                      : strcmp(sym->name, "set") == 0     ? PLUM_TY_SET
                      : strcmp(sym->name, "Task") == 0    ? PLUM_TY_TASK
                      : strcmp(sym->name, "deque") == 0   ? PLUM_TY_DEQUE
                      : strcmp(sym->name, "heap") == 0    ? PLUM_TY_HEAP
                      : strcmp(sym->name, "counter") == 0 ? PLUM_TY_COUNTER
                                                          : PLUM_TY_CHANNEL;
    return plum_ty_wrap(&c->t, kind, args[0]);
}

static PlumTy *from_syntax(Checker *c, const PlumType *type) {
    if (type == NULL) {
        return c->t.none;
    }
    switch (type->kind) {
    case PLUM_TYPE_NAME: {
        if (type->as.name.symbol == NULL) {
            return c->t.error; /* reported by the resolver */
        }
        PlumTy *args[2] = {NULL, NULL};
        size_t n = type->as.name.arg_count;
        for (size_t i = 0; i < n && i < 2; i++) {
            args[i] = from_syntax(c, type->as.name.args[i]);
        }
        return named_type(c, type->as.name.symbol, args, n, type->span);
    }
    case PLUM_TYPE_OPTIONAL:
        return plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, from_syntax(c, type->as.optional));
    case PLUM_TYPE_FUNC: {
        PlumTy *f = plum_ty_new(&c->t, PLUM_TY_FUNC);
        size_t n = type->as.func.param_count;
        f->as.func.params = plum_arena_alloc_zeroed(c->arena, (n ? n : 1) * sizeof(PlumTyParam));
        for (size_t i = 0; i < n; i++) {
            f->as.func.params[i].ty = from_syntax(c, type->as.func.params[i]);
        }
        f->as.func.param_count = n;
        f->as.func.result = from_syntax(c, type->as.func.result);
        return f;
    }
    case PLUM_TYPE_TUPLE: {
        size_t n = type->as.tuple.count;
        PlumTy **items = plum_arena_alloc_zeroed(c->arena, (n ? n : 1) * sizeof(PlumTy *));
        for (size_t i = 0; i < n; i++) {
            items[i] = from_syntax(c, type->as.tuple.items[i]);
        }
        return plum_ty_tuple(&c->t, items, n);
    }
    case PLUM_TYPE_ERROR:
        break;
    }
    return c->t.error;
}

/* The function type of a branch declaration (its signature). */
static PlumTy *signature(Checker *c, const PlumBranch *b) {
    PlumTy *f = plum_ty_new(&c->t, PLUM_TY_FUNC);
    size_t n = b->param_count;
    f->as.func.params = plum_arena_alloc_zeroed(c->arena, (n ? n : 1) * sizeof(PlumTyParam));
    for (size_t i = 0; i < n; i++) {
        f->as.func.params[i].name = b->params[i].name;
        f->as.func.params[i].ty = from_syntax(c, b->params[i].type);
        f->as.func.params[i].has_default = b->params[i].fallback != NULL;
    }
    f->as.func.param_count = n;
    f->as.func.result = from_syntax(c, b->result);
    return f;
}

/* ------------------------------------------------------------------ */
/* Members of trees, traits and kinds                                  */
/* ------------------------------------------------------------------ */

/* The parent tree of a tree, if it has one (traits don't count). */
static PlumSymbol *parent_tree(const PlumSymbol *tree) {
    if (tree->decl == NULL || tree->decl->kind != PLUM_STMT_TREE) {
        return NULL;
    }
    const PlumStmt *s = tree->decl;
    for (size_t i = 0; i < s->as.tree.super_count; i++) {
        const PlumType *super = s->as.tree.supers[i];
        if (super->kind == PLUM_TYPE_NAME && super->as.name.symbol != NULL &&
            super->as.name.symbol->kind == PLUM_SYM_TREE) {
            return super->as.name.symbol;
        }
    }
    return NULL;
}

static const PlumField *find_field(const PlumSymbol *tree, const char *name) {
    for (const PlumSymbol *t = tree; t != NULL; t = parent_tree(t)) {
        if (t->decl == NULL) {
            continue;
        }
        const PlumStmt *s = t->decl;
        for (size_t i = 0; i < s->as.tree.field_count; i++) {
            if (s->as.tree.fields[i].name == name) {
                return &s->as.tree.fields[i];
            }
        }
    }
    return NULL;
}

/* A method of a tree or trait, searching parents and the traits it names. */
static const PlumBranch *find_method(const PlumSymbol *decl, const char *name, int depth) {
    (void)depth;
    if (decl == NULL || decl->decl == NULL) {
        return NULL;
    }
    PlumLineage all = {0};
    plum_lineage(decl, false, &all);
    const PlumBranch *found = NULL;
    for (size_t k = 0; k < all.len && found == NULL; k++) {
        const PlumStmt *s = all.items[k]->decl;
        if (s == NULL || (s->kind != PLUM_STMT_TREE && s->kind != PLUM_STMT_TRAIT)) {
            continue;
        }
        for (size_t i = 0; i < s->as.tree.method_count && found == NULL; i++) {
            if (s->as.tree.methods[i].name == name) {
                found = &s->as.tree.methods[i];
            }
        }
    }
    plum_array_free(&all);
    return found;
}

/* The declared type of a tree's or trait's method `name`, or NULL. */
static PlumTy *method_signature(Checker *c, const PlumSymbol *decl, const char *name) {
    const PlumBranch *m = find_method(decl, plum_intern_cstr(c->names, name), 0);
    if (m == NULL) {
        return NULL;
    }
    return m->ty != NULL ? m->ty : signature(c, m);
}

/* Can objects of type `t` be ordered: has it compare(other) -> int taking a `t`? */
static bool orderable_object(Checker *c, const PlumTy *t) {
    if (t->kind != PLUM_TY_TREE && t->kind != PLUM_TY_TRAIT) {
        return false;
    }
    const PlumTy *f = method_signature(c, t->as.decl, "compare");
    return f != NULL && f->as.func.param_count == 1 && f->as.func.result->kind == PLUM_TY_INT &&
           plum_ty_assignable(t, f->as.func.params[0].ty);
}

/* The built-in error trees all have `message: str`. */
static bool is_builtin_error(const PlumSymbol *tree) {
    return tree->kind == PLUM_SYM_TREE && tree->decl == NULL;
}

/* Is the code being checked a method of `tree`, or of a tree related to it? */
static bool inside_tree(const Checker *c, const PlumSymbol *tree) {
    const PlumSymbol *self = c->self_tree;
    return self != NULL && (plum_tree_extends(self, tree) || plum_tree_extends(tree, self));
}

static bool is_error_tree(const PlumTy *t) {
    if (t->kind != PLUM_TY_TREE) {
        return false;
    }
    for (const PlumSymbol *s = t->as.decl; s != NULL; s = parent_tree(s)) {
        if (is_builtin_error(s)) {
            return true;
        }
    }
    return false;
}

static const PlumCase *find_case(const PlumSymbol *kind, const char *name) {
    const PlumStmt *s = kind->decl;
    if (s == NULL || s->kind != PLUM_STMT_KIND) {
        return NULL;
    }
    for (size_t i = 0; i < s->as.kind.case_count; i++) {
        if (s->as.kind.cases[i].name == name) {
            return &s->as.kind.cases[i];
        }
    }
    return NULL;
}

/* A kind case with values is a function that makes the kind. */
static PlumTy *case_type(Checker *c, PlumSymbol *kind, const PlumCase *cs) {
    PlumTy *k = plum_ty_named(&c->t, PLUM_TY_KIND, kind);
    if (cs->param_count == 0) {
        return k;
    }
    PlumTy *f = plum_ty_new(&c->t, PLUM_TY_FUNC);
    f->as.func.params = plum_arena_alloc_zeroed(c->arena, cs->param_count * sizeof(PlumTyParam));
    for (size_t i = 0; i < cs->param_count; i++) {
        f->as.func.params[i].name = cs->params[i].name;
        f->as.func.params[i].ty = from_syntax(c, cs->params[i].type);
    }
    f->as.func.param_count = cs->param_count;
    f->as.func.result = k;
    return f;
}

/* Built-in members we already know: task.wait(), channel.send(x) ... */
static PlumTy *builtin_member(Checker *c, PlumTy *obj, const char *name) {
    PlumTy *f = plum_ty_new(&c->t, PLUM_TY_FUNC);
    f->as.func.params = plum_arena_alloc_zeroed(c->arena, sizeof(PlumTyParam));
    f->as.func.result = c->t.none;
    if (obj->kind == PLUM_TY_TASK && strcmp(name, "wait") == 0) {
        f->as.func.result = obj->as.elem;
        return f;
    }
    if (obj->kind == PLUM_TY_TASK && strcmp(name, "done") == 0) {
        f->as.func.result = c->t.boolean;
        return f;
    }
    if (obj->kind == PLUM_TY_CHANNEL) {
        if (strcmp(name, "send") == 0) {
            f->as.func.params[0].name = plum_intern_cstr(c->names, "value");
            f->as.func.params[0].ty = obj->as.elem;
            f->as.func.param_count = 1;
            return f;
        }
        if (strcmp(name, "close") == 0) {
            return f;
        }
        if (strcmp(name, "receive") == 0) {
            f->as.func.result = plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, obj->as.elem);
            return f;
        }
    }
    return NULL;
}

/* A function type with up to two named parameters. */
static PlumTy *method_type(Checker *c, PlumTy *result, const char *n1, PlumTy *t1, bool d1,
                           const char *n2, PlumTy *t2) {
    PlumTy *f = plum_ty_new(&c->t, PLUM_TY_FUNC);
    f->as.func.params = plum_arena_alloc_zeroed(c->arena, 2 * sizeof(PlumTyParam));
    size_t n = 0;
    if (n1 != NULL) {
        f->as.func.params[n++] = (PlumTyParam){plum_intern_cstr(c->names, n1), t1, d1};
    }
    if (n2 != NULL) {
        f->as.func.params[n++] = (PlumTyParam){plum_intern_cstr(c->names, n2), t2, false};
    }
    f->as.func.param_count = n;
    f->as.func.result = result;
    return f;
}

/* The type of a list method (vm/methods.h), or NULL with an error. */
static PlumTy *list_method(Checker *c, PlumExpr *e, PlumTy *list, const char *name) {
    PlumTy *elem = list->as.elem;
    char a[TYBUF];
    int m = plum_method_find(PLUM_RECEIVER_LIST, name);
    switch (m) {
    case PLUM_METHOD_LIST_PUSH:
        return method_type(c, c->t.none, "value", elem, false, NULL, NULL);
    case PLUM_METHOD_LIST_POP:
        return method_type(c, elem, NULL, NULL, false, NULL, NULL);
    case PLUM_METHOD_LIST_INSERT:
        return method_type(c, c->t.none, "index", c->t.integer, false, "value", elem);
    case PLUM_METHOD_LIST_REMOVE_AT:
        return method_type(c, elem, "index", c->t.integer, false, NULL, NULL);
    case PLUM_METHOD_LIST_CLEAR:
    case PLUM_METHOD_LIST_REVERSE:
        return method_type(c, c->t.none, NULL, NULL, false, NULL, NULL);
    case PLUM_METHOD_LIST_REVERSED:
        return method_type(c, list, NULL, NULL, false, NULL, NULL);
    case PLUM_METHOD_LIST_REPEAT:
        return method_type(c, list, "times", c->t.integer, false, NULL, NULL);
    case PLUM_METHOD_LIST_FIRST:
    case PLUM_METHOD_LIST_LAST:
        return method_type(c, plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, elem), NULL, NULL, false, NULL,
                           NULL);
    case PLUM_METHOD_LIST_SORT:
    case PLUM_METHOD_LIST_SORTED:
    case PLUM_METHOD_LIST_MAX:
    case PLUM_METHOD_LIST_MIN:
        if (!plum_ty_ordered(elem) && !orderable_object(c, elem)) {
            plum_diag_error(c->diags, e->span, "E0415",
                            "%s() orders numbers, strings, tuples of them or objects with "
                            "compare(), but this list holds %s",
                            name, tx(elem, a));
            return NULL;
        }
        if (m == PLUM_METHOD_LIST_MAX || m == PLUM_METHOD_LIST_MIN) {
            return method_type(c, plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, elem), NULL, NULL, false,
                               NULL, NULL);
        }
        return method_type(c, m == PLUM_METHOD_LIST_SORT ? c->t.none : list, NULL, NULL, false,
                           NULL, NULL);
    case PLUM_METHOD_LIST_SUM:
        if (!plum_ty_is_loose(elem) && !plum_ty_is_numeric(elem)) {
            plum_diag_error(c->diags, e->span, "E0415",
                            "sum() adds numbers, but this list holds %s", tx(elem, a));
            return NULL;
        }
        return method_type(c, elem->kind == PLUM_TY_FLOAT ? c->t.floating : c->t.integer, NULL,
                           NULL, false, NULL, NULL);
    case PLUM_METHOD_LIST_CONTAINS:
        return method_type(c, c->t.boolean, "value", elem, false, NULL, NULL);
    case PLUM_METHOD_LIST_INDEX_OF:
        return method_type(c, plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, c->t.integer), "value", elem,
                           false, NULL, NULL);
    case PLUM_METHOD_LIST_JOIN:
        if (!plum_ty_is_loose(elem) && elem->kind != PLUM_TY_STR) {
            plum_diag_error(c->diags, e->span, "E0415",
                            "join() joins a list of str, but this list holds %s; make them text "
                            "first",
                            tx(elem, a));
            return NULL;
        }
        return method_type(c, c->t.str, "separator", c->t.str, true, NULL, NULL);
    case PLUM_METHOD_LIST_FILTER:
    case PLUM_METHOD_LIST_ANY:
    case PLUM_METHOD_LIST_ALL:
    case PLUM_METHOD_LIST_FIND: {
        PlumTy *test = method_type(c, c->t.boolean, "item", elem, false, NULL, NULL);
        PlumTy *result = m == PLUM_METHOD_LIST_FILTER ? list
                         : m == PLUM_METHOD_LIST_FIND ? plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, elem)
                                                      : c->t.boolean;
        return method_type(c, result, "test", test, false, NULL, NULL);
    }
    default:
        break;
    }
    if (strcmp(name, "enumerate") == 0) {
        plum_diag_error(c->diags, e->span, "E0415",
                        "enumerate() is used as the list of a for loop: 'for i, x in "
                        "items.enumerate()'");
        return NULL;
    }
    plum_diag_error(c->diags, e->span, "E0415", "%s has no method '%s'", tx(list, a), name);
    return NULL;
}

/* The type of a map or set method (vm/methods.h), or NULL with an error. */
static PlumTy *table_method(Checker *c, PlumExpr *e, PlumTy *t, const char *name) {
    char a[TYBUF];
    if (t->kind == PLUM_TY_MAP) {
        PlumTy *k = t->as.map.key, *v = t->as.map.value;
        switch (plum_method_find(PLUM_RECEIVER_MAP, name)) {
        case PLUM_METHOD_MAP_GET:
        case PLUM_METHOD_MAP_REMOVE:
            return method_type(c, plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, v), "key", k, false, NULL,
                               NULL);
        case PLUM_METHOD_MAP_KEYS:
            return method_type(c, plum_ty_wrap(&c->t, PLUM_TY_LIST, k), NULL, NULL, false, NULL,
                               NULL);
        case PLUM_METHOD_MAP_VALUES:
            return method_type(c, plum_ty_wrap(&c->t, PLUM_TY_LIST, v), NULL, NULL, false, NULL,
                               NULL);
        case PLUM_METHOD_MAP_CLEAR:
            return method_type(c, c->t.none, NULL, NULL, false, NULL, NULL);
        default:
            break;
        }
    } else {
        PlumTy *item = t->as.elem;
        switch (plum_method_find(PLUM_RECEIVER_SET, name)) {
        case PLUM_METHOD_SET_ADD:
            return method_type(c, c->t.none, "value", item, false, NULL, NULL);
        case PLUM_METHOD_SET_REMOVE:
        case PLUM_METHOD_SET_CONTAINS:
            return method_type(c, c->t.boolean, "value", item, false, NULL, NULL);
        case PLUM_METHOD_SET_CLEAR:
            return method_type(c, c->t.none, NULL, NULL, false, NULL, NULL);
        default:
            break;
        }
    }
    plum_diag_error(c->diags, e->span, "E0415", "%s has no method '%s'", tx(t, a), name);
    return NULL;
}

/* The type of a deque, heap or counter method (vm/methods.h), or NULL
 * with an error. */
static PlumTy *collection_method(Checker *c, PlumExpr *e, PlumTy *t, const char *name) {
    char a[TYBUF];
    PlumTy *item = t->as.elem;
    PlumTy *maybe = plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, item);
    PlumTy *items = plum_ty_wrap(&c->t, PLUM_TY_LIST, item);
    switch (plum_method_find((PlumMethodReceiver)plum_ty_receiver(t), name)) {
    case PLUM_METHOD_DEQUE_PUSH_BACK:
    case PLUM_METHOD_DEQUE_PUSH_FRONT:
    case PLUM_METHOD_HEAP_PUSH:
        return method_type(c, c->t.none, "value", item, false, NULL, NULL);
    case PLUM_METHOD_DEQUE_POP_BACK:
    case PLUM_METHOD_DEQUE_POP_FRONT:
    case PLUM_METHOD_HEAP_POP:
        return method_type(c, item, NULL, NULL, false, NULL, NULL);
    case PLUM_METHOD_DEQUE_FIRST:
    case PLUM_METHOD_DEQUE_LAST:
    case PLUM_METHOD_HEAP_PEEK:
        return method_type(c, maybe, NULL, NULL, false, NULL, NULL);
    case PLUM_METHOD_DEQUE_CLEAR:
    case PLUM_METHOD_HEAP_CLEAR:
    case PLUM_METHOD_COUNTER_CLEAR:
        return method_type(c, c->t.none, NULL, NULL, false, NULL, NULL);
    case PLUM_METHOD_DEQUE_TO_LIST:
    case PLUM_METHOD_HEAP_SORTED:
        return method_type(c, items, NULL, NULL, false, NULL, NULL);
    case PLUM_METHOD_COUNTER_ADD: {
        PlumTy *f = method_type(c, c->t.none, "value", item, false, "times", c->t.integer);
        f->as.func.params[1].has_default = true; /* 1 */
        return f;
    }
    case PLUM_METHOD_COUNTER_REMOVE:
        return method_type(c, c->t.integer, "value", item, false, NULL, NULL);
    case PLUM_METHOD_COUNTER_MOST_COMMON: {
        PlumTy *pair[2] = {item, c->t.integer};
        PlumTy *pairs = plum_ty_wrap(&c->t, PLUM_TY_LIST, plum_ty_tuple(&c->t, pair, 2));
        return method_type(c, pairs, "n", plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, c->t.integer), true,
                           NULL, NULL);
    }
    case PLUM_METHOD_COUNTER_TOTAL:
        return method_type(c, c->t.integer, NULL, NULL, false, NULL, NULL);
    case PLUM_METHOD_COUNTER_TO_MAP:
        return method_type(c, plum_ty_map(&c->t, item, c->t.integer), NULL, NULL, false, NULL,
                           NULL);
    default:
        break;
    }
    plum_diag_error(c->diags, e->span, "E0415", "%s has no method '%s'%s", tx(t, a), name,
                    t->kind == PLUM_TY_DEQUE &&
                            (strcmp(name, "push") == 0 || strcmp(name, "pop") == 0)
                        ? "; a deque has push_back/push_front and pop_back/pop_front"
                    : t->kind == PLUM_TY_COUNTER && strcmp(name, "get") == 0
                        ? "; c[value] is its count, 0 if it hasn't been counted"
                        : "");
    return NULL;
}

/* ------------------------------------------------------------------ */
/* The standard library's signatures                                   */
/* ------------------------------------------------------------------ */

typedef struct SigParser {
    const char *p;
    const char *src; /* the whole signature */
} SigParser;

static void sig_space(SigParser *s) {
    while (*s->p == ' ') {
        s->p++;
    }
}

static bool sig_word(SigParser *s, const char *w) {
    size_t n = strlen(w);
    if (strncmp(s->p, w, n) == 0) {
        s->p += n;
        return true;
    }
    return false;
}

/* A type in a native signature: int float str bool byte none num, list[T],
 * set[T], map[K, V], a tuple (A, B), each optionally followed by ?. num
 * checks as float. */
static PlumTy *sig_type(Checker *c, SigParser *s) {
    sig_space(s);
    PlumTy *t = c->t.unknown;
    if (sig_word(s, "list[num]")) {
        /* a list[int], list[float] or list[byte]: see check_args */
        t = c->num_list;
    } else if (sig_word(s, "(")) {
        /* a tuple, (int, int) */
        PlumTy *items[8];
        size_t count = 0;
        do {
            PlumTy *item = sig_type(c, s);
            if (count < 8) {
                items[count++] = item;
            }
            sig_space(s);
        } while (sig_word(s, ","));
        sig_word(s, ")");
        t = plum_ty_tuple(&c->t, items, count);
    } else if (sig_word(s, "list[") || sig_word(s, "set[")) {
        bool list = s->p[-2] == 't';
        PlumTy *elem = sig_type(c, s);
        sig_word(s, "]");
        t = plum_ty_wrap(&c->t, list ? PLUM_TY_LIST : PLUM_TY_SET, elem);
    } else if (sig_word(s, "map[")) {
        PlumTy *k = sig_type(c, s);
        sig_word(s, ",");
        PlumTy *v = sig_type(c, s);
        sig_word(s, "]");
        t = plum_ty_map(&c->t, k, v);
    } else if (sig_word(s, "(")) {
        PlumTy *items[8];
        size_t count = 0;
        while (*s->p != ')' && *s->p != '\0' && count < 8) {
            items[count++] = sig_type(c, s);
            sig_word(s, ",");
            sig_space(s);
        }
        sig_word(s, ")");
        t = plum_ty_tuple(&c->t, items, count);
    } else if (sig_word(s, "int")) {
        t = c->t.integer;
    } else if (sig_word(s, "float") || sig_word(s, "num")) {
        t = c->t.floating;
    } else if (sig_word(s, "str")) {
        t = c->t.str;
    } else if (sig_word(s, "Json")) {
        t = c->t.json;
    } else if (sig_word(s, "Listener") || sig_word(s, "Connection") || sig_word(s, "UdpSocket") ||
               sig_word(s, "Pointer")) {
        const char *end = s->p;
        const char *start = end;
        while (start > s->src &&
               ((start[-1] >= 'a' && start[-1] <= 'z') || (start[-1] >= 'A' && start[-1] <= 'Z'))) {
            start--;
        }
        t = plum_ty_new(&c->t, PLUM_TY_HANDLE);
        t->as.handle = plum_intern(c->names, start, (size_t)(end - start));
    } else if (s->p[0] == 'T' &&
               !((s->p[1] >= 'a' && s->p[1] <= 'z') || (s->p[1] >= 'A' && s->p[1] <= 'Z'))) {
        s->p++;
        t = c->type_param; /* random.choice(items: list[T]) -> T */
    } else if (sig_word(s, "bool")) {
        t = c->t.boolean;
    } else if (sig_word(s, "byte")) {
        t = c->t.byte;
    } else if (sig_word(s, "none")) {
        t = c->t.none;
    }
    if (sig_word(s, "?")) {
        t = plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, t);
    }
    return t;
}

/* The type of a native function from its signature; a method's self is left out. */
static PlumTy *native_type(Checker *c, const PlumNativeFunction *fn, bool method) {
    PlumTy *f = plum_ty_new(&c->t, PLUM_TY_FUNC);
    PlumTyParam params[32];
    size_t n = 0;
    SigParser s = {fn->signature, fn->signature};
    sig_word(&s, "(");
    while (*s.p != '\0' && *s.p != ')') {
        sig_space(&s);
        const char *name = s.p;
        while (*s.p != ':' && *s.p != '\0') {
            s.p++;
        }
        size_t len = (size_t)(s.p - name);
        sig_word(&s, ":");
        PlumTy *ty = sig_type(c, &s);
        sig_space(&s);
        bool optional = false;
        if (sig_word(&s, "=")) {
            optional = true;
            bool quoted = false;
            while (*s.p != '\0' && (quoted || (*s.p != ',' && *s.p != ')'))) {
                quoted = *s.p == '"' ? !quoted : quoted;
                s.p++;
            }
        }
        if (!(method && n == 0 && len == 4 && strncmp(name, "self", 4) == 0) && n < 32) {
            params[n++] = (PlumTyParam){plum_intern(c->names, name, len), ty, optional};
        } else if (method && len == 4) {
            method = false; /* self taken off once */
        }
        sig_word(&s, ",");
    }
    sig_word(&s, ")");
    sig_space(&s);
    f->as.func.result = sig_word(&s, "->") ? sig_type(c, &s) : c->t.none;
    f->as.func.params = plum_arena_alloc_zeroed(c->arena, (n ? n : 1) * sizeof(PlumTyParam));
    memcpy(f->as.func.params, params, n * sizeof(PlumTyParam));
    f->as.func.param_count = n;
    return f;
}

static PlumTy *native_constant_type(Checker *c, const PlumNativeConstant *k) {
    return k->kind == PLUM_NATIVE_INT   ? c->t.integer
           : k->kind == PLUM_NATIVE_STR ? c->t.str
                                        : c->t.floating;
}

/* math.x: a function or constant of a module, or E0415. */
static PlumTy *module_member(Checker *c, PlumExpr *e) {
    const PlumExpr *obj = e->as.field.object;
    e->as.field.object->ty = c->t.unknown;
    bool method;
    const PlumNativeFunction *fn = plum_callee_native(e, &method);
    if (fn != NULL) {
        return native_type(c, fn, false);
    }
    const PlumNativeConstant *k = plum_expr_native_constant(e);
    if (k != NULL) {
        return native_constant_type(c, k);
    }
    plum_diag_error(c->diags, e->span, "E0415", "the module '%s' has no '%s'",
                    obj->symbol->decl->as.seed.path, e->as.field.name);
    return c->t.error;
}

/*
 * If `e` is a call of a built-in method that changes its list, map or set
 * in place, and so gives none (xs.reverse()), a reason saying so for a
 * message; else NULL.
 */
static const char *in_place_reason(const PlumExpr *e, char *buf, size_t size) {
    if (e->kind != PLUM_EXPR_CALL || e->as.call.callee->kind != PLUM_EXPR_FIELD) {
        return NULL;
    }
    const PlumExpr *callee = e->as.call.callee;
    const PlumTy *t = callee->as.field.object->ty;
    if (t == NULL || callee->as.field.optional) {
        return NULL;
    }
    PlumMethodReceiver r;
    const char *what;
    switch (t->kind) {
    case PLUM_TY_LIST:
        r = PLUM_RECEIVER_LIST;
        what = "list";
        break;
    case PLUM_TY_MAP:
        r = PLUM_RECEIVER_MAP;
        what = "map";
        break;
    case PLUM_TY_SET:
        r = PLUM_RECEIVER_SET;
        what = "set";
        break;
    case PLUM_TY_DEQUE:
    case PLUM_TY_HEAP:
    case PLUM_TY_COUNTER:
        r = (PlumMethodReceiver)plum_ty_receiver(t);
        what = t->kind == PLUM_TY_DEQUE ? "deque" : t->kind == PLUM_TY_HEAP ? "heap" : "counter";
        break;
    default:
        return NULL;
    }
    const char *name = callee->as.field.name;
    int m = plum_method_find(r, name);
    if (m < 0 || !plum_method_mutates((PlumMethod)m) || callee->ty == NULL ||
        callee->ty->kind != PLUM_TY_FUNC || callee->ty->as.func.result == NULL ||
        callee->ty->as.func.result->kind != PLUM_TY_NONE) {
        return NULL;
    }
    const char *copy = m == PLUM_METHOD_LIST_REVERSE ? "reversed"
                       : m == PLUM_METHOD_LIST_SORT  ? "sorted"
                                                     : NULL;
    snprintf(buf, size, "%s() changes the %s in place and gives none%s%s%s", name, what,
             copy != NULL ? "; use " : "", copy != NULL ? copy : "",
             copy != NULL ? "() for a new list" : "");
    return buf;
}

/* Is `name` a method of the collection type `t` that changes it in place? */
static bool changes_in_place(const PlumTy *t, const char *name) {
    int r = plum_ty_receiver(t);
    int m = plum_method_find(r >= 0 ? (PlumMethodReceiver)r : PLUM_RECEIVER_LIST, name);
    return m >= 0 && plum_method_mutates((PlumMethod)m);
}

/* a.b: a field, a method, a kind case, or a built-in member. */
/*
 * `", ".join(xs)`, Python's way round: in Plumlang the list joins, so the
 * hint is `xs.join(", ")`, with the program's own names when it can.
 */
static void join_hint(Checker *c, const PlumExpr *e) {
    const PlumExpr *sep = e->as.field.object;
    const PlumExpr *call = c->calling;
    const PlumExpr *list = call != NULL && call->as.call.callee == e && call->as.call.arg_count == 1
                               ? call->as.call.args[0].value
                               : NULL;
    const char *list_name = list != NULL ? name_of(list) : NULL;
    char sep_text[64];
    if (sep->kind == PLUM_EXPR_STRING && sep->as.str.len < 40 &&
        memchr(sep->as.str.chars, '"', sep->as.str.len) == NULL &&
        memchr(sep->as.str.chars, '\\', sep->as.str.len) == NULL &&
        memchr(sep->as.str.chars, '\n', sep->as.str.len) == NULL) {
        snprintf(sep_text, sizeof sep_text, "\"%.*s\"", (int)sep->as.str.len, sep->as.str.chars);
    } else if (name_of(sep) != NULL && strlen(name_of(sep)) < 40) {
        snprintf(sep_text, sizeof sep_text, "%s", name_of(sep));
    } else {
        snprintf(sep_text, sizeof sep_text, "separator");
    }
    plum_diag_error(c->diags, e->span, "E0415",
                    "str has no method 'join'; the list joins its items, so write "
                    "%s.join(%s)",
                    list_name != NULL ? list_name : "items", sep_text);
}

static PlumTy *check_field(Checker *c, PlumExpr *e) {
    PlumExpr *obj = e->as.field.object;
    const char *name = e->as.field.name;
    char a[TYBUF];

    if (obj->kind == PLUM_EXPR_NAME && obj->symbol != NULL &&
        obj->symbol->kind == PLUM_SYM_MODULE) {
        return module_member(c, e);
    }

    /* str.from_code(65): a function of the type str, not of a value */
    if (obj->kind == PLUM_EXPR_NAME && obj->symbol != NULL &&
        obj->symbol->kind == PLUM_SYM_BUILTIN_TYPE && strcmp(obj->symbol->name, "str") == 0) {
        const PlumNativeFunction *fn = plum_native_function(&plum_module_str, name);
        obj->ty = c->t.unknown;
        if (fn == NULL || plum_native_takes_self(fn)) {
            plum_diag_error(c->diags, e->span, "E0415",
                            fn != NULL ? "'%s' is a method of a str value, like \"abc\".%s()"
                                       : "the type str has no function '%s'%s",
                            name, fn != NULL ? name : "; str.from_code(n) is the one there is");
            return c->t.error;
        }
        return native_type(c, fn, false);
    }

    /* Direction.North, Figure.Circle */
    if (obj->kind == PLUM_EXPR_NAME && obj->symbol != NULL && obj->symbol->kind == PLUM_SYM_KIND) {
        const PlumCase *cs = find_case(obj->symbol, name);
        if (cs == NULL) {
            plum_diag_error(c->diags, e->span, "E0415", "the kind '%s' has no case '%s'",
                            obj->symbol->name, name);
            return c->t.error;
        }
        obj->ty = c->t.unknown;
        return case_type(c, obj->symbol, cs);
    }

    PlumTy *t = check_expr(c, obj, NULL);
    if (plum_ty_is_loose(t)) {
        return c->t.unknown;
    }
    bool optional = false;
    if (t->kind == PLUM_TY_OPTIONAL) {
        if (!e->as.field.optional) {
            const char *n = name_of(obj);
            plum_diag_error(c->diags, obj->span, "E0408",
                            "%s%s%s may be none; write '?.%s' to skip it when it is none, or "
                            "check it first with 'if plant'",
                            n ? "'" : "this value", n ? n : "", n ? "'" : "", name);
            return c->t.error;
        }
        optional = true;
        t = t->as.elem;
    }

    PlumTy *result = NULL;
    if (isdigit((unsigned char)name[0])) {
        /* t.0: a tuple's item, by its number */
        if (t->kind != PLUM_TY_TUPLE) {
            plum_diag_error(c->diags, e->span, "E0432",
                            "only a tuple has numbered items, like 'pair.0'; %s has none",
                            tx(t, a));
            return c->t.error;
        }
        char *end = NULL;
        unsigned long long i = strtoull(name, &end, 10);
        if (i >= t->as.tuple.count) {
            plum_diag_error(c->diags, e->span, "E0432",
                            "%s has %zu items, numbered from 0; there is no item %s", tx(t, a),
                            t->as.tuple.count, name);
            return c->t.error;
        }
        result = t->as.tuple.items[i];
    } else if (t->kind == PLUM_TY_TREE || t->kind == PLUM_TY_TRAIT) {
        if (t->kind == PLUM_TY_TREE && is_builtin_error(t->as.decl) &&
            strcmp(name, "message") == 0) {
            result = c->t.str;
        } else {
            const PlumField *f = t->kind == PLUM_TY_TREE ? find_field(t->as.decl, name) : NULL;
            const PlumBranch *m = f == NULL ? find_method(t->as.decl, name, 0) : NULL;
            if (f == NULL && m == NULL && t->kind == PLUM_TY_TREE) {
                /* A user tree extending a built-in error also has message. */
                if (is_error_tree(t) && strcmp(name, "message") == 0) {
                    result = c->t.str;
                }
            }
            if ((f != NULL || m != NULL) && name[0] == '_' && !inside_tree(c, t->as.decl)) {
                plum_diag_error(c->diags, e->span, "E0423",
                                "'%s' is private to %s: names starting with '_' can only be "
                                "used in its methods",
                                name, tx(t, a));
                return c->t.error;
            }
            if (f != NULL) {
                result = from_syntax(c, f->type);
            } else if (m != NULL) {
                result = signature(c, m);
            } else if (result == NULL) {
                plum_diag_error(c->diags, e->span, "E0415", "'%s' has no field or method '%s'",
                                tx(t, a), name);
                return c->t.error;
            }
        }
    } else if (t->kind == PLUM_TY_TASK || t->kind == PLUM_TY_CHANNEL) {
        result = builtin_member(c, t, name);
        if (result == NULL) {
            plum_diag_error(c->diags, e->span, "E0415", "'%s' has no method '%s'", tx(t, a), name);
            return c->t.error;
        }
    } else if (optional && plum_ty_receiver(t) >= 0 && changes_in_place(t, name)) {
        /* A list, map or set is a value: ?. would change a copy (spec 3.3). */
        const char *n = name_of(obj);
        plum_diag_error(c->diags, e->span, "E0408",
                        "'?.' can't call %s(), which changes %s in place; unwrap it with "
                        "'if plant' and store the result back%s%s%s",
                        name, tx(t, a), n ? " in '" : "", n ? n : "", n ? "'" : "");
        return c->t.error;
    } else if (t->kind == PLUM_TY_LIST) {
        result = list_method(c, e, t, name);
        if (result == NULL) {
            return c->t.error;
        }
    } else if (t->kind == PLUM_TY_MAP || t->kind == PLUM_TY_SET) {
        result = table_method(c, e, t, name);
        if (result == NULL) {
            return c->t.error;
        }
    } else if (t->kind == PLUM_TY_DEQUE || t->kind == PLUM_TY_HEAP || t->kind == PLUM_TY_COUNTER) {
        result = collection_method(c, e, t, name);
        if (result == NULL) {
            return c->t.error;
        }
    } else if (t->kind == PLUM_TY_HANDLE) {
        const PlumNativeModule *m = plum_native_handle_methods(t->as.handle);
        const PlumNativeFunction *fn = m != NULL ? plum_native_function(m, name) : NULL;
        if (fn == NULL) {
            plum_diag_error(c->diags, e->span, "E0415", "%s has no method '%s'", t->as.handle,
                            name);
            return c->t.error;
        }
        result = native_type(c, fn, true);
    } else if (t->kind == PLUM_TY_JSON) {
        const PlumNativeFunction *fn = plum_native_function(&plum_module_json_value, name);
        if (fn == NULL) {
            plum_diag_error(c->diags, e->span, "E0415", "Json has no method '%s'", name);
            return c->t.error;
        }
        result = native_type(c, fn, true);
    } else if (t->kind == PLUM_TY_STR) {
        const PlumNativeFunction *fn = plum_native_function(&plum_module_str, name);
        if (fn != NULL && !plum_native_takes_self(fn)) {
            plum_diag_error(c->diags, e->span, "E0415",
                            "%s is called on the type, not on a value: str.%s(...)", name, name);
            return c->t.error;
        }
        if (fn == NULL && strcmp(name, "join") == 0) {
            join_hint(c, e);
            return c->t.error;
        }
        if (fn == NULL) {
            plum_diag_error(c->diags, e->span, "E0415", "str has no method '%s'%s", name,
                            strcmp(name, "reversed") == 0
                                ? "; a str never changes, so reverse() gives a new one"
                                : "");
            return c->t.error;
        }
        result = native_type(c, fn, true);
    } else if (plum_ty_is_loose(t)) {
        result = c->t.unknown;
    } else {
        char why[160];
        const char *reason = t->kind == PLUM_TY_NONE ? in_place_reason(obj, why, sizeof why) : NULL;
        plum_diag_error(c->diags, e->span, "E0415", "%s has no field or method '%s'%s%s", tx(t, a),
                        name, reason != NULL ? ": " : "", reason != NULL ? reason : "");
        return c->t.error;
    }
    return optional && !plum_ty_is_loose(result) ? plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, result)
                                                 : result;
}

/* Does a native result mention T: T, list[T] or T?? */
static bool mentions_type_param(const Checker *c, const PlumTy *t) {
    return t != NULL &&
           (t == c->type_param || ((t->kind == PLUM_TY_LIST || t->kind == PLUM_TY_OPTIONAL) &&
                                   t->as.elem == c->type_param));
}

/* What T stands for in a call of a native function: the item type of the
 * argument given for its list[T] parameter. */
static PlumTy *type_param_of(Checker *c, const PlumExpr *call, const PlumTy *f) {
    size_t positional = 0;
    for (size_t i = 0; i < call->as.call.arg_count; i++) {
        const PlumArg *arg = &call->as.call.args[i];
        size_t k = positional;
        for (size_t p = 0; arg->name != NULL && p < f->as.func.param_count; p++) {
            if (f->as.func.params[p].name == arg->name) {
                k = p;
            }
        }
        if (arg->name == NULL) {
            positional++;
        }
        const PlumTy *pt = k < f->as.func.param_count ? f->as.func.params[k].ty : NULL;
        const PlumTy *at = arg->value->ty;
        if (pt != NULL && pt->kind == PLUM_TY_LIST && pt->as.elem == c->type_param && at != NULL &&
            at->kind == PLUM_TY_LIST) {
            return at->as.elem;
        }
    }
    return c->t.unknown;
}

static PlumTy *with_type_param(Checker *c, PlumTy *t, PlumTy *param) {
    return t == c->type_param ? param : plum_ty_wrap(&c->t, t->kind, param);
}

/*
 * Match a call's arguments to parameters: positional first, then named,
 * then defaults. Reports missing, extra and mistyped arguments.
 */
static void check_args(Checker *c, const PlumExpr *call, const char *what,
                       const PlumTyParam *params, size_t count) {
    bool given[PLUM_MAX_PARAMS] = {false};
    size_t n_args = call->as.call.arg_count;
    size_t positional = 0;
    if (count > PLUM_MAX_PARAMS) {
        count = PLUM_MAX_PARAMS; /* a tree with too many fields: E0429 says so */
    }

    for (size_t i = 0; i < n_args; i++) {
        PlumArg *arg = &call->as.call.args[i];
        size_t slot = count;
        if (arg->name == NULL) {
            slot = positional++;
            if (slot >= count) {
                plum_diag_error(c->diags, arg->span, "E0406",
                                "%s takes %zu argument%s, but %zu were given", what, count,
                                count == 1 ? "" : "s", n_args);
                check_expr(c, arg->value, NULL);
                continue;
            }
        } else {
            for (size_t k = 0; k < count; k++) {
                if (params[k].name == arg->name) {
                    slot = k;
                }
            }
            if (slot == count) {
                plum_diag_error(c->diags, arg->span, "E0407", "%s has no parameter named '%s'",
                                what, arg->name);
                check_expr(c, arg->value, NULL);
                continue;
            }
            if (given[slot]) {
                plum_diag_error(c->diags, arg->span, "E0407", "'%s' is given twice", arg->name);
            }
        }
        given[slot] = true;
        /* a native's list[num] or list[T] keeps the argument's own type: [1, 2] is a list[int] */
        const PlumTy *pt = params[slot].ty;
        bool nums = pt == c->num_list;
        bool generic = pt->kind == PLUM_TY_LIST && pt->as.elem == c->type_param;
        PlumTy *t = check_expr(c, arg->value, nums || generic ? NULL : params[slot].ty);
        if (nums && t->kind == PLUM_TY_LIST &&
            (plum_ty_is_numeric(t->as.elem) || plum_ty_is_loose(t->as.elem))) {
            continue; /* a native list[num] takes a list of any numbers */
        }
        if (nums && !plum_ty_is_loose(t)) {
            char b[TYBUF];
            plum_diag_error(c->diags, arg->value->span, "E0402",
                            "'%s' expects a list of numbers, found %s", params[slot].name,
                            tx(t, b));
            continue;
        }
        if (generic && !plum_ty_is_loose(t) && t->kind != PLUM_TY_LIST) {
            char b[TYBUF];
            plum_diag_error(c->diags, arg->value->span, "E0402", "'%s' expects a list, found %s",
                            params[slot].name, tx(t, b));
            continue;
        }
        if (!plum_ty_assignable(t, params[slot].ty)) {
            char a[TYBUF], b[TYBUF];
            if (params[slot].name != NULL && !plum_ty_is_loose(t)) {
                plum_diag_error(
                    c->diags, arg->value->span, t->kind == PLUM_TY_OPTIONAL ? "E0408" : "E0402",
                    "'%s' expects %s, found %s%s", params[slot].name, tx(params[slot].ty, a),
                    tx(t, b), t->kind == PLUM_TY_OPTIONAL ? "; use '?\?' for a default" : "");
            } else {
                mismatch(c, arg->value->span, params[slot].ty, t);
            }
        }
    }

    for (size_t k = 0; k < count; k++) {
        if (!given[k] && !params[k].has_default) {
            if (params[k].name != NULL) {
                plum_diag_error(c->diags, call->span, "E0406", "%s is missing the argument '%s'",
                                what, params[k].name);
            } else {
                plum_diag_error(c->diags, call->span, "E0406",
                                "%s takes %zu argument%s, but %zu were given", what, count,
                                count == 1 ? "" : "s", n_args);
            }
            return;
        }
    }
}

static void args_loose(Checker *c, PlumExpr *call) {
    for (size_t i = 0; i < call->as.call.arg_count; i++) {
        check_expr(c, call->as.call.args[i].value, NULL);
    }
}

/* drop, ask, len, type_of, assert, exit */
static PlumTy *call_builtin_func(Checker *c, PlumExpr *call, const char *name) {
    size_t n = call->as.call.arg_count;
    PlumArg *args = call->as.call.args;
    for (size_t i = 0; i < n; i++) {
        if (args[i].name != NULL && strcmp(name, "ask") != 0 && strcmp(name, "assert") != 0 &&
            strcmp(name, "exit") != 0) {
            plum_diag_error(c->diags, args[i].span, "E0407", "%s() takes no named arguments", name);
        }
    }
    if (strcmp(name, "drop") == 0 || strcmp(name, "type_of") == 0) {
        args_loose(c, call);
        for (size_t i = 0; strcmp(name, "drop") == 0 && i < n; i++) {
            /* drop(xs.sort()) prints "none": almost never what was meant */
            const PlumExpr *v = args[i].value;
            if (v->kind == PLUM_EXPR_CALL && v->ty != NULL && v->ty->kind == PLUM_TY_NONE) {
                char why[160];
                const char *reason = in_place_reason(v, why, sizeof why);
                const char *callee = name_of(v->as.call.callee);
                if (reason != NULL) {
                    plum_diag_warning(c->diags, v->span, "W0401", "drop prints none here: %s",
                                      reason);
                } else {
                    plum_diag_warning(
                        c->diags, v->span, "W0401", "drop prints none here: %s%s%s gives no value",
                        callee != NULL ? "'" : "", callee != NULL ? callee : "this call",
                        callee != NULL ? "'" : "");
                }
            }
        }
        if (strcmp(name, "type_of") == 0 && n != 1) {
            plum_diag_error(c->diags, call->span, "E0406", "type_of() takes 1 argument");
        }
        return strcmp(name, "drop") == 0 ? c->t.none : c->t.str;
    }
    if (strcmp(name, "len") == 0) {
        if (n != 1) {
            plum_diag_error(c->diags, call->span, "E0406",
                            "len() takes 1 argument, but %zu were given", n);
            args_loose(c, call);
            return c->t.integer;
        }
        PlumTy *t = check_expr(c, args[0].value, NULL);
        if (!plum_ty_is_loose(t) && t->kind != PLUM_TY_STR && plum_ty_receiver(t) < 0) {
            char a[TYBUF];
            plum_diag_error(
                c->diags, args[0].value->span, t->kind == PLUM_TY_OPTIONAL ? "E0408" : "E0402",
                "len() needs a str, list, map, set, deque, heap or counter, found %s", tx(t, a));
        }
        return c->t.integer;
    }
    PlumTyParam p[2];
    memset(p, 0, sizeof p);
    if (strcmp(name, "ask") == 0) {
        p[0] = (PlumTyParam){plum_intern_cstr(c->names, "prompt"), c->t.str, true};
        check_args(c, call, "ask()", p, 1);
        return plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, c->t.str);
    }
    if (strcmp(name, "assert") == 0) {
        p[0] = (PlumTyParam){plum_intern_cstr(c->names, "condition"), c->t.boolean, false};
        p[1] = (PlumTyParam){plum_intern_cstr(c->names, "message"), c->t.str, true};
        check_args(c, call, "assert()", p, 2);
        return c->t.none;
    }
    /* exit */
    p[0] = (PlumTyParam){plum_intern_cstr(c->names, "code"), c->t.integer, true};
    check_args(c, call, "exit()", p, 1);
    return c->t.never; /* the program ends here */
}

/* deque, heap or counter: the kind of type the name makes, or ERROR. */
static PlumTyKind collection_kind(const char *name) {
    return strcmp(name, "deque") == 0     ? PLUM_TY_DEQUE
           : strcmp(name, "heap") == 0    ? PLUM_TY_HEAP
           : strcmp(name, "counter") == 0 ? PLUM_TY_COUNTER
                                          : PLUM_TY_ERROR;
}

static const char *collection_name(PlumTyKind kind) {
    return kind == PLUM_TY_DEQUE ? "deque" : kind == PLUM_TY_HEAP ? "heap" : "counter";
}

/* Can a deque, heap or counter hold `item`? A heap without a key orders
 * its items, a counter counts values that can be map keys. */
static void check_collection_items(Checker *c, PlumTyKind kind, PlumTy *item, bool keyed,
                                   PlumSpan span) {
    char a[TYBUF];
    if (plum_ty_is_loose(item)) {
        return;
    }
    if (kind == PLUM_TY_HEAP && !keyed && !plum_ty_ordered(item)) {
        plum_diag_error(c->diags, span, "E0414",
                        "a heap without a key orders its items, so they must be numbers, strings "
                        "or tuples of them, not %s; give it a key to order them by, like "
                        "heap[%s](key: (x) => ...)",
                        tx(item, a), a);
    } else if (kind == PLUM_TY_COUNTER && !plum_ty_hashable(item)) {
        plum_diag_error(c->diags, span, "E0414",
                        "a counter can't count %s; its values are int, str, bool, byte, a kind, "
                        "or a tuple of them",
                        tx(item, a));
    }
}

/* heap(key: f): f takes an item and gives what the heap orders by. */
static void check_heap_key(Checker *c, PlumExpr *fn, PlumTy *item) {
    char a[TYBUF], b[TYBUF];
    PlumTy *f = check_expr(c, fn, method_type(c, c->t.unknown, "item", item, false, NULL, NULL));
    if (plum_ty_is_loose(f)) {
        return;
    }
    if (f->kind != PLUM_TY_FUNC || f->as.func.param_count != 1) {
        plum_diag_error(c->diags, fn->span, "E0402",
                        "a heap's key is a function of one item, like (x) => x.priority; this "
                        "is %s",
                        tx(f, a));
        return;
    }
    if (!plum_ty_assignable(item, f->as.func.params[0].ty)) {
        plum_diag_error(c->diags, fn->span, "E0402",
                        "the heap's key takes %s, but the heap holds %s",
                        tx(f->as.func.params[0].ty, a), tx(item, b));
        return;
    }
    if (!plum_ty_ordered(f->as.func.result)) {
        plum_diag_error(
            c->diags, fn->span, "E0415",
            "a heap orders by numbers, strings or tuples of them, but this key gives %s",
            tx(f->as.func.result, a));
    }
}

/* Is argument `i` of `call` the heap's `key: f`? */
static bool is_key_arg(const PlumExpr *call, size_t i) {
    const char *name = call->as.call.args[i].name;
    return name != NULL && strcmp(name, "key") == 0;
}

/* deque(xs), heap(xs), counter(xs): a list's items; deque(), heap(),
 * counter() and heap(key: f): empty, their type from context like set(). */
static PlumTy *call_collection(Checker *c, PlumExpr *call, PlumTyKind kind, PlumTy *expected) {
    const char *name = collection_name(kind);
    size_t n = call->as.call.arg_count;
    char a[TYBUF];
    PlumTy *want = expected;
    if (want != NULL && want->kind == PLUM_TY_OPTIONAL) {
        want = want->as.elem;
    }
    if (want != NULL && want->kind != kind) {
        want = NULL;
    }
    bool keyed = kind == PLUM_TY_HEAP && n == 1 && is_key_arg(call, 0);
    if (n == 0 || keyed) {
        if (want == NULL) {
            plum_diag_error(c->diags, call->span, "E0409",
                            "can't tell what this empty %s holds; give the type, like 'plant x: "
                            "%s[int] = %s()', or write %s[int]()",
                            name, name, name, name);
            args_loose(c, call);
            return c->t.error;
        }
        if (keyed) {
            check_heap_key(c, call->as.call.args[0].value, want->as.elem);
        }
        check_collection_items(c, kind, want->as.elem, keyed, call->span);
        return want;
    }
    if (n != 1 || call->as.call.args[0].name != NULL) {
        plum_diag_error(c->diags, call->span, "E0406", "%s() takes a list, or nothing%s", name,
                        kind == PLUM_TY_HEAP ? "; to order a list's items by a key, push them "
                                               "into heap[T](key: f)"
                                             : "");
        args_loose(c, call);
        return plum_ty_wrap(&c->t, kind, c->t.unknown);
    }
    PlumExpr *arg = call->as.call.args[0].value;
    PlumTy *t =
        check_expr(c, arg, want != NULL ? plum_ty_wrap(&c->t, PLUM_TY_LIST, want->as.elem) : NULL);
    if (t->kind != PLUM_TY_LIST) {
        if (!plum_ty_is_loose(t)) {
            plum_diag_error(c->diags, arg->span, "E0416", "%s() makes a %s from a list, not %s",
                            name, name, tx(t, a));
        }
        return plum_ty_wrap(&c->t, kind, c->t.unknown);
    }
    check_collection_items(c, kind, t->as.elem, false, arg->span);
    return plum_ty_wrap(&c->t, kind, t->as.elem);
}

/* int(x), float(x), str(x), byte(x), set(list) */
static PlumTy *call_conversion(Checker *c, PlumExpr *call, PlumSymbol *type, PlumTy *expected) {
    const char *name = type->name;
    size_t n = call->as.call.arg_count;
    if (collection_kind(name) != PLUM_TY_ERROR) {
        return call_collection(c, call, collection_kind(name), expected);
    }
    if (strcmp(name, "set") == 0 && n == 0) {
        /* set(): an empty set, its type from context like [] (spec 3.4) */
        if (expected != NULL && expected->kind == PLUM_TY_SET) {
            return expected;
        }
        if (expected != NULL && expected->kind == PLUM_TY_OPTIONAL &&
            expected->as.elem->kind == PLUM_TY_SET) {
            return expected->as.elem;
        }
        plum_diag_error(c->diags, call->span, "E0409",
                        "can't tell what this empty set holds; give the type, like 'plant s: "
                        "set[int] = set()', or write set[int]()");
        return c->t.error;
    }
    if (n != 1 || call->as.call.args[0].name != NULL) {
        plum_diag_error(c->diags, call->span, "E0406", "%s() takes 1 argument", name);
        args_loose(c, call);
        return builtin_named(c, name) != NULL ? builtin_named(c, name) : c->t.error;
    }
    PlumExpr *arg = call->as.call.args[0].value;
    char a[TYBUF];
    if (strcmp(name, "list") == 0) {
        /* list(0..n): the numbers of a range */
        if (arg->kind != PLUM_EXPR_RANGE) {
            PlumTy *t = check_expr(c, arg, NULL);
            if (!plum_ty_is_loose(t)) {
                plum_diag_error(c->diags, arg->span, "E0416",
                                "list() makes a list of the numbers of a range, like list(0..n), "
                                "not of %s",
                                tx(t, a));
            }
            return plum_ty_wrap(&c->t, PLUM_TY_LIST, c->t.integer);
        }
        c->range_ok = arg;
        c->step_ok = arg;
        check_expr(c, arg, NULL);
        return plum_ty_wrap(&c->t, PLUM_TY_LIST, c->t.integer);
    }
    PlumTy *want = NULL; /* set([]) takes its item type from context */
    if (strcmp(name, "set") == 0 && expected != NULL && expected->kind == PLUM_TY_SET) {
        want = plum_ty_wrap(&c->t, PLUM_TY_LIST, expected->as.elem);
    }
    PlumTy *t = check_expr(c, arg, want);
    if (strcmp(name, "set") == 0) {
        if (t->kind == PLUM_TY_LIST) {
            return plum_ty_wrap(&c->t, PLUM_TY_SET, t->as.elem);
        }
        if (!plum_ty_is_loose(t)) {
            plum_diag_error(c->diags, arg->span, "E0416", "set() makes a set from a list, not a %s",
                            tx(t, a));
        }
        return plum_ty_wrap(&c->t, PLUM_TY_SET, c->t.unknown);
    }
    PlumTy *target = builtin_named(c, name);
    if (target == NULL || target->kind == PLUM_TY_NONE || target->kind == PLUM_TY_BOOL) {
        if (target != NULL && target->kind == PLUM_TY_BOOL) {
            plum_diag_error(c->diags, call->span, "E0416",
                            "bool(...) is not allowed; write the comparison you mean, like "
                            "'x != 0' or 'len(s) > 0'");
            return c->t.boolean;
        }
        plum_diag_error(c->diags, call->span, "E0405", "'%s' is a type and can't be called", name);
        return c->t.error;
    }
    if (plum_ty_is_loose(t) || target->kind == PLUM_TY_STR) {
        return target; /* str(x) works on every value */
    }
    bool ok = false;
    switch (target->kind) {
    case PLUM_TY_INT:
        ok = plum_ty_is_numeric(t) || t->kind == PLUM_TY_STR;
        break;
    case PLUM_TY_FLOAT:
        ok = plum_ty_is_numeric(t) || t->kind == PLUM_TY_STR;
        break;
    case PLUM_TY_BYTE:
        ok = t->kind == PLUM_TY_INT || t->kind == PLUM_TY_BYTE;
        break;
    default:
        break;
    }
    if (!ok) {
        plum_diag_error(c->diags, arg->span, t->kind == PLUM_TY_OPTIONAL ? "E0408" : "E0416",
                        "%s() can't convert %s%s", name, tx(t, a),
                        t->kind == PLUM_TY_OPTIONAL ? "; it may be none, so use '?\?' first" : "");
    }
    return target;
}

/*
 * Code may set a tree's private fields (spec 9.4) only in the module that
 * declares them, or in the methods of their tree and the trees extending
 * it; the same places that may write `x._field` in a method.
 */
static bool may_set_private(const Checker *c, const PlumSymbol *owner) {
    return owner->home == c->home || inside_tree(c, owner);
}

/*
 * The generated constructor of `tree`, outside the module that declares
 * its private fields: an argument may not fill one, by position or by
 * name (E0423), and one without a default makes the call impossible.
 * Reports and returns false when the call breaks this.
 */
static bool may_construct(Checker *c, const PlumExpr *call, PlumSymbol *tree, const char *what) {
    PlumSymbol *chain[32];
    size_t depth = 0;
    for (PlumSymbol *t = tree; t != NULL && depth < 32; t = parent_tree(t)) {
        chain[depth++] = t;
    }
    /* The fields in the constructor's order, with the tree declaring each. */
    const PlumField *fields[PLUM_MAX_PARAMS];
    const PlumSymbol *owners[PLUM_MAX_PARAMS];
    size_t count = 0;
    for (size_t d = depth; d > 0; d--) {
        const PlumStmt *s = chain[d - 1]->decl;
        if (s == NULL) {
            if (count < PLUM_MAX_PARAMS) {
                fields[count] = NULL; /* message, of a built-in error */
                owners[count++] = chain[d - 1];
            }
            continue;
        }
        for (size_t i = 0; i < s->as.tree.field_count && count < PLUM_MAX_PARAMS; i++) {
            fields[count] = &s->as.tree.fields[i];
            owners[count++] = chain[d - 1];
        }
    }
    bool ok = true;
    size_t positional = 0;
    for (size_t i = 0; i < call->as.call.arg_count; i++) {
        const PlumArg *arg = &call->as.call.args[i];
        size_t slot = count;
        if (arg->name == NULL) {
            slot = positional++;
        } else {
            for (size_t k = 0; k < count; k++) {
                if (fields[k] != NULL && fields[k]->name == arg->name) {
                    slot = k;
                }
            }
        }
        if (slot >= count || fields[slot] == NULL || fields[slot]->name[0] != '_' ||
            may_set_private(c, owners[slot])) {
            continue;
        }
        plum_diag_error(c->diags, arg->span, "E0423",
                        "'%s' is private to %s: only code in its module can set it, so %s "
                        "can't be given it here",
                        fields[slot]->name, owners[slot]->name, what);
        ok = false;
    }
    if (!ok) {
        return false;
    }
    for (size_t k = 0; k < count; k++) {
        if (fields[k] != NULL && fields[k]->name[0] == '_' && fields[k]->fallback == NULL &&
            !may_set_private(c, owners[k])) {
            plum_diag_error(c->diags, call->span, "E0423",
                            "%s can't be called here: its private field '%s' has no default, "
                            "and only code in %s's module can set it; that module can give "
                            "%s an init, or a function that makes one",
                            what, fields[k]->name, owners[k]->name, tree->name);
            return false;
        }
    }
    return true;
}

/* Tree(...): the fields in order (or init's parameters), named or not. */
static PlumTy *call_constructor(Checker *c, PlumExpr *call, PlumSymbol *tree) {
    PlumTy *object = plum_ty_named(&c->t, PLUM_TY_TREE, tree);
    char what[96];
    snprintf(what, sizeof what, "%s(...)", tree->name);
    if (is_builtin_error(tree)) {
        PlumTyParam p = {plum_intern_cstr(c->names, "message"), c->t.str, true};
        check_args(c, call, what, &p, 1);
        return object;
    }
    const PlumBranch *init = find_method(tree, plum_intern_cstr(c->names, "init"), 0);
    if (init != NULL) {
        PlumTy *sig = signature(c, init);
        check_args(c, call, what, sig->as.func.params, sig->as.func.param_count);
        return object;
    }
    /* The generated constructor: every field, parents' first. */
    if (!may_construct(c, call, tree, what)) {
        args_loose(c, call);
        return object;
    }
    PlumSymbol *chain[32];
    size_t depth = 0;
    for (PlumSymbol *t = tree; t != NULL && depth < 32; t = parent_tree(t)) {
        chain[depth++] = t;
    }
    PLUM_ARRAY(PlumTyParam) params = {0};
    for (size_t d = depth; d > 0; d--) {
        const PlumStmt *s = chain[d - 1]->decl;
        if (s == NULL) {
            /* extends a built-in error: it starts with message */
            PlumTyParam p = {plum_intern_cstr(c->names, "message"), c->t.str, true};
            plum_array_push(&params, p);
            continue;
        }
        for (size_t i = 0; i < s->as.tree.field_count; i++) {
            const PlumField *f = &s->as.tree.fields[i];
            PlumTyParam p = {f->name, from_syntax(c, f->type), f->fallback != NULL};
            plum_array_push(&params, p);
        }
    }
    check_args(c, call, what, params.items, params.len);
    plum_array_free(&params);
    return object;
}

/*
 * map, reduce, sorted_by, max_by and min_by on a list: their result depends on the
 * function given, so they are checked here. Returns NULL for any other call.
 */
static PlumTy *check_higher_order(Checker *c, PlumExpr *e) {
    PlumExpr *callee = e->as.call.callee;
    if (callee->kind != PLUM_EXPR_FIELD) {
        return NULL;
    }
    bool optional = callee->as.field.optional; /* xs?.map(f): none when xs is none */
    const char *name = callee->as.field.name;
    bool map = strcmp(name, "map") == 0, reduce = strcmp(name, "reduce") == 0,
         sorted_by = strcmp(name, "sorted_by") == 0,
         extreme_by = strcmp(name, "max_by") == 0 || strcmp(name, "min_by") == 0;
    if (!map && !reduce && !sorted_by && !extreme_by) {
        return NULL;
    }
    PlumTy *list = check_expr(c, callee->as.field.object, NULL);
    if (optional && list->kind == PLUM_TY_OPTIONAL) {
        list = list->as.elem;
    }
    if (list->kind != PLUM_TY_LIST) {
        return NULL; /* reported (or not a list): the general path takes over */
    }
    PlumTy *elem = list->as.elem;
    size_t want = reduce ? 2 : 1;
    char a[TYBUF], b[TYBUF];
    if (e->as.call.arg_count != want) {
        plum_diag_error(c->diags, e->span, "E0406", "%s() takes %zu argument%s", name, want,
                        want == 1 ? "" : "s");
        return c->t.error;
    }
    for (size_t i = 0; i < want; i++) {
        if (e->as.call.args[i].name != NULL) {
            plum_diag_error(c->diags, e->as.call.args[i].span, "E0407",
                            "%s() takes its arguments in order, without names", name);
        }
    }
    PlumExpr *fn = e->as.call.args[0].value;
    PlumTy *acc = NULL;
    if (reduce) {
        /* reduce(f, initial): the initial value's type is what f returns */
        acc = check_expr(c, e->as.call.args[1].value, NULL);
    }
    PlumTy *want_fn = reduce ? method_type(c, acc, "total", acc, false, "item", elem)
                             : method_type(c, c->t.unknown, "item", elem, false, NULL, NULL);
    PlumTy *f = check_expr(c, fn, want_fn);
    PlumTy *result = c->t.unknown;
    if (!plum_ty_is_loose(f)) {
        if (f->kind != PLUM_TY_FUNC) {
            plum_diag_error(c->diags, fn->span, "E0402", "%s() needs a function, found %s", name,
                            tx(f, a));
            return c->t.error;
        }
        size_t params = f->as.func.param_count;
        if (params != (reduce ? 2u : 1u)) {
            plum_diag_error(c->diags, fn->span, "E0402",
                            "%s() needs a function of %s, but this one takes %zu parameter%s", name,
                            reduce ? "two values, (total, item)" : "one item", params,
                            params == 1 ? "" : "s");
            return c->t.error;
        }
        /* an annotated parameter must take the list's items */
        PlumTy *item_param = f->as.func.params[params - 1].ty;
        if (!plum_ty_assignable(elem, item_param)) {
            plum_diag_error(c->diags, fn->span, "E0402",
                            "%s()'s function takes %s, but the list holds %s", name,
                            tx(item_param, a), tx(elem, b));
            return c->t.error;
        }
        result = f->as.func.result;
    }
    PlumTy *out;
    if (map) {
        out = plum_ty_wrap(&c->t, PLUM_TY_LIST, result);
    } else if (reduce) {
        if (!plum_ty_assignable(result, acc)) {
            plum_diag_error(c->diags, fn->span, "E0402",
                            "reduce()'s function must return %s, like its initial value, but "
                            "returns %s",
                            tx(acc, a), tx(result, b));
        }
        out = acc;
    } else {
        if (!plum_ty_ordered(result)) {
            plum_diag_error(c->diags, fn->span, "E0415",
                            "%s() orders by numbers, strings or tuples of them, but this key "
                            "gives %s",
                            name, tx(result, a));
        }
        out = extreme_by ? plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, elem) : list;
    }
    /* The compiler reads the call's parameter count from the callee's type. */
    callee->ty = reduce ? method_type(c, out, "f", f, false, "initial", acc)
                        : method_type(c, out, "f", f, false, NULL, NULL);
    return optional ? plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, out) : out;
}

static bool is_int_like(const PlumTy *t);
static void check_not_negative(Checker *c, const PlumExpr *index, const PlumTy *what);

/*
 * Is the callee `x?.name`, where `x` may be none but what `name` gives on a
 * real `x` is a function that is always there: a method, or a field of a
 * plain function type? Only then does `?.` make the call none-safe; a
 * field that itself holds an optional function may be none either way.
 */
static bool optional_call(Checker *c, const PlumExpr *callee) {
    if (callee->kind != PLUM_EXPR_FIELD || !callee->as.field.optional) {
        return false;
    }
    const PlumTy *obj = callee->as.field.object->ty;
    if (obj != NULL && obj->kind == PLUM_TY_OPTIONAL) {
        obj = obj->as.elem;
    }
    if (obj != NULL && obj->kind == PLUM_TY_TREE) {
        const PlumField *f = find_field(obj->as.decl, callee->as.field.name);
        if (f != NULL) {
            return f->type != NULL && from_syntax(c, f->type)->kind != PLUM_TY_OPTIONAL;
        }
    }
    return true;
}

/* A type written where an expression goes, `int` or `list[str]` in
 * `set[int]()`. */
static PlumTy *type_from_expr(Checker *c, const PlumExpr *e) {
    if (e->kind == PLUM_EXPR_NAME && e->symbol != NULL) {
        return named_type(c, e->symbol, NULL, 0, e->span);
    }
    if (e->kind == PLUM_EXPR_INDEX && e->as.index.object->kind == PLUM_EXPR_NAME &&
        e->as.index.object->symbol != NULL) {
        PlumTy *arg = type_from_expr(c, e->as.index.index);
        return named_type(c, e->as.index.object->symbol, &arg, 1, e->span);
    }
    if (e->kind == PLUM_EXPR_TUPLE && e->as.list.count >= 2) {
        size_t n = e->as.list.count;
        PlumTy **items = plum_arena_alloc_zeroed(c->arena, n * sizeof(PlumTy *));
        for (size_t i = 0; i < n; i++) {
            items[i] = type_from_expr(c, e->as.list.items[i]);
        }
        return plum_ty_tuple(&c->t, items, n);
    }
    plum_diag_error(c->diags, e->span, "E0414", "write a type here, like set[int]() or set[str]()");
    return c->t.error;
}

static PlumTy *check_call(Checker *c, PlumExpr *e, PlumTy *expected) {
    PlumExpr *callee = e->as.call.callee;
    PlumSymbol *sym = callee->kind == PLUM_EXPR_NAME ? callee->symbol : NULL;
    char a[TYBUF];
    PlumTy *higher = check_higher_order(c, e);
    if (higher != NULL) {
        return higher;
    }

    if (sym != NULL) {
        switch (sym->kind) {
        case PLUM_SYM_BUILTIN_FUNC:
            callee->ty = c->t.unknown;
            return call_builtin_func(c, e, sym->name);
        case PLUM_SYM_BUILTIN_TYPE:
            callee->ty = c->t.unknown;
            return call_conversion(c, e, sym, expected);
        case PLUM_SYM_TREE:
            callee->ty = c->t.unknown;
            return call_constructor(c, e, sym);
        case PLUM_SYM_TRAIT:
        case PLUM_SYM_KIND:
            plum_diag_error(c->diags, callee->span, "E0405", "'%s' is %s and can't be called; %s",
                            sym->name, plum_symbol_kind_text(sym->kind),
                            sym->kind == PLUM_SYM_TRAIT ? "create a tree that implements it"
                                                        : "use one of its cases, like Kind.Case");
            args_loose(c, e);
            return c->t.error;
        default:
            break;
        }
    }

    /* set[int](): an empty set of that type */
    if (callee->kind == PLUM_EXPR_INDEX && callee->as.index.object->kind == PLUM_EXPR_NAME &&
        callee->as.index.object->symbol != NULL &&
        callee->as.index.object->symbol->kind == PLUM_SYM_BUILTIN_TYPE &&
        strcmp(callee->as.index.object->symbol->name, "set") == 0) {
        PlumTy *elem = type_from_expr(c, callee->as.index.index);
        callee->ty = c->t.unknown;
        if (e->as.call.arg_count > 0) {
            plum_diag_error(c->diags, e->span, "E0406",
                            "set[T]() makes an empty set and takes no arguments; for a set of a "
                            "list's items write set(xs)");
            args_loose(c, e);
        }
        if (!plum_ty_is_loose(elem) && !plum_ty_hashable(elem)) {
            char held[TYBUF];
            plum_diag_error(c->diags, callee->as.index.index->span, "E0414",
                            "a set can't hold %s; its items are int, str, bool, byte, a kind, or "
                            "a tuple of them",
                            tx(elem, held));
        }
        return plum_ty_wrap(&c->t, PLUM_TY_SET, elem);
    }

    /* deque[int](), heap[int](), heap[Job](key: f), counter[str]() */
    if (callee->kind == PLUM_EXPR_INDEX && callee->as.index.object->kind == PLUM_EXPR_NAME &&
        callee->as.index.object->symbol != NULL &&
        callee->as.index.object->symbol->kind == PLUM_SYM_BUILTIN_TYPE &&
        collection_kind(callee->as.index.object->symbol->name) != PLUM_TY_ERROR) {
        PlumTyKind kind = collection_kind(callee->as.index.object->symbol->name);
        const char *name = collection_name(kind);
        PlumTy *item = type_from_expr(c, callee->as.index.index);
        callee->ty = c->t.unknown;
        size_t n = e->as.call.arg_count;
        bool keyed = kind == PLUM_TY_HEAP && n == 1 && is_key_arg(e, 0);
        if (n > 0 && !keyed) {
            plum_diag_error(c->diags, e->span, "E0406",
                            "%s[T]() makes an empty %s and takes no arguments%s; for a %s of a "
                            "list's items write %s(xs)",
                            name, name, kind == PLUM_TY_HEAP ? " but a key, heap[T](key: f)" : "",
                            name, name);
            args_loose(c, e);
        }
        if (keyed) {
            check_heap_key(c, e->as.call.args[0].value, item);
        }
        check_collection_items(c, kind, item, keyed, callee->as.index.index->span);
        return plum_ty_wrap(&c->t, kind, item);
    }

    /* Channel[int]() */
    if (callee->kind == PLUM_EXPR_INDEX && callee->as.index.object->kind == PLUM_EXPR_NAME &&
        callee->as.index.object->symbol != NULL &&
        callee->as.index.object->symbol->kind == PLUM_SYM_BUILTIN_TYPE &&
        strcmp(callee->as.index.object->symbol->name, "Channel") == 0) {
        PlumTy *elem = c->t.error;
        if (callee->as.index.type != NULL) {
            elem = from_syntax(c, callee->as.index.type);
        } else {
            check_expr(c, callee->as.index.index, NULL);
        }
        callee->ty = c->t.unknown;
        PlumTyParam capacity = {plum_intern_cstr(c->names, "capacity"), c->t.integer, true};
        check_args(c, e, "Channel(...)", &capacity, 1);
        return plum_ty_wrap(&c->t, PLUM_TY_CHANNEL, elem);
    }

    const PlumExpr *outer_call = c->calling;
    c->calling = e;
    PlumTy *f = check_expr(c, callee, NULL);
    c->calling = outer_call;
    if (plum_ty_is_loose(f)) {
        args_loose(c, e);
        return c->t.unknown;
    }
    if (f->kind == PLUM_TY_OPTIONAL && f->as.elem->kind == PLUM_TY_FUNC &&
        !optional_call(c, callee)) {
        /* f(x) where f may be none: as for any value that may be none */
        if (callee->kind == PLUM_EXPR_NAME && callee->symbol != NULL) {
            const char *n = callee->symbol->name;
            plum_diag_error(c->diags, callee->span, "E0408",
                            "'%s' may be none, so it can't be called; check it first with 'if "
                            "plant', like 'if plant g = %s { g(...) }'",
                            n, n);
        } else {
            plum_diag_error(c->diags, callee->span, "E0408",
                            "this function may be none, so it can't be called; check it first "
                            "with 'if plant'");
        }
        args_loose(c, e);
        return c->t.error;
    }
    if (f->kind == PLUM_TY_OPTIONAL && f->as.elem->kind == PLUM_TY_FUNC) {
        /* x?.method(): the call happens only when x is not none */
        PlumTy *inner = f->as.elem;
        const char *n = name_of(callee);
        check_args(c, e, n ? n : "this function", inner->as.func.params,
                   inner->as.func.param_count);
        return plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, inner->as.func.result);
    }
    if (f->kind != PLUM_TY_FUNC) {
        plum_diag_error(c->diags, callee->span, "E0405", "this is %s, not a function", tx(f, a));
        args_loose(c, e);
        return c->t.error;
    }
    char what[96];
    const char *n = name_of(callee);
    snprintf(what, sizeof what, n ? "'%s'" : "%s", n ? n : "this function");
    check_args(c, e, what, f->as.func.params, f->as.func.param_count);
    bool method;
    const PlumNativeFunction *native = plum_callee_native(callee, &method);
    if (native != NULL && native == plum_native_function(&plum_module_json_value, "at") &&
        e->as.call.arg_count == 1) {
        check_not_negative(c, e->as.call.args[0].value, c->t.json);
    }
    if (native != NULL && mentions_type_param(c, f->as.func.result)) {
        return with_type_param(c, f->as.func.result, type_param_of(c, e, f));
    }
    if (native != NULL && plum_native_result_is_num(native)) {
        /* num: an int when every num argument is an int */
        bool ints = true;
        size_t positional = 0;
        for (size_t i = 0; i < e->as.call.arg_count; i++) {
            const PlumArg *arg = &e->as.call.args[i];
            size_t k = positional;
            for (size_t p = 0; arg->name != NULL && p < f->as.func.param_count; p++) {
                if (f->as.func.params[p].name == arg->name) {
                    k = p;
                }
            }
            if (arg->name == NULL) {
                positional++;
            }
            if (plum_native_param_is_num(native, k + (method ? 1 : 0)) && arg->value->ty != NULL &&
                !is_int_like(arg->value->ty)) {
                ints = false;
            }
            const PlumTy *at = arg->value->ty;
            if (k < f->as.func.param_count && f->as.func.params[k].ty == c->num_list &&
                at != NULL && at->kind == PLUM_TY_LIST && !is_int_like(at->as.elem)) {
                ints = false; /* stats.mode([1.5]) is a float, stats.mode([1]) an int */
            }
        }
        return ints ? c->t.integer : c->t.floating;
    }
    return f->as.func.result != NULL ? f->as.func.result : c->t.none;
}

/* ------------------------------------------------------------------ */
/* Operators                                                           */
/* ------------------------------------------------------------------ */

static bool is_int_like(const PlumTy *t) {
    return t->kind == PLUM_TY_INT || t->kind == PLUM_TY_BYTE;
}

/* The wider of two numeric types: float if either is, else int. */
static PlumTy *numeric_result(Checker *c, const PlumTy *a, const PlumTy *b) {
    return (a->kind == PLUM_TY_FLOAT || b->kind == PLUM_TY_FLOAT) ? c->t.floating : c->t.integer;
}

/* A hint for a condition that isn't a bool. */
static const char *truthiness_hint(const PlumTy *t) {
    switch (t->kind) {
    case PLUM_TY_INT:
    case PLUM_TY_FLOAT:
    case PLUM_TY_BYTE:
        return "compare it, like 'x != 0' or 'x > 0'";
    case PLUM_TY_STR:
        return "compare it, like 's != \"\"' or 'len(s) > 0'";
    case PLUM_TY_LIST:
    case PLUM_TY_MAP:
    case PLUM_TY_SET:
    case PLUM_TY_DEQUE:
    case PLUM_TY_HEAP:
    case PLUM_TY_COUNTER:
        return "check its length, like 'len(xs) > 0'";
    case PLUM_TY_OPTIONAL:
        return "check it with 'x != none' or unwrap it with 'if plant'";
    default:
        return "write the comparison you mean";
    }
}

static void expect_bool(Checker *c, PlumExpr *e, const char *where) {
    PlumTy *t = check_expr(c, e, c->t.boolean);
    if (!plum_ty_is_loose(t) && t->kind != PLUM_TY_BOOL) {
        char a[TYBUF];
        plum_diag_error(c->diags, e->span, "E0404", "%s must be a bool, but this is %s; %s", where,
                        tx(t, a), truthiness_hint(t));
    }
}

/* The method an operator calls on a tree's objects (spec 8.5), or NULL. */
const char *plum_operator_method(PlumTokenKind op) {
    switch (op) {
    case PLUM_TOK_PLUS:
        return "plus";
    case PLUM_TOK_MINUS:
        return "minus";
    case PLUM_TOK_STAR:
        return "times";
    case PLUM_TOK_SLASH:
        return "divided_by";
    case PLUM_TOK_SLASH_SLASH:
        return "floor_divided_by";
    case PLUM_TOK_PERCENT:
        return "remainder";
    case PLUM_TOK_STAR_STAR:
        return "raised_to";
    case PLUM_TOK_LESS:
    case PLUM_TOK_LESS_EQ:
    case PLUM_TOK_GREATER:
    case PLUM_TOK_GREATER_EQ:
        return "compare";
    default:
        return NULL;
    }
}

/* The method that makes an object of a number for an operator (spec 8.5):
 * "from_int" for an int, "from_float" for a float; else NULL. */
const char *plum_conversion_method(const PlumTy *num) {
    if (num == NULL) {
        return NULL;
    }
    if (num->kind == PLUM_TY_INT) {
        return "from_int";
    }
    return num->kind == PLUM_TY_FLOAT ? "from_float" : NULL;
}

/*
 * The type of obj.from_int(num) (or from_float), the object a number
 * becomes when it meets an object of type `obj` in an operator; NULL if
 * obj's type has no such method or `num` isn't a number.
 */
static PlumTy *converted(Checker *c, const PlumTy *obj, const PlumTy *num) {
    const char *name = plum_conversion_method(num);
    if (name == NULL || (obj->kind != PLUM_TY_TREE && obj->kind != PLUM_TY_TRAIT)) {
        return NULL;
    }
    PlumTy *f = method_signature(c, obj->as.decl, name);
    if (f == NULL || f->as.func.param_count != 1 ||
        !plum_ty_assignable(num, f->as.func.params[0].ty) ||
        (f->as.func.result->kind != PLUM_TY_TREE && f->as.func.result->kind != PLUM_TY_TRAIT)) {
        return NULL;
    }
    return f->as.func.result;
}

/*
 * `left op right` where left is a tree object: the operator calls left's
 * method (plus for +, compare for <, ...), so its type is the method's
 * result. Returns NULL if `op` has no method.
 */
static PlumTy *object_operator(Checker *c, PlumTokenKind op, PlumTy *l, PlumTy *r, PlumSpan span) {
    const char *name = plum_operator_method(op);
    if (name == NULL) {
        return NULL;
    }
    char a[TYBUF], b[TYBUF];
    const char *opt = plum_token_kind_text(op);
    bool order = strcmp(name, "compare") == 0;
    PlumTy *f = method_signature(c, l->as.decl, name);
    if (f == NULL || f->as.func.param_count != 1) {
        if (order) {
            plum_diag_error(c->diags, span, "E0403",
                            "can't order %s with '%s'; give %s a method "
                            "compare(other: %s) -> int",
                            tx(l, a), opt, tx(l, b), tx(l, b));
        } else {
            plum_diag_error(c->diags, span, "E0403",
                            "'%s' can't be used on %s; give %s a method %s(other: %s) -> %s", opt,
                            tx(l, a), tx(l, b), name, tx(l, b), tx(l, b));
        }
        return c->t.error;
    }
    PlumTy *param = f->as.func.params[0].ty;
    if (!plum_ty_assignable(r, param)) {
        /* a number the method can't take: l.from_int(r) (or from_float) if it can */
        PlumTy *conv = converted(c, l, r);
        if (conv != NULL && plum_ty_assignable(conv, param)) {
            return order ? c->t.boolean : f->as.func.result;
        }
        char p[TYBUF];
        const char *from = plum_conversion_method(r);
        if (from != NULL && plum_ty_assignable(l, param)) {
            plum_diag_error(c->diags, span, "E0403",
                            "'%s' on %s calls %s(other: %s), which can't take %s; convert it, "
                            "or give %s a method %s(%s) -> %s",
                            opt, tx(l, a), name, tx(param, p), tx(r, b), a, from,
                            r->kind == PLUM_TY_INT ? "n: int" : "x: float", a);
            return c->t.error;
        }
        plum_diag_error(c->diags, span, "E0403",
                        "'%s' on %s calls %s(other: %s), which can't take %s", opt, tx(l, a), name,
                        tx(param, p), tx(r, b));
        return c->t.error;
    }
    return order ? c->t.boolean : f->as.func.result;
}

/*
 * `left op right` where left is a number and right an object: the number
 * becomes an object with right.from_int(left) (or from_float), whose
 * method the operator calls with right (spec 8.5). Returns NULL if `op`
 * has no method or right's type has no such method, so the caller
 * reports the usual error.
 */
static PlumTy *number_operator(Checker *c, PlumTokenKind op, PlumTy *l, PlumTy *r, PlumSpan span) {
    const char *name = plum_operator_method(op);
    if (name == NULL) {
        return NULL;
    }
    char a[TYBUF], b[TYBUF], p[TYBUF], q[TYBUF];
    const char *opt = plum_token_kind_text(op);
    PlumTy *conv = converted(c, r, l);
    if (conv == NULL) {
        const char *from = plum_conversion_method(l);
        PlumTy *f = method_signature(c, r->as.decl, name);
        if (from == NULL || f == NULL || f->as.func.param_count != 1) {
            return NULL;
        }
        tx(l, a);
        tx(r, b);
        if (plum_ty_assignable(r, f->as.func.params[0].ty)) {
            plum_diag_error(c->diags, span, "E0403",
                            "'%s' can't be used on %s and %s; give %s a method %s(%s) -> %s", opt,
                            a, b, b, from, l->kind == PLUM_TY_INT ? "n: int" : "x: float", b);
            return c->t.error;
        }
        if (plum_ty_assignable(l, f->as.func.params[0].ty)) {
            plum_diag_error(c->diags, span, "E0403",
                            "'%s' can't be used on %s and %s; the object goes on the left, as "
                            "in 'v %s n'",
                            opt, a, b, opt);
            return c->t.error;
        }
        return NULL;
    }
    bool order = strcmp(name, "compare") == 0;
    PlumTy *f = method_signature(c, conv->as.decl, name);
    if (f != NULL && f->as.func.param_count == 1 &&
        plum_ty_assignable(r, f->as.func.params[0].ty)) {
        return order ? c->t.boolean : f->as.func.result;
    }
    if (f == NULL || f->as.func.param_count != 1) {
        plum_diag_error(c->diags, span, "E0403",
                        "'%s' can't be used on %s and %s; give %s a method %s(other: %s) -> %s",
                        opt, tx(l, a), tx(r, b), tx(conv, p), name, b, order ? "int" : p);
    } else if (plum_ty_assignable(l, f->as.func.params[0].ty)) {
        plum_diag_error(c->diags, span, "E0403",
                        "'%s' can't be used on %s and %s; the object goes on the left, as in "
                        "'v %s n'",
                        opt, tx(l, a), tx(r, b), opt);
    } else {
        plum_diag_error(c->diags, span, "E0403",
                        "'%s' with %s on the left calls %s(other: %s) on %s, which can't take %s",
                        opt, tx(l, a), name, tx(f->as.func.params[0].ty, p), tx(conv, q), tx(r, b));
    }
    return c->t.error;
}

/*
 * `a == b` between an object and a number: the number becomes an object
 * with the object's from_int or from_float, and the two compare with
 * equals (spec 8.5). Is this such a case?
 */
static bool mixed_equals(Checker *c, const PlumTy *l, const PlumTy *r) {
    bool obj_left = l->kind == PLUM_TY_TREE || l->kind == PLUM_TY_TRAIT;
    const PlumTy *obj = obj_left ? l : r, *num = obj_left ? r : l;
    PlumTy *conv = converted(c, obj, num);
    if (conv == NULL) {
        return false;
    }
    /* obj.equals(conv), or conv.equals(obj) with the number on the left */
    PlumTy *f = method_signature(c, (obj_left ? obj : conv)->as.decl, "equals");
    return f != NULL && f->as.func.param_count == 1 &&
           plum_ty_assignable(obj_left ? conv : obj, f->as.func.params[0].ty);
}

/*
 * The type of `left op right`, or an error at `span`. Shared by binary
 * expressions and compound assignment.
 */
/* Can `==` compare an l and an r? Numbers with numbers, a value with one
 * of a type it fits, and tuples item by item. */
static bool comparable(const PlumTy *l, const PlumTy *r) {
    if (plum_ty_is_loose(l) || plum_ty_is_loose(r)) {
        return true;
    }
    if (l->kind == PLUM_TY_TUPLE && r->kind == PLUM_TY_TUPLE) {
        if (l->as.tuple.count != r->as.tuple.count) {
            return false;
        }
        for (size_t i = 0; i < l->as.tuple.count; i++) {
            if (!comparable(l->as.tuple.items[i], r->as.tuple.items[i])) {
                return false;
            }
        }
        return true;
    }
    return (plum_ty_is_numeric(l) && plum_ty_is_numeric(r)) || plum_ty_equal(l, r) ||
           plum_ty_assignable(l, r) || plum_ty_assignable(r, l);
}

/* Can `<` order an l and an r: numbers, strings, tuples of them item by item? */
static bool in_order(const PlumTy *l, const PlumTy *r) {
    if (plum_ty_is_loose(l) || plum_ty_is_loose(r)) {
        return true;
    }
    if (l->kind == PLUM_TY_TUPLE && r->kind == PLUM_TY_TUPLE) {
        if (l->as.tuple.count != r->as.tuple.count) {
            return false;
        }
        for (size_t i = 0; i < l->as.tuple.count; i++) {
            if (!in_order(l->as.tuple.items[i], r->as.tuple.items[i])) {
                return false;
            }
        }
        return true;
    }
    return (plum_ty_is_numeric(l) && plum_ty_is_numeric(r)) ||
           (l->kind == PLUM_TY_STR && r->kind == PLUM_TY_STR);
}

static PlumTy *binary_type(Checker *c, PlumTokenKind op, PlumTy *l, PlumTy *r, PlumSpan span) {
    if (plum_ty_is_loose(l) || plum_ty_is_loose(r)) {
        switch (op) {
        case PLUM_TOK_EQ_EQ:
        case PLUM_TOK_BANG_EQ:
        case PLUM_TOK_LESS:
        case PLUM_TOK_LESS_EQ:
        case PLUM_TOK_GREATER:
        case PLUM_TOK_GREATER_EQ:
        case PLUM_TOK_AND:
        case PLUM_TOK_OR:
        case PLUM_TOK_IN:
            return c->t.boolean;
        case PLUM_TOK_SLASH:
            return c->t.floating;
        default:
            return c->t.unknown;
        }
    }
    const char *opt = plum_token_kind_text(op);
    char a[TYBUF], b[TYBUF];

    if (l->kind == PLUM_TY_OPTIONAL || r->kind == PLUM_TY_OPTIONAL) {
        if ((op == PLUM_TOK_EQ_EQ || op == PLUM_TOK_BANG_EQ) &&
            (l->kind == PLUM_TY_NONE || r->kind == PLUM_TY_NONE || plum_ty_assignable(l, r) ||
             plum_ty_assignable(r, l))) {
            return c->t.boolean; /* x == none, x != "a" */
        }
        plum_diag_error(c->diags, span, "E0408",
                        "'%s' can't use %s, which may be none; give a default with '?\?' or "
                        "check it with 'if plant' first",
                        opt, tx(l->kind == PLUM_TY_OPTIONAL ? l : r, a));
        return c->t.error;
    }

    if (l->kind == PLUM_TY_TREE || l->kind == PLUM_TY_TRAIT) {
        PlumTy *t = object_operator(c, op, l, r, span);
        if (t != NULL) {
            return t;
        }
    }
    if ((r->kind == PLUM_TY_TREE || r->kind == PLUM_TY_TRAIT) && plum_ty_is_numeric(l)) {
        PlumTy *t = number_operator(c, op, l, r, span); /* 1 + big */
        if (t != NULL) {
            return t;
        }
    }

    switch (op) {
    case PLUM_TOK_PLUS:
        if (plum_ty_is_numeric(l) && plum_ty_is_numeric(r)) {
            return numeric_result(c, l, r);
        }
        if (l->kind == PLUM_TY_STR && r->kind == PLUM_TY_STR) {
            return c->t.str;
        }
        if (l->kind == PLUM_TY_LIST && r->kind == PLUM_TY_LIST && plum_ty_equal(l, r)) {
            return l;
        }
        if (l->kind == PLUM_TY_STR || r->kind == PLUM_TY_STR) {
            plum_diag_error(c->diags, span, "E0403",
                            "can't add %s and %s; to put a value in text, use interpolation: "
                            "\"text {value}\"",
                            tx(l, a), tx(r, b));
            return c->t.error;
        }
        break;
    case PLUM_TOK_MINUS:
    case PLUM_TOK_STAR:
        if (plum_ty_is_numeric(l) && plum_ty_is_numeric(r)) {
            return numeric_result(c, l, r);
        }
        if (op == PLUM_TOK_STAR && (l->kind == PLUM_TY_STR || r->kind == PLUM_TY_STR)) {
            plum_diag_error(c->diags, span, "E0403",
                            "can't multiply %s and %s; to repeat text use .repeat(n)", tx(l, a),
                            tx(r, b));
            return c->t.error;
        }
        if (op == PLUM_TOK_STAR && (l->kind == PLUM_TY_LIST || r->kind == PLUM_TY_LIST)) {
            plum_diag_error(c->diags, span, "E0403",
                            "can't multiply %s and %s; to repeat a list use .repeat(n), like "
                            "[0].repeat(n)",
                            tx(l, a), tx(r, b));
            return c->t.error;
        }
        break;
    case PLUM_TOK_SLASH:
        if (plum_ty_is_numeric(l) && plum_ty_is_numeric(r)) {
            return c->t.floating;
        }
        break;
    case PLUM_TOK_SLASH_SLASH:
    case PLUM_TOK_PERCENT:
    case PLUM_TOK_STAR_STAR:
        if (plum_ty_is_numeric(l) && plum_ty_is_numeric(r)) {
            return numeric_result(c, l, r);
        }
        break;
    case PLUM_TOK_AMP:
    case PLUM_TOK_PIPE:
    case PLUM_TOK_CARET:
    case PLUM_TOK_LESS_LESS:
    case PLUM_TOK_GREATER_GREATER:
        if (is_int_like(l) && is_int_like(r)) {
            return c->t.integer;
        }
        if (l->kind == PLUM_TY_BOOL && r->kind == PLUM_TY_BOOL &&
            (op == PLUM_TOK_AMP || op == PLUM_TOK_PIPE)) {
            plum_diag_error(c->diags, span, "E0403", "'%s' works on int bits; for bools use '%s'",
                            opt, op == PLUM_TOK_AMP ? "and" : "or");
            return c->t.error;
        }
        plum_diag_error(c->diags, span, "E0403", "'%s' needs int values, found %s and %s", opt,
                        tx(l, a), tx(r, b));
        return c->t.error;
    case PLUM_TOK_EQ_EQ:
    case PLUM_TOK_BANG_EQ:
        if ((l->kind == PLUM_TY_JSON && r->kind == PLUM_TY_NONE) ||
            (l->kind == PLUM_TY_NONE && r->kind == PLUM_TY_JSON)) {
            /* a JSON null is its own value, not none (#271) */
            plum_diag_warning(c->diags, span, "W0404",
                              "a Json is never none, so this is always %s; to test for JSON's "
                              "null, call is_null()",
                              op == PLUM_TOK_EQ_EQ ? "bad" : "good");
        }
        if (comparable(l, r) || mixed_equals(c, l, r)) {
            return c->t.boolean;
        }
        if ((l->kind == PLUM_TY_TREE || l->kind == PLUM_TY_TRAIT || r->kind == PLUM_TY_TREE ||
             r->kind == PLUM_TY_TRAIT) &&
            (plum_conversion_method(l) != NULL || plum_conversion_method(r) != NULL)) {
            /* an object and a number: from_int (or from_float) and equals do it */
            bool obj_left = l->kind == PLUM_TY_TREE || l->kind == PLUM_TY_TRAIT;
            const PlumTy *obj = obj_left ? l : r, *num = obj_left ? r : l;
            const char *from = plum_conversion_method(num);
            char o[TYBUF];
            tx(obj, o);
            if (converted(c, obj, num) == NULL) {
                bool has_equals = method_signature(c, obj->as.decl, "equals") != NULL;
                plum_diag_error(c->diags, span, "E0403",
                                "can't compare %s and %s with '%s'; to compare %s with a number, "
                                "give it a method %s(%s) -> %s%s%s%s",
                                tx(l, a), tx(r, b), opt, o, from,
                                num->kind == PLUM_TY_INT ? "n: int" : "x: float", o,
                                has_equals ? "" : " and equals(other: ", has_equals ? "" : o,
                                has_equals ? "" : ") -> bool");
            } else {
                plum_diag_error(c->diags, span, "E0403",
                                "can't compare %s and %s with '%s'; give %s a method "
                                "equals(other: %s) -> bool",
                                tx(l, a), tx(r, b), opt, o, o);
            }
            return c->t.error;
        }
        plum_diag_error(c->diags, span, "E0403",
                        "can't compare %s and %s with '%s'; they are never equal", tx(l, a),
                        tx(r, b), opt);
        return c->t.error;
    case PLUM_TOK_LESS:
    case PLUM_TOK_LESS_EQ:
    case PLUM_TOK_GREATER:
    case PLUM_TOK_GREATER_EQ:
        if (in_order(l, r)) {
            return c->t.boolean;
        }
        if (l->kind == PLUM_TY_TUPLE || r->kind == PLUM_TY_TUPLE) {
            plum_diag_error(c->diags, span, "E0403",
                            "can't order %s and %s with '%s'; tuples are ordered item by item, "
                            "and each pair of items must be numbers or strings",
                            tx(l, a), tx(r, b), opt);
            return c->t.error;
        }
        plum_diag_error(c->diags, span, "E0403",
                        "can't order %s and %s with '%s'; both sides must be numbers or both "
                        "strings",
                        tx(l, a), tx(r, b), opt);
        return c->t.error;
    case PLUM_TOK_AND:
    case PLUM_TOK_OR:
        return c->t.boolean; /* operands checked by the caller */
    case PLUM_TOK_IN:
        if ((r->kind == PLUM_TY_LIST || r->kind == PLUM_TY_SET || r->kind == PLUM_TY_DEQUE ||
             r->kind == PLUM_TY_HEAP || r->kind == PLUM_TY_COUNTER) &&
            plum_ty_assignable(l, r->as.elem)) {
            return c->t.boolean;
        }
        if (r->kind == PLUM_TY_MAP && plum_ty_assignable(l, r->as.map.key)) {
            return c->t.boolean;
        }
        if (r->kind == PLUM_TY_STR && l->kind == PLUM_TY_STR) {
            return c->t.boolean;
        }
        if (r->kind == PLUM_TY_RANGE && is_int_like(l)) {
            return c->t.boolean;
        }
        plum_diag_error(c->diags, span, "E0403", "can't look for %s in %s", tx(l, a), tx(r, b));
        return c->t.error;
    default:
        break;
    }
    plum_diag_error(c->diags, span, "E0403", "'%s' can't be used on %s and %s", opt, tx(l, a),
                    tx(r, b));
    return c->t.error;
}

/* ------------------------------------------------------------------ */
/* Narrowing: `if a != none { a + 1 }` (spec 3.3)                      */
/* ------------------------------------------------------------------ */

/* What a condition says about a name: when it holds, `sym` has type `ty`. */
typedef struct Fact {
    PlumSymbol *sym;
    PlumTy *ty;
} Fact;

#define MAX_FACTS 8

/* A name of optional type whose value nothing but the code in front of
 * us can change: not a module variable or a captured local assigned from
 * another function or lambda. */
static PlumSymbol *narrowable(const PlumExpr *e) {
    if (e->kind != PLUM_EXPR_NAME || e->symbol == NULL) {
        return NULL;
    }
    PlumSymbol *sym = e->symbol;
    if (sym->ty == NULL || sym->ty->kind != PLUM_TY_OPTIONAL) {
        return NULL;
    }
    switch (sym->kind) {
    case PLUM_SYM_CONST:
    case PLUM_SYM_PARAM:
    case PLUM_SYM_LOOP:
    case PLUM_SYM_BINDING:
        return sym;
    case PLUM_SYM_VAR:
        return sym->assigned_away ? NULL : sym;
    default:
        return NULL;
    }
}

static bool is_none_type(const PlumType *type) {
    return type != NULL && type->kind == PLUM_TYPE_NAME && type->as.name.symbol != NULL &&
           type->as.name.symbol->kind == PLUM_SYM_BUILTIN_TYPE &&
           strcmp(type->as.name.name, "none") == 0;
}

static size_t add_fact(Fact *out, size_t n, PlumSymbol *sym) {
    if (sym != NULL && n < MAX_FACTS) {
        out[n].sym = sym;
        out[n].ty = sym->ty->as.elem;
        n++;
    }
    return n;
}

/* The names `cond` (already checked) proves not none when it is `when`. */
static size_t facts_of(const PlumExpr *cond, bool when, Fact *out, size_t n) {
    switch (cond->kind) {
    case PLUM_EXPR_UNARY:
        if (cond->as.unary.op == PLUM_TOK_NOT) {
            return facts_of(cond->as.unary.operand, !when, out, n);
        }
        return n;
    case PLUM_EXPR_BINARY: {
        PlumTokenKind op = cond->as.binary.op;
        const PlumExpr *l = cond->as.binary.left, *r = cond->as.binary.right;
        if ((op == PLUM_TOK_AND && when) || (op == PLUM_TOK_OR && !when)) {
            n = facts_of(l, when, out, n);
            return facts_of(r, when, out, n);
        }
        if ((op == PLUM_TOK_BANG_EQ && when) || (op == PLUM_TOK_EQ_EQ && !when)) {
            if (r->kind == PLUM_EXPR_NONE) {
                return add_fact(out, n, narrowable(l));
            }
            if (l->kind == PLUM_EXPR_NONE) {
                return add_fact(out, n, narrowable(r));
            }
        }
        return n;
    }
    case PLUM_EXPR_IS: {
        /* `a is none` false, or `a is T` true for a's own T */
        PlumSymbol *sym = narrowable(cond->as.cast.value);
        if (sym == NULL) {
            return n;
        }
        /* `a is Dog` for an Animal? shows a is at least not none */
        bool none = is_none_type(cond->as.cast.type);
        return none != when ? add_fact(out, n, sym) : n;
    }
    default:
        return n;
    }
}

/*
 * Visit every expression and statement in `e` (or `s`), stopping as soon
 * as a visit returns true; returns whether one did.
 */
typedef struct Walk {
    bool (*expr)(const PlumExpr *e, void *ctx); /* NULL: none */
    bool (*stmt)(const PlumStmt *s, void *ctx);
    void *ctx;
} Walk;

static bool walk_stmt(const PlumStmt *s, const Walk *w);

static bool walk_expr(const PlumExpr *e, const Walk *w) {
    if (e == NULL) {
        return false;
    }
    if (w->expr != NULL && w->expr(e, w->ctx)) {
        return true;
    }
    switch (e->kind) {
    case PLUM_EXPR_INTERP:
        for (size_t i = 0; i < e->as.interp.count; i++) {
            const PlumInterpPart *p = &e->as.interp.parts[i];
            if (walk_expr(p->expr, w) || walk_expr(p->width, w) || walk_expr(p->precision, w)) {
                return true;
            }
        }
        return false;
    case PLUM_EXPR_LIST:
    case PLUM_EXPR_TUPLE:
        for (size_t i = 0; i < e->as.list.count; i++) {
            if (walk_expr(e->as.list.items[i], w)) {
                return true;
            }
        }
        return false;
    case PLUM_EXPR_MAP:
        for (size_t i = 0; i < e->as.map.count; i++) {
            if (walk_expr(e->as.map.entries[i].key, w) ||
                walk_expr(e->as.map.entries[i].value, w)) {
                return true;
            }
        }
        return false;
    case PLUM_EXPR_UNARY:
        return walk_expr(e->as.unary.operand, w);
    case PLUM_EXPR_BINARY:
        return walk_expr(e->as.binary.left, w) || walk_expr(e->as.binary.right, w);
    case PLUM_EXPR_RANGE:
        return walk_expr(e->as.range.low, w) || walk_expr(e->as.range.high, w) ||
               walk_expr(e->as.range.step, w);
    case PLUM_EXPR_IS:
    case PLUM_EXPR_AS:
        return walk_expr(e->as.cast.value, w);
    case PLUM_EXPR_CALL:
        if (walk_expr(e->as.call.callee, w)) {
            return true;
        }
        for (size_t i = 0; i < e->as.call.arg_count; i++) {
            if (walk_expr(e->as.call.args[i].value, w)) {
                return true;
            }
        }
        return false;
    case PLUM_EXPR_INDEX:
        return walk_expr(e->as.index.object, w) || walk_expr(e->as.index.index, w);
    case PLUM_EXPR_FIELD:
        return walk_expr(e->as.field.object, w);
    case PLUM_EXPR_LAMBDA:
        return walk_expr(e->as.lambda.body, w) || walk_stmt(e->as.lambda.block, w);
    case PLUM_EXPR_IF:
        return walk_expr(e->as.if_.cond, w) || walk_expr(e->as.if_.then, w) ||
               walk_expr(e->as.if_.otherwise, w);
    case PLUM_EXPR_TRY:
    case PLUM_EXPR_SPAWN:
    case PLUM_EXPR_THROW:
        return walk_expr(e->as.inner, w);
    case PLUM_EXPR_MATCH:
        if (walk_expr(e->as.match.subject, w)) {
            return true;
        }
        for (size_t i = 0; i < e->as.match.arm_count; i++) {
            if (walk_stmt(e->as.match.arms[i].body, w)) {
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

static bool walk_stmt(const PlumStmt *s, const Walk *w) {
    if (s == NULL) {
        return false;
    }
    if (w->stmt != NULL && w->stmt(s, w->ctx)) {
        return true;
    }
    switch (s->kind) {
    case PLUM_STMT_EXPR:
    case PLUM_STMT_THROW:
    case PLUM_STMT_RETURN:
        return walk_expr(s->as.expr, w);
    case PLUM_STMT_DECL:
        return walk_expr(s->as.decl.value, w);
    case PLUM_STMT_ASSIGN:
        return walk_expr(s->as.assign.target, w) || walk_expr(s->as.assign.value, w);
    case PLUM_STMT_BLOCK:
        for (size_t i = 0; i < s->as.block.count; i++) {
            if (walk_stmt(s->as.block.stmts[i], w)) {
                return true;
            }
        }
        return false;
    case PLUM_STMT_IF:
    case PLUM_STMT_IF_PLANT:
        return walk_expr(s->as.if_.cond, w) || walk_expr(s->as.if_.value, w) ||
               walk_stmt(s->as.if_.then, w) || walk_stmt(s->as.if_.otherwise, w);
    case PLUM_STMT_WHILE:
        return walk_expr(s->as.while_.cond, w) || walk_stmt(s->as.while_.body, w);
    case PLUM_STMT_FOR:
        return walk_expr(s->as.for_.iterable, w) || walk_stmt(s->as.for_.body, w);
    case PLUM_STMT_TRY:
        if (walk_stmt(s->as.try_.body, w) || walk_stmt(s->as.try_.finally, w)) {
            return true;
        }
        for (size_t i = 0; i < s->as.try_.catch_count; i++) {
            if (walk_stmt(s->as.try_.catches[i].body, w)) {
                return true;
            }
        }
        return false;
    case PLUM_STMT_BRANCH:
        return walk_stmt(s->as.branch.body, w) || walk_expr(s->as.branch.arrow, w);
    default:
        return false;
    }
}

static bool assigns_target(const PlumExpr *t, const PlumSymbol *sym) {
    if (t->kind == PLUM_EXPR_NAME) {
        return t->symbol == sym;
    }
    if (t->kind == PLUM_EXPR_TUPLE) {
        for (size_t i = 0; i < t->as.list.count; i++) {
            if (assigns_target(t->as.list.items[i], sym)) {
                return true;
            }
        }
    }
    return false;
}

static bool assign_visit(const PlumStmt *s, void *ctx) {
    return s->kind == PLUM_STMT_ASSIGN && assigns_target(s->as.assign.target, ctx);
}

/* Whether an assignment to `sym` is written anywhere in `s` or `e`. */
static bool assigns_stmt(const PlumStmt *s, const PlumSymbol *sym) {
    Walk w = {NULL, assign_visit, (void *)sym};
    return walk_stmt(s, &w);
}

static bool assigns_expr(const PlumExpr *e, const PlumSymbol *sym) {
    Walk w = {NULL, assign_visit, (void *)sym};
    return walk_expr(e, &w);
}

/* A region of code a narrowing covers: a statement, an expression, or
 * the statements of a block from one on. */
typedef struct Region {
    const PlumStmt *stmt;
    const PlumExpr *expr;
    PlumStmt *const *stmts;
    size_t count;
} Region;

static bool assigns_region(const Region *r, const PlumSymbol *sym) {
    if (assigns_stmt(r->stmt, sym) || assigns_expr(r->expr, sym)) {
        return true;
    }
    for (size_t i = 0; i < r->count; i++) {
        if (assigns_stmt(r->stmts[i], sym)) {
            return true;
        }
    }
    return false;
}

/* Give each fact's name its narrowed type for `region`, unless the region
 * assigns it; the old types go into `saved`, for unnarrow(). */
static size_t narrow(Checker *c, const Fact *facts, size_t n, const Region *region, Fact *saved) {
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        PlumSymbol *sym = facts[i].sym;
        if (sym->ty == NULL || sym->ty->kind != PLUM_TY_OPTIONAL || assigns_region(region, sym) ||
            c->narrowed_count >= sizeof c->narrowed / sizeof c->narrowed[0]) {
            continue; /* already narrowed by an earlier fact, or changed in the region */
        }
        saved[k].sym = sym;
        saved[k].ty = sym->ty;
        k++;
        c->narrowed[c->narrowed_count].sym = sym;
        c->narrowed[c->narrowed_count].declared = sym->ty;
        c->narrowed_count++;
        sym->ty = facts[i].ty;
    }
    return k;
}

static void unnarrow(Checker *c, const Fact *saved, size_t k) {
    while (k > 0) {
        k--;
        saved[k].sym->ty = saved[k].ty;
        c->narrowed_count--;
    }
}

/* Whether `e` names a variable a condition narrowed, or is a ?. chain
 * from one: code written before narrowing, `a?.b ?? ""`, stays valid. */
static bool is_narrowed(const Checker *c, const PlumExpr *e) {
    for (;;) {
        if (e->kind == PLUM_EXPR_FIELD) {
            e = e->as.field.object;
        } else if (e->kind == PLUM_EXPR_CALL) {
            e = e->as.call.callee;
        } else if (e->kind == PLUM_EXPR_INDEX) {
            e = e->as.index.object;
        } else {
            break;
        }
    }
    if (e->kind != PLUM_EXPR_NAME || e->symbol == NULL) {
        return false;
    }
    for (size_t i = 0; i < c->narrowed_count; i++) {
        if (c->narrowed[i].sym == e->symbol && e->symbol->ty != c->narrowed[i].declared) {
            return true;
        }
    }
    return false;
}

/*
 * A function or lambda may run after the code around it has changed a
 * variable, so inside one a narrowed `plant` has its declared type again
 * (parameters, constants and other names that never change keep theirs).
 * Call it again to swap back.
 */
static void swap_narrowed_vars(Checker *c) {
    for (size_t i = 0; i < c->narrowed_count; i++) {
        PlumSymbol *sym = c->narrowed[i].sym;
        if (sym->kind == PLUM_SYM_VAR) {
            PlumTy *t = sym->ty;
            sym->ty = c->narrowed[i].declared;
            c->narrowed[i].declared = t;
        }
    }
}

/* Whether running `s` never reaches the statement after it. */
static bool leaves(const PlumStmt *s) {
    if (s == NULL) {
        return false;
    }
    switch (s->kind) {
    case PLUM_STMT_RETURN:
    case PLUM_STMT_THROW:
    case PLUM_STMT_BREAK:
    case PLUM_STMT_CONTINUE:
        return true;
    case PLUM_STMT_BLOCK:
        return s->as.block.count > 0 && leaves(s->as.block.stmts[s->as.block.count - 1]);
    case PLUM_STMT_IF:
    case PLUM_STMT_IF_PLANT:
        return leaves(s->as.if_.then) && leaves(s->as.if_.otherwise);
    case PLUM_STMT_EXPR: {
        const PlumExpr *e = s->as.expr;
        if (e->kind == PLUM_EXPR_THROW) {
            return true;
        }
        return e->kind == PLUM_EXPR_CALL && e->as.call.callee->kind == PLUM_EXPR_NAME &&
               e->as.call.callee->symbol != NULL &&
               e->as.call.callee->symbol->kind == PLUM_SYM_BUILTIN_FUNC &&
               strcmp(e->as.call.callee->as.name, "exit") == 0;
    }
    default:
        return false;
    }
}

/* Check `s` with what `cond` proves when it is `when`. */
static void check_stmt_narrowed(Checker *c, const PlumExpr *cond, bool when, PlumStmt *s) {
    Fact facts[MAX_FACTS], saved[MAX_FACTS];
    size_t n = facts_of(cond, when, facts, 0);
    Region region = {s, NULL, NULL, 0};
    size_t k = narrow(c, facts, n, &region, saved);
    check_stmt(c, s);
    unnarrow(c, saved, k);
}

static PlumTy *check_expr_narrowed(Checker *c, const PlumExpr *cond, bool when, PlumExpr *e,
                                   PlumTy *expected) {
    Fact facts[MAX_FACTS], saved[MAX_FACTS];
    size_t n = facts_of(cond, when, facts, 0);
    Region region = {NULL, e, NULL, 0};
    size_t k = narrow(c, facts, n, &region, saved);
    PlumTy *t = check_expr(c, e, expected);
    unnarrow(c, saved, k);
    return t;
}

static PlumTy *check_binary(Checker *c, PlumExpr *e) {
    PlumTokenKind op = e->as.binary.op;
    if (op == PLUM_TOK_AND || op == PLUM_TOK_OR) {
        const char *where = op == PLUM_TOK_AND ? "each side of 'and'" : "each side of 'or'";
        expect_bool(c, e->as.binary.left, where);
        /* `a != none and a > 0`, `a == none or a > 0`: the right side runs
         * only when the left is good (and) or bad (or) */
        Fact facts[MAX_FACTS], saved[MAX_FACTS];
        size_t n = facts_of(e->as.binary.left, op == PLUM_TOK_AND, facts, 0);
        Region region = {NULL, e->as.binary.right, NULL, 0};
        size_t k = narrow(c, facts, n, &region, saved);
        expect_bool(c, e->as.binary.right, where);
        unnarrow(c, saved, k);
        return c->t.boolean;
    }
    if (op == PLUM_TOK_QUESTION_QUESTION) {
        PlumTy *l = check_expr(c, e->as.binary.left, NULL);
        if (plum_ty_is_loose(l)) {
            return check_expr(c, e->as.binary.right, NULL);
        }
        if (l->kind != PLUM_TY_OPTIONAL && is_narrowed(c, e->as.binary.left)) {
            check_expr(c, e->as.binary.right, l);
            return l; /* a ?? 0 where a condition showed a isn't none */
        }
        if (l->kind != PLUM_TY_OPTIONAL) {
            char a[TYBUF];
            plum_diag_error(c->diags, e->as.binary.left->span, "E0408",
                            "'?\?' gives a default for a value that may be none, but this is "
                            "always %s",
                            tx(l, a));
            check_expr(c, e->as.binary.right, NULL);
            return l;
        }
        PlumTy *r = check_expr(c, e->as.binary.right, l->as.elem);
        if (plum_ty_assignable(r, l->as.elem)) {
            return l->as.elem;
        }
        if (r->kind == PLUM_TY_OPTIONAL && plum_ty_assignable(r, l)) {
            return l; /* a ?? b where b may be none too */
        }
        mismatch(c, e->as.binary.right->span, l->as.elem, r);
        return l->as.elem;
    }
    PlumTy *l = check_expr(c, e->as.binary.left, NULL);
    if (op == PLUM_TOK_IN) {
        c->range_ok = e->as.binary.right; /* x in 0..10 */
    }
    PlumTy *r = check_expr(c, e->as.binary.right, NULL);
    if ((op == PLUM_TOK_EQ_EQ || op == PLUM_TOK_BANG_EQ) &&
        ((r->kind == PLUM_TY_NONE && is_narrowed(c, e->as.binary.left)) ||
         (l->kind == PLUM_TY_NONE && is_narrowed(c, e->as.binary.right)))) {
        return c->t.boolean; /* a != none again, where a condition showed it */
    }
    return binary_type(c, op, l, r, e->span);
}

static PlumTy *check_unary(Checker *c, PlumExpr *e) {
    PlumTokenKind op = e->as.unary.op;
    if (op == PLUM_TOK_NOT) {
        expect_bool(c, e->as.unary.operand, "the value after 'not'");
        return c->t.boolean;
    }
    PlumTy *t = check_expr(c, e->as.unary.operand, NULL);
    if (plum_ty_is_loose(t)) {
        return t;
    }
    char a[TYBUF];
    if (op == PLUM_TOK_MINUS && plum_ty_is_numeric(t)) {
        return t->kind == PLUM_TY_FLOAT ? c->t.floating : c->t.integer;
    }
    if (op == PLUM_TOK_TILDE && is_int_like(t)) {
        return c->t.integer;
    }
    if (op == PLUM_TOK_MINUS && (t->kind == PLUM_TY_TREE || t->kind == PLUM_TY_TRAIT)) {
        PlumTy *f = method_signature(c, t->as.decl, "negate");
        if (f != NULL && f->as.func.param_count == 0) {
            return f->as.func.result;
        }
        char b[TYBUF];
        plum_diag_error(c->diags, e->span, "E0403",
                        "'-' can't be used on %s; give %s a method negate() -> %s", tx(t, a),
                        tx(t, b), tx(t, b));
        return c->t.error;
    }
    plum_diag_error(c->diags, e->span, "E0403", "'%s' can't be used on %s",
                    plum_token_kind_text(op), tx(t, a));
    return c->t.error;
}

/* ------------------------------------------------------------------ */
/* Expressions                                                         */
/* ------------------------------------------------------------------ */

/*
 * One type for two values that must agree (list items, if branches):
 * equal types, int with float, or a value with none (making it optional).
 * Returns NULL if they can't agree.
 */
static PlumTy *unify(Checker *c, PlumTy *a, PlumTy *b) {
    if (plum_ty_is_loose(a)) {
        return b;
    }
    if (plum_ty_is_loose(b)) {
        return a;
    }
    if (plum_ty_is_numeric(a) && plum_ty_is_numeric(b) && a->kind != b->kind) {
        return c->t.floating;
    }
    if (plum_ty_assignable(b, a)) {
        return a;
    }
    if (plum_ty_assignable(a, b)) {
        return b;
    }
    if (a->kind == PLUM_TY_TUPLE && b->kind == PLUM_TY_TUPLE &&
        a->as.tuple.count == b->as.tuple.count) {
        /* (1, none) and (none, 2): (int?, int?), when neither needs changing */
        size_t n = a->as.tuple.count;
        PlumTy **items = plum_arena_alloc_zeroed(c->arena, n * sizeof(PlumTy *));
        for (size_t i = 0; i < n; i++) {
            items[i] = unify(c, a->as.tuple.items[i], b->as.tuple.items[i]);
            if (items[i] == NULL) {
                return NULL;
            }
        }
        PlumTy *u = plum_ty_tuple(&c->t, items, n);
        return plum_ty_assignable(a, u) && plum_ty_assignable(b, u) ? u : NULL;
    }
    if (a->kind == PLUM_TY_NONE) {
        return plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, b);
    }
    if (b->kind == PLUM_TY_NONE) {
        return plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, a);
    }
    return NULL;
}

static PlumTy *check_list(Checker *c, PlumExpr *e, PlumTy *expected) {
    if (expected != NULL && expected->kind == PLUM_TY_JSON) {
        expected = plum_ty_wrap(&c->t, PLUM_TY_LIST, c->t.json); /* items of any JSON type */
    }
    PlumTy *want = expected != NULL && expected->kind == PLUM_TY_LIST ? expected->as.elem : NULL;
    if (e->as.list.count == 0) {
        if (want == NULL) {
            if (expected == NULL || !plum_ty_is_loose(expected)) {
                plum_diag_error(c->diags, e->span, "E0409",
                                "can't tell what this empty list holds; give the type, like "
                                "'plant xs: list[int] = []'");
            }
            return plum_ty_wrap(&c->t, PLUM_TY_LIST, c->t.error);
        }
        return expected;
    }
    PlumTy *elem = want;
    for (size_t i = 0; i < e->as.list.count; i++) {
        PlumExpr *item = e->as.list.items[i];
        PlumTy *t = check_expr(c, item, elem);
        if (elem == NULL) {
            elem = t;
            continue;
        }
        if (want != NULL) {
            if (!plum_ty_assignable(t, want)) {
                mismatch(c, item->span, want, t);
            }
            continue;
        }
        PlumTy *u = unify(c, elem, t);
        if (u == NULL) {
            char a[TYBUF], b[TYBUF];
            plum_diag_error(c->diags, item->span, "E0402",
                            "a list holds one type of value: this is %s, but the list holds %s",
                            tx(t, b), tx(elem, a));
        } else {
            elem = u;
        }
    }
    return plum_ty_wrap(&c->t, PLUM_TY_LIST, elem);
}

/* (a, b): with an expected tuple type of as many items, each item is
 * checked against its own, so (1, "a") can be a (float, str?). */
static PlumTy *check_tuple(Checker *c, PlumExpr *e, PlumTy *expected) {
    size_t n = e->as.list.count;
    if (expected != NULL && expected->kind == PLUM_TY_OPTIONAL) {
        expected = expected->as.elem;
    }
    const PlumTy *want =
        expected != NULL && expected->kind == PLUM_TY_TUPLE && expected->as.tuple.count == n
            ? expected
            : NULL;
    PlumTy **items = plum_arena_alloc_zeroed(c->arena, (n ? n : 1) * sizeof(PlumTy *));
    for (size_t i = 0; i < n; i++) {
        PlumTy *w = want != NULL ? want->as.tuple.items[i] : NULL;
        PlumTy *t = check_expr(c, e->as.list.items[i], w);
        items[i] = w != NULL && plum_ty_assignable(t, w) ? w : t;
    }
    return plum_ty_tuple(&c->t, items, n);
}

static PlumTy *check_map(Checker *c, PlumExpr *e, PlumTy *expected) {
    if (expected != NULL && expected->kind == PLUM_TY_JSON) {
        expected = plum_ty_map(&c->t, c->t.str, c->t.json); /* a JSON object */
    }
    bool typed = expected != NULL && expected->kind == PLUM_TY_MAP;
    if (e->as.map.count == 0) {
        if (!typed) {
            if (expected == NULL || !plum_ty_is_loose(expected)) {
                plum_diag_error(c->diags, e->span, "E0409",
                                "can't tell what this empty map holds; give the type, like "
                                "'plant m: map[str, int] = {:}'");
            }
            return plum_ty_map(&c->t, c->t.error, c->t.error);
        }
        return expected;
    }
    PlumTy *key = typed ? expected->as.map.key : NULL;
    PlumTy *value = typed ? expected->as.map.value : NULL;
    for (size_t i = 0; i < e->as.map.count; i++) {
        PlumMapEntryExpr *entry = &e->as.map.entries[i];
        PlumTy *k = check_expr(c, entry->key, key);
        PlumTy *v = check_expr(c, entry->value, value);
        if (key == NULL) {
            key = k;
            value = v;
            if (!plum_ty_hashable(k)) {
                char a[TYBUF];
                plum_diag_error(c->diags, entry->key->span, "E0402",
                                "map keys must be int, str, bool, byte, a kind or a tuple of "
                                "them, not %s",
                                tx(k, a));
            }
            continue;
        }
        if (!plum_ty_assignable(k, key)) {
            mismatch(c, entry->key->span, key, k);
        }
        if (typed) {
            if (!plum_ty_assignable(v, value)) {
                mismatch(c, entry->value->span, value, v);
            }
        } else {
            PlumTy *u = unify(c, value, v);
            if (u == NULL) {
                mismatch(c, entry->value->span, value, v);
            } else {
                value = u;
            }
        }
    }
    return plum_ty_map(&c->t, key, value);
}

/* Is `e` a negative whole number written out, like -1? Sets *value. */
static bool negative_literal(const PlumExpr *e, int64_t *value) {
    if (e == NULL) {
        return false;
    }
    if (e->kind == PLUM_EXPR_INT && e->as.i < 0) {
        *value = e->as.i;
        return true;
    }
    if (e->kind == PLUM_EXPR_UNARY && e->as.unary.op == PLUM_TOK_MINUS &&
        e->as.unary.operand->kind == PLUM_EXPR_INT && e->as.unary.operand->as.i > 0) {
        *value = -e->as.unary.operand->as.i;
        return true;
    }
    return false;
}

/* An int written as a number: 5, or -5. */
static bool int_literal(const PlumExpr *e, int64_t *value) {
    if (e->kind == PLUM_EXPR_INT) {
        *value = e->as.i;
        return true;
    }
    return negative_literal(e, value);
}

/* `a..b step s` (spec 4.11): an int step, in a for loop or list(...), not 0. */
static void check_step(Checker *c, PlumExpr *e, bool allowed) {
    PlumExpr *step = e->as.range.step;
    PlumTy *t = check_expr(c, step, c->t.integer);
    char a[TYBUF];
    if (!plum_ty_is_loose(t) && !is_int_like(t)) {
        plum_diag_error(c->diags, step->span, "E0403", "a range's step is an int, found %s",
                        tx(t, a));
    }
    int64_t v;
    if (int_literal(step, &v) && v == 0) {
        plum_diag_error(c->diags, step->span, "E0431",
                        "a range's step can't be 0; count up with a step above 0, down with one "
                        "below 0");
    } else if (!allowed) {
        plum_diag_error(c->diags, step->span, "E0431",
                        "a step can only be given to the range of a for loop or of list(...)");
    }
}

/*
 * A range whose ends (and step) are numbers and that holds no number is
 * almost always a mistake: `for n in 99..0` runs zero times, since a
 * range counts up unless its step is negative.
 */
static void warn_empty_range(Checker *c, const PlumExpr *e) {
    int64_t lo, hi, step = 1;
    if (!int_literal(e->as.range.low, &lo) || !int_literal(e->as.range.high, &hi) ||
        (e->as.range.step != NULL && !int_literal(e->as.range.step, &step)) || step == 0) {
        return;
    }
    bool inclusive = e->as.range.inclusive;
    bool empty = step > 0 ? (inclusive ? lo > hi : lo >= hi) : (inclusive ? lo < hi : lo <= hi);
    if (!empty) {
        return;
    }
    char range[96];
    int n = snprintf(range, sizeof range, "%lld%s%lld", (long long)lo, inclusive ? "..=" : "..",
                     (long long)hi);
    char plain[96];
    memcpy(plain, range, sizeof plain);
    if (e->as.range.step != NULL && n > 0 && (size_t)n < sizeof range) {
        snprintf(range + n, sizeof range - (size_t)n, " step %lld", (long long)step);
    }
    if (e->as.range.step == NULL && lo > hi) {
        plum_diag_warning(c->diags, e->span, "W0402",
                          "the range %s is empty: a range counts up; to count down, write "
                          "'%s step -1'",
                          range, plain);
    } else if (e->as.range.step == NULL || lo == hi) {
        plum_diag_warning(c->diags, e->span, "W0402",
                          "the range %s is empty: '..' leaves out its end, which is where it "
                          "starts",
                          range);
    } else {
        plum_diag_warning(c->diags, e->span, "W0402",
                          "the range %s is empty: it starts %s %lld and counts %s", range,
                          step > 0 ? "above" : "below", (long long)hi, step > 0 ? "up" : "down");
    }
}

/*
 * Indexes count from 0 and are never negative (spec 3.4): xs[-1] and
 * j.at(-1) can never give an item, so they are errors, with what to write
 * instead. `what` is the list, str or Json indexed.
 */
static void check_not_negative(Checker *c, const PlumExpr *index, const PlumTy *what) {
    int64_t v;
    if (!negative_literal(index, &v)) {
        return;
    }
    const char *instead = what->kind == PLUM_TY_LIST  ? "; for the last item use last()"
                          : what->kind == PLUM_TY_STR ? "; for the last character use s[len(s) - 1]"
                          : what->kind == PLUM_TY_JSON ? "; for the last item use at(len() - 1)"
                                                       : "";
    plum_diag_error(c->diags, index->span, "E0430",
                    "index %lld is never in range: indexes count from 0 and can't be "
                    "negative%s",
                    (long long)v, instead);
}

static PlumTy *check_index(Checker *c, PlumExpr *e) {
    if (e->as.index.type != NULL) {
        /* Channel[T] not called: Channel is shadowed, or the () is missing */
        plum_diag_error(c->diags, e->span, "E0405",
                        "Channel[T] is a type; call it to make a channel, like Channel[int]()");
        return c->t.error;
    }
    PlumExpr *base = e->as.index.object;
    if (base->kind == PLUM_EXPR_NAME && base->symbol != NULL &&
        base->symbol->kind == PLUM_SYM_BUILTIN_TYPE) {
        /* Channel[int] or list[str] as a value: one error, not one per name */
        check_expr(c, base, NULL);
        return c->t.error;
    }
    PlumTy *obj = check_expr(c, e->as.index.object, NULL);
    PlumExpr *idx = e->as.index.index;
    bool slice = idx->kind == PLUM_EXPR_RANGE;
    c->range_ok = idx;
    c->slice_ok = idx;
    PlumTy *i = check_expr(c, idx, NULL);
    if (plum_ty_is_loose(obj)) {
        return c->t.unknown;
    }
    char a[TYBUF], b[TYBUF];
    switch (obj->kind) {
    case PLUM_TY_LIST:
    case PLUM_TY_STR:
        if (slice) {
            if (idx->as.range.low != NULL) {
                check_not_negative(c, idx->as.range.low, obj);
            }
            if (idx->as.range.high != NULL) {
                check_not_negative(c, idx->as.range.high, obj);
            }
            return obj;
        }
        check_not_negative(c, idx, obj);
        if (!plum_ty_is_loose(i) && !is_int_like(i)) {
            plum_diag_error(c->diags, idx->span, "E0410", "an index into %s must be an int, not %s",
                            tx(obj, a), tx(i, b));
        }
        return obj->kind == PLUM_TY_STR ? c->t.str : obj->as.elem;
    case PLUM_TY_MAP:
        if (!plum_ty_assignable(i, obj->as.map.key)) {
            char k[TYBUF];
            plum_diag_error(c->diags, idx->span, "E0410", "the keys of %s are %s, not %s",
                            tx(obj, a), tx(obj->as.map.key, k), tx(i, b));
        }
        return obj->as.map.value;
    case PLUM_TY_COUNTER:
        /* c[value]: its count, 0 if it hasn't been counted */
        if (slice || !plum_ty_assignable(i, obj->as.elem)) {
            char k[TYBUF];
            plum_diag_error(c->diags, idx->span, "E0410", "%s counts %s, not %s", tx(obj, a),
                            tx(obj->as.elem, k), tx(i, b));
        }
        return c->t.integer;
    case PLUM_TY_DEQUE:
    case PLUM_TY_HEAP:
        plum_diag_error(c->diags, e->span, "E0410",
                        "%s can't be indexed with [ ]; %s, or turn it into a list with %s()",
                        tx(obj, a),
                        obj->kind == PLUM_TY_DEQUE ? "read its ends with first() and last()"
                                                   : "read its smallest item with peek()",
                        obj->kind == PLUM_TY_DEQUE ? "to_list" : "sorted");
        return c->t.error;
    case PLUM_TY_OPTIONAL:
        plum_diag_error(c->diags, e->as.index.object->span, "E0408",
                        "this may be none; check it with 'if plant' before indexing");
        return c->t.error;
    case PLUM_TY_TUPLE:
        plum_diag_error(c->diags, e->span, "E0410",
                        "%s can't be indexed with [ ]; read a tuple's items by number, like "
                        "'pair.0'",
                        tx(obj, a));
        return c->t.error;
    default:
        plum_diag_error(c->diags, e->span, "E0410", "%s can't be indexed with [ ]", tx(obj, a));
        return c->t.error;
    }
}

static void check_function(Checker *c, PlumBranch *b, PlumTy *sig, PlumSymbol *self_tree);

static PlumTy *check_lambda_body(Checker *c, PlumExpr *e, PlumTy *expected);

static PlumTy *check_lambda(Checker *c, PlumExpr *e, PlumTy *expected) {
    /* a lambda stored where an optional function goes takes its
     * parameter types from the function inside */
    if (expected != NULL && expected->kind == PLUM_TY_OPTIONAL) {
        expected = expected->as.elem;
    }
    swap_narrowed_vars(c);
    PlumTy *t = check_lambda_body(c, e, expected);
    swap_narrowed_vars(c);
    return t;
}

static PlumTy *check_lambda_body(Checker *c, PlumExpr *e, PlumTy *expected) {
    size_t n = e->as.lambda.param_count;
    PlumTy *f = plum_ty_new(&c->t, PLUM_TY_FUNC);
    f->as.func.params = plum_arena_alloc_zeroed(c->arena, (n ? n : 1) * sizeof(PlumTyParam));
    f->as.func.param_count = n;
    bool context =
        expected != NULL && expected->kind == PLUM_TY_FUNC && expected->as.func.param_count == n;
    for (size_t i = 0; i < n; i++) {
        PlumParam *p = &e->as.lambda.params[i];
        PlumTy *t;
        if (p->type != NULL) {
            t = from_syntax(c, p->type);
        } else if (context) {
            t = expected->as.func.params[i].ty;
        } else if (expected != NULL && expected->kind == PLUM_TY_FUNC) {
            /* a function of another arity is wanted: that mismatch is
             * reported where the lambda is passed or stored */
            t = c->t.error;
        } else {
            /* Nothing says what it takes: an untyped value would reach
             * instructions made for one type (spec 6.4). */
            plum_diag_error(c->diags, p->span, "E0409",
                            "the parameter '%s' needs a type: nothing around this lambda says "
                            "what it takes; write it like '(%s: int) => ...'",
                            p->name, p->name);
            t = c->t.error;
        }
        f->as.func.params[i].name = p->name;
        f->as.func.params[i].ty = t;
        if (p->symbol != NULL) {
            p->symbol->ty = t;
        }
    }
    PlumTy *outer_result = c->result;
    Returns *outer_returns = c->returns;
    c->returns = NULL;
    PlumTy *given = context ? expected->as.func.result : NULL;
    if (given != NULL && plum_ty_is_loose(given)) {
        given = NULL; /* map's result, say: the lambda says what it is */
    }
    if (e->as.lambda.body != NULL) {
        c->result = NULL;
        f->as.func.result = check_expr(c, e->as.lambda.body, given);
    } else if (given != NULL) {
        f->as.func.result = given;
        c->result = given;
        PlumStmt *block = e->as.lambda.block;
        for (size_t i = 0; i < block->as.block.count; i++) {
            check_stmt(c, block->as.block.stmts[i]);
        }
    } else {
        /* The result is what the returns give, all of them one type;
         * none when no return has a value (spec 6.4). */
        Returns returns = {0};
        c->result = NULL;
        c->returns = &returns;
        PlumStmt *block = e->as.lambda.block;
        for (size_t i = 0; i < block->as.block.count; i++) {
            check_stmt(c, block->as.block.stmts[i]);
        }
        f->as.func.result = returns.reported     ? c->t.error
                            : returns.ty != NULL ? returns.ty
                                                 : c->t.none;
    }
    c->result = outer_result;
    c->returns = outer_returns;
    return f;
}

static PlumTy *check_if_expr(Checker *c, PlumExpr *e, PlumTy *expected) {
    expect_bool(c, e->as.if_.cond, "the condition of 'if'");
    PlumTy *a = check_expr_narrowed(c, e->as.if_.cond, true, e->as.if_.then, expected);
    if (e->as.if_.otherwise == NULL) {
        return c->t.error; /* reported by the parser */
    }
    PlumTy *b = check_expr_narrowed(c, e->as.if_.cond, false, e->as.if_.otherwise, expected);
    PlumTy *u = unify(c, a, b);
    if (u == NULL) {
        char x[TYBUF], y[TYBUF];
        plum_diag_error(c->diags, e->span, "E0402",
                        "the two branches give different types: %s and %s", tx(a, x), tx(b, y));
        return c->t.error;
    }
    return u;
}

/* A match pattern against the subject's type; binds names in case patterns. */
static void check_pattern(Checker *c, PlumExpr *p, PlumTy *subject) {
    char a[TYBUF], b[TYBUF];
    if (p->kind == PLUM_EXPR_WILDCARD) {
        return;
    }
    if (p->kind == PLUM_EXPR_NAME && p->symbol != NULL && p->symbol->kind == PLUM_SYM_BINDING) {
        p->symbol->ty = subject; /* a name in a tuple pattern: (0, y) => */
        p->ty = subject;
        return;
    }
    if (p->kind == PLUM_EXPR_TUPLE) {
        size_t n = p->as.list.count;
        bool fits = subject->kind == PLUM_TY_TUPLE && subject->as.tuple.count == n;
        if (!fits && !plum_ty_is_loose(subject)) {
            plum_diag_error(c->diags, p->span, "E0417",
                            "this pattern is a tuple of %zu items, but the match is on %s", n,
                            tx(subject, a));
        }
        for (size_t i = 0; i < n; i++) {
            check_pattern(c, p->as.list.items[i], fits ? subject->as.tuple.items[i] : c->t.error);
        }
        p->ty = subject;
        return;
    }
    PlumSymbol *cs_sym = p->kind == PLUM_EXPR_NAME   ? p->symbol
                         : p->kind == PLUM_EXPR_CALL ? p->as.call.callee->symbol
                                                     : NULL;
    if (cs_sym != NULL && cs_sym->kind == PLUM_SYM_CASE) {
        PlumSymbol *kind = cs_sym->owner;
        if (!plum_ty_is_loose(subject) &&
            (subject->kind != PLUM_TY_KIND || subject->as.decl != kind)) {
            plum_diag_error(c->diags, p->span, "E0417",
                            "'%s' is a case of %s, but this match is on %s", cs_sym->name,
                            kind->name, tx(subject, a));
            return;
        }
        const PlumCase *cs = find_case(kind, cs_sym->name);
        size_t given = p->kind == PLUM_EXPR_CALL ? p->as.call.arg_count : 0;
        size_t want = cs != NULL ? cs->param_count : 0;
        if (given != want) {
            plum_diag_error(c->diags, p->span, "E0417",
                            "the case '%s' has %zu value%s, but the pattern names %zu",
                            cs_sym->name, want, want == 1 ? "" : "s", given);
        }
        for (size_t i = 0; i < given && i < want; i++) {
            PlumExpr *bind = p->as.call.args[i].value;
            if (bind->symbol != NULL) {
                bind->symbol->ty = from_syntax(c, cs->params[i].type);
            }
        }
        p->ty = subject;
        return;
    }
    c->range_ok = p;
    PlumTy *t = check_expr(c, p, subject);
    if (p->kind == PLUM_EXPR_RANGE) {
        if (!plum_ty_is_loose(subject) && !is_int_like(subject)) {
            plum_diag_error(c->diags, p->span, "E0417",
                            "a range pattern matches an int, but this match is on %s",
                            tx(subject, a));
        }
        return;
    }
    if (subject->kind == PLUM_TY_JSON && t->kind == PLUM_TY_NONE) {
        /* a JSON null is its own value, not none (#271) */
        plum_diag_warning(c->diags, p->span, "W0404",
                          "a Json is never none, so this pattern never matches; to test for "
                          "JSON's null, call is_null()");
    }
    if (!plum_ty_assignable(t, subject) && !plum_ty_assignable(subject, t)) {
        plum_diag_error(c->diags, p->span, "E0417", "this pattern is %s, but the match is on %s",
                        tx(t, b), tx(subject, a));
    }
}

static PlumTy *check_match(Checker *c, PlumExpr *e, PlumTy *expected) {
    PlumTy *subject = check_expr(c, e->as.match.subject, NULL);
    PlumTy *result = NULL;
    bool is_value = true, mixed = false;
    bool statement = e == c->match_statement;
    for (size_t i = 0; i < e->as.match.arm_count; i++) {
        PlumMatchArm *arm = &e->as.match.arms[i];
        for (size_t k = 0; k < arm->pattern_count; k++) {
            check_pattern(c, arm->patterns[k], subject);
        }
        PlumTy *t;
        if (arm->body->kind == PLUM_STMT_EXPR) {
            t = check_expr(c, arm->body->as.expr, expected);
        } else if (arm->body->kind == PLUM_STMT_THROW) {
            check_stmt(c, arm->body); /* `else => throw E()`: fits any arm's type */
            t = c->t.never;
        } else {
            check_stmt(c, arm->body);
            is_value = false;
            t = c->t.none;
        }
        if (result == NULL) {
            result = t;
        } else if (is_value && !mixed) {
            PlumTy *u = unify(c, result, t);
            if (u == NULL) {
                mixed = true;
                if (!statement) {
                    char x[TYBUF], y[TYBUF];
                    plum_diag_error(c->diags, arm->body->span, "E0402",
                                    "the arms of this match give different types: %s and %s",
                                    tx(result, x), tx(t, y));
                    return c->t.error;
                }
            } else {
                result = u;
            }
        }
    }
    /* A statement's arms may differ: nothing uses its value. */
    return is_value && !mixed && result != NULL ? result : c->t.none;
}

/* What `throw` (a statement or a value) throws must be an error. */
static void check_thrown(Checker *c, PlumExpr *e) {
    PlumTy *t = check_expr(c, e, NULL);
    if (!plum_ty_is_loose(t) && !is_error_tree(t)) {
        char a[TYBUF];
        plum_diag_error(c->diags, e->span, "E0413",
                        "only errors can be thrown, like ValueError(\"...\"); this is %s",
                        tx(t, a));
    }
}

/* Does a value of this type hold a tree object (which tasks can't share)? */
static bool holds_object(const PlumTy *t) {
    switch (t->kind) {
    case PLUM_TY_TREE:
    case PLUM_TY_TRAIT:
        return true;
    case PLUM_TY_LIST:
    case PLUM_TY_SET:
    case PLUM_TY_OPTIONAL:
    case PLUM_TY_DEQUE:
    case PLUM_TY_HEAP:
    case PLUM_TY_COUNTER:
        return holds_object(t->as.elem);
    case PLUM_TY_MAP:
        return holds_object(t->as.map.key) || holds_object(t->as.map.value);
    case PLUM_TY_TUPLE:
        for (size_t i = 0; i < t->as.tuple.count; i++) {
            if (holds_object(t->as.tuple.items[i])) {
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

/* Spec 12.3: a task gets its own copies of what it is given, so it can't be
 * given a tree object (objects are shared); channels carry values between tasks. */
static void check_spawn_args(Checker *c, const PlumExpr *call) {
    if (call->kind != PLUM_EXPR_CALL) {
        return;
    }
    const PlumExpr *callee = call->as.call.callee;
    if (callee->kind == PLUM_EXPR_FIELD && callee->as.field.object->ty != NULL &&
        holds_object(callee->as.field.object->ty)) {
        plum_diag_error(c->diags, callee->span, "E0426",
                        "a task can't run a method of an object, since tasks don't share "
                        "objects; give it the values it needs instead");
        return;
    }
    for (size_t i = 0; i < call->as.call.arg_count; i++) {
        const PlumExpr *arg = call->as.call.args[i].value;
        if (arg->ty != NULL && holds_object(arg->ty)) {
            char a[TYBUF];
            plum_diag_error(c->diags, arg->span, "E0426",
                            "a task can't be given %s: tasks don't share objects; give it values, "
                            "and send results back through a Channel",
                            tx(arg->ty, a));
        }
    }
}

/*
 * A name that isn't a value, used as one: a type, tree, trait, kind,
 * module or built-in function. Its uses as a callee, a type or `a.b` are
 * checked before they get here, so here it is an error (E0433). Returns
 * whether it was reported.
 */
static bool not_a_value(Checker *c, const PlumExpr *e) {
    const PlumSymbol *sym = e->symbol;
    const char *n = sym->name;
    switch (sym->kind) {
    case PLUM_SYM_BUILTIN_TYPE:
        if (strcmp(n, "Channel") == 0) {
            plum_diag_error(c->diags, e->span, "E0433",
                            "'Channel' is a type, not a value; call it to make a channel, like "
                            "'Channel[int]()'");
        } else {
            plum_diag_error(c->diags, e->span, "E0433", "'%s' is a type, not a value", n);
        }
        return true;
    case PLUM_SYM_TREE:
        plum_diag_error(c->diags, e->span, "E0433",
                        "'%s' is a tree, not a value; call it to make an object, like '%s(...)', "
                        "or wrap that in a lambda",
                        n, n);
        return true;
    case PLUM_SYM_TRAIT:
    case PLUM_SYM_KIND:
        plum_diag_error(c->diags, e->span, "E0433", "'%s' is %s, not a value%s", n,
                        plum_symbol_kind_text(sym->kind),
                        sym->kind == PLUM_SYM_KIND ? "; use one of its cases, like Kind.Case" : "");
        return true;
    case PLUM_SYM_MODULE:
        plum_diag_error(c->diags, e->span, "E0433",
                        "'%s' is a module, not a value; use what it has, like '%s.name'", n, n);
        return true;
    case PLUM_SYM_BUILTIN_FUNC:
        plum_diag_error(c->diags, e->span, "E0433",
                        "the built-in function '%s' can't be used as a value; wrap it in a "
                        "lambda that calls it, like '(x: str) => %s(x)'",
                        n, n);
        return true;
    default:
        return false;
    }
}

/*
 * `x is T` (spec 4.9): for an optional x, whether it is none (`x is none`)
 * or holds a value (`x is T`, its own T); for a trait or tree value, and
 * an optional one, whether its object's tree is or extends T, or has the
 * trait T. Anything else always gives the same answer: E0434.
 */
static void check_is(Checker *c, PlumExpr *e) {
    PlumTy *vt = check_expr(c, e->as.cast.value, NULL);
    PlumTy *target = from_syntax(c, e->as.cast.type);
    if (plum_ty_is_loose(vt) || plum_ty_is_loose(target)) {
        return;
    }
    char a[TYBUF], b[TYBUF];
    bool object = target->kind == PLUM_TY_TREE || target->kind == PLUM_TY_TRAIT;
    if (vt->kind == PLUM_TY_OPTIONAL) {
        PlumTy *inner = vt->as.elem;
        if (target->kind == PLUM_TY_NONE || plum_ty_equal(target, inner) ||
            (object && (inner->kind == PLUM_TY_TREE || inner->kind == PLUM_TY_TRAIT))) {
            return;
        }
        char d[TYBUF];
        plum_diag_error(c->diags, e->span, "E0434",
                        "%s holds %s or none, never %s, so this is always bad; ask 'is none' "
                        "or 'is %s'",
                        tx(vt, a), tx(inner, b), tx(target, d), tx(inner, b));
        return;
    }
    if (object && (vt->kind == PLUM_TY_TREE || vt->kind == PLUM_TY_TRAIT)) {
        return;
    }
    if (target->kind == PLUM_TY_NONE) {
        plum_diag_error(c->diags, e->span, "E0434",
                        "this is %s, which is never none, so 'is none' is always bad; only an "
                        "optional type like %s? can be none",
                        tx(vt, a), tx(vt, b));
        return;
    }
    if (vt->kind == PLUM_TY_JSON || vt->kind == PLUM_TY_UNKNOWN) {
        return; /* left to the compiler */
    }
    plum_diag_error(c->diags, e->span, "E0434",
                    "this is always %s, so 'is %s' always gives the same answer; 'is' tests "
                    "an optional, trait or tree value",
                    tx(vt, a), tx(target, b));
}

static PlumTy *check_expr(Checker *c, PlumExpr *e, PlumTy *expected) {
    PlumTy *t = c->t.error;
    char a[TYBUF];
    switch (e->kind) {
    case PLUM_EXPR_INT:
        t = expected != NULL && expected->kind == PLUM_TY_BYTE && e->as.i >= 0 && e->as.i <= 255
                ? c->t.byte
                : c->t.integer;
        break;
    case PLUM_EXPR_FLOAT:
        t = c->t.floating;
        break;
    case PLUM_EXPR_STRING:
        t = c->t.str;
        break;
    case PLUM_EXPR_INTERP:
        for (size_t i = 0; i < e->as.interp.count; i++) {
            const PlumInterpPart *part = &e->as.interp.parts[i];
            if (part->expr != NULL) {
                check_expr(c, part->expr, NULL);
            }
            /* a width or precision from an expression: "{x:<{w}.{p}}" */
            if (part->width != NULL) {
                expect_type(c, part->width, c->t.integer);
            }
            if (part->precision != NULL) {
                expect_type(c, part->precision, c->t.integer);
            }
        }
        t = c->t.str;
        break;
    case PLUM_EXPR_BOOL:
        t = c->t.boolean;
        break;
    case PLUM_EXPR_NONE:
        t = c->t.none;
        break;
    case PLUM_EXPR_NAME: {
        PlumSymbol *sym = e->symbol;
        if (sym == NULL) {
            t = c->t.error;
        } else if (sym->ty != NULL) {
            t = sym->ty;
        } else if (sym->kind == PLUM_SYM_FUNC && sym->decl != NULL) {
            sym->ty = signature(c, &sym->decl->as.branch);
            t = sym->ty;
        } else if (sym->kind == PLUM_SYM_NATIVE) {
            bool method;
            const PlumNativeFunction *fn = plum_callee_native(e, &method);
            const PlumNativeConstant *k = plum_expr_native_constant(e);
            t = fn != NULL  ? native_type(c, fn, false)
                : k != NULL ? native_constant_type(c, k)
                            : c->t.error;
            sym->ty = t;
        } else if (sym->kind == PLUM_SYM_VAR || sym->kind == PLUM_SYM_CONST) {
            /* A module variable used, in a lambda, before its own
             * declaration has given it a type: in its own value, or above
             * it. Its value's type can't be used before it is worked out. */
            plum_diag_error(c->diags, e->span, "E0409",
                            "the type of '%s' isn't known here: it is used before its "
                            "declaration gives it one; write its type, like 'plant %s: (int) -> "
                            "int = ...', or make it a 'branch'",
                            sym->name, sym->name);
            t = c->t.error;
        } else if (not_a_value(c, e)) {
            t = c->t.error;
        } else {
            t = c->t.unknown; /* types, built-ins as values: checked where they are used */
        }
        break;
    }
    case PLUM_EXPR_SELF:
        t = c->self_tree != NULL ? plum_ty_named(&c->t, PLUM_TY_TREE, c->self_tree) : c->t.error;
        break;
    case PLUM_EXPR_SUPER: {
        PlumSymbol *parent = c->self_tree != NULL ? parent_tree(c->self_tree) : NULL;
        if (c->self_tree != NULL && parent == NULL) {
            plum_diag_error(c->diags, e->span, "E0415",
                            "'super' needs a parent tree, but %s has none", c->self_tree->name);
        }
        t = parent != NULL ? plum_ty_named(&c->t, PLUM_TY_TREE, parent) : c->t.error;
        break;
    }
    case PLUM_EXPR_LIST:
        t = check_list(c, e, expected);
        break;
    case PLUM_EXPR_MAP:
        t = check_map(c, e, expected);
        break;
    case PLUM_EXPR_TUPLE:
        t = check_tuple(c, e, expected);
        break;
    case PLUM_EXPR_UNARY:
        t = check_unary(c, e);
        break;
    case PLUM_EXPR_BINARY:
        t = check_binary(c, e);
        break;
    case PLUM_EXPR_RANGE: {
        bool open_ended = e->as.range.low == NULL || e->as.range.high == NULL;
        if (open_ended && e != c->slice_ok) {
            plum_diag_error(c->diags, e->span, "E0418",
                            "only a slice can leave out an end of its range, like xs[1..] or "
                            "xs[..3]; a range anywhere else needs both");
        } else if (e != c->range_ok) {
            plum_diag_error(c->diags, e->span, "E0418",
                            "a range can only be used in a for loop, a slice, with 'in', as a "
                            "match pattern or in list(...); it isn't a value of its own");
        }
        /* a range that counts: a for loop's or list(...)'s (a slice's has
         * its own errors); out of place, it is one error (E0418), not a
         * second for its step */
        bool counts = e == c->step_ok;
        bool step_ok = counts || e != c->range_ok;
        PlumTy *lo =
            e->as.range.low != NULL ? check_expr(c, e->as.range.low, c->t.integer) : c->t.integer;
        PlumTy *hi =
            e->as.range.high != NULL ? check_expr(c, e->as.range.high, c->t.integer) : c->t.integer;
        if ((!plum_ty_is_loose(lo) && !is_int_like(lo)) ||
            (!plum_ty_is_loose(hi) && !is_int_like(hi))) {
            char b[TYBUF];
            plum_diag_error(c->diags, e->span, "E0403", "a range needs int ends, found %s and %s",
                            tx(lo, a), tx(hi, b));
        }
        if (e->as.range.step != NULL) {
            check_step(c, e, step_ok);
        }
        if (counts) {
            warn_empty_range(c, e);
        }
        t = c->t.range;
        break;
    }
    case PLUM_EXPR_IS:
        check_is(c, e);
        t = c->t.boolean;
        break;
    case PLUM_EXPR_AS: {
        PlumTy *from = check_expr(c, e->as.cast.value, NULL);
        PlumTy *to = from_syntax(c, e->as.cast.type);
        if (!plum_ty_is_loose(from) && !plum_ty_is_loose(to) &&
            !(plum_ty_is_numeric(from) && plum_ty_is_numeric(to))) {
            char b[TYBUF];
            plum_diag_error(c->diags, e->span, "E0416",
                            "'as' converts between numbers; for %s to %s use %s(...)", tx(from, a),
                            tx(to, b), tx(to, b));
        }
        t = to;
        break;
    }
    case PLUM_EXPR_CALL:
        t = check_call(c, e, expected);
        break;
    case PLUM_EXPR_INDEX:
        t = check_index(c, e);
        break;
    case PLUM_EXPR_FIELD:
        t = check_field(c, e);
        break;
    case PLUM_EXPR_LAMBDA:
        t = check_lambda(c, e, expected);
        break;
    case PLUM_EXPR_IF:
        t = check_if_expr(c, e, expected);
        break;
    case PLUM_EXPR_TRY: {
        PlumTy *inner = check_expr(c, e->as.inner, NULL);
        t = plum_ty_is_loose(inner) || inner->kind == PLUM_TY_NONE
                ? inner
                : plum_ty_wrap(&c->t, PLUM_TY_OPTIONAL, inner);
        break;
    }
    case PLUM_EXPR_THROW:
        check_thrown(c, e->as.inner);
        t = c->t.never;
        break;
    case PLUM_EXPR_SPAWN:
        t = plum_ty_wrap(&c->t, PLUM_TY_TASK, check_expr(c, e->as.inner, NULL));
        check_spawn_args(c, e->as.inner);
        break;
    case PLUM_EXPR_MATCH:
        t = check_match(c, e, expected);
        break;
    case PLUM_EXPR_WILDCARD:
    case PLUM_EXPR_ERROR:
        t = c->t.error;
        break;
    }
    e->ty = t;
    return t;
}

/* ------------------------------------------------------------------ */
/* Statements                                                          */
/* ------------------------------------------------------------------ */

/* Spec 5.7: a value computed and thrown away is a mistake. */
static void check_unused(Checker *c, const PlumExpr *e) {
    if (e == c->echoed) {
        return;
    }
    switch (e->kind) {
    case PLUM_EXPR_CALL:
    case PLUM_EXPR_SPAWN:
    case PLUM_EXPR_MATCH:
    case PLUM_EXPR_ERROR:
        return;
    case PLUM_EXPR_TRY:
        if (e->as.inner->kind == PLUM_EXPR_CALL) {
            return;
        }
        break;
    case PLUM_EXPR_BINARY:
        if (e->as.binary.op == PLUM_TOK_EQ_EQ) {
            plum_diag_error(c->diags, e->span, "E0401",
                            "this comparison's result is not used; to assign, write '=' instead "
                            "of '=='");
            return;
        }
        break;
    default:
        break;
    }
    plum_diag_error(c->diags, e->span, "E0401",
                    "this value is not used; store it with 'plant name = ...' or pass it to a "
                    "function like drop(...)");
}

/* The names of a pattern that takes a tuple apart, all of type `t`
 * (after an error). */
static void bind_loose(PlumExpr *p, PlumTy *t) {
    for (size_t i = 0; i < p->as.list.count; i++) {
        PlumExpr *item = p->as.list.items[i];
        if (item->kind == PLUM_EXPR_TUPLE) {
            bind_loose(item, t);
        } else if (item->kind == PLUM_EXPR_NAME && item->symbol != NULL) {
            item->symbol->ty = t;
        }
    }
}

/*
 * Give the names of a pattern that takes a tuple of type `t` apart their
 * types: `plant (a, b) = pair`, `for (k, v) in pairs`. The value must be
 * a tuple of as many items, and each nested pattern a tuple in its turn.
 */
static void bind_tuple(Checker *c, PlumExpr *p, PlumTy *t) {
    char a[TYBUF];
    size_t n = p->as.list.count;
    p->ty = t;
    if (plum_ty_is_loose(t)) {
        bind_loose(p, c->t.error);
        return;
    }
    if (t->kind == PLUM_TY_OPTIONAL && t->as.elem->kind == PLUM_TY_TUPLE) {
        plum_diag_error(c->diags, p->span, "E0408",
                        "this may be none (it is %s); check it with 'if plant' before taking "
                        "it apart",
                        tx(t, a));
        bind_loose(p, c->t.error);
        return;
    }
    if (t->kind != PLUM_TY_TUPLE) {
        plum_diag_error(c->diags, p->span, "E0432",
                        "only a tuple can be taken apart into names, but this is %s", tx(t, a));
        bind_loose(p, c->t.error);
        return;
    }
    if (t->as.tuple.count != n) {
        plum_diag_error(c->diags, p->span, "E0432",
                        "%s has %zu items, but %zu names take it apart%s", tx(t, a),
                        t->as.tuple.count, n,
                        n < t->as.tuple.count ? "; write '_' for an item you don't need" : "");
        bind_loose(p, c->t.error);
        return;
    }
    for (size_t i = 0; i < n; i++) {
        PlumExpr *item = p->as.list.items[i];
        PlumTy *it = t->as.tuple.items[i];
        item->ty = it;
        if (item->kind == PLUM_EXPR_TUPLE) {
            bind_tuple(c, item, it);
        } else if (item->kind == PLUM_EXPR_NAME && item->symbol != NULL) {
            if (it->kind == PLUM_TY_NONE) {
                plum_diag_error(c->diags, item->span, "E0409",
                                "can't tell the type of '%s' from none; give the tuple's type, "
                                "like ': (str?, int)'",
                                item->as.name);
                it = c->t.error;
            }
            item->symbol->ty = it;
        }
    }
}

static void check_decl(Checker *c, PlumStmt *s) {
    PlumSymbol *sym = s->symbol;
    if (s->as.decl.pattern != NULL) {
        /* plant (a, b) = pair */
        PlumTy *declared = s->as.decl.type != NULL ? from_syntax(c, s->as.decl.type) : NULL;
        PlumTy *value = c->t.error;
        if (s->as.decl.value != NULL) {
            value = check_expr(c, s->as.decl.value, declared);
        }
        if (declared != NULL && !plum_ty_assignable(value, declared)) {
            mismatch(c, s->as.decl.value->span, declared, value);
        }
        bind_tuple(c, s->as.decl.pattern, declared != NULL ? declared : value);
        return;
    }
    PlumTy *declared = s->as.decl.type != NULL ? from_syntax(c, s->as.decl.type) : NULL;
    if (sym != NULL && declared != NULL) {
        sym->ty = declared; /* a lambda in the value may call it: plant f: (int) -> int = ... */
    }
    PlumTy *value = c->t.error;
    if (s->as.decl.value != NULL) {
        value = check_expr(c, s->as.decl.value, declared);
    }
    PlumTy *t;
    if (declared != NULL) {
        if (!plum_ty_assignable(value, declared)) {
            mismatch(c, s->as.decl.value->span, declared, value);
        }
        t = declared;
    } else if (value->kind == PLUM_TY_NONE) {
        char why[160];
        const char *reason = in_place_reason(s->as.decl.value, why, sizeof why);
        if (reason != NULL) {
            plum_diag_error(c->diags, s->as.decl.value->span, "E0409",
                            "can't tell the type of '%s' from none: %s", s->as.decl.name, reason);
        } else {
            plum_diag_error(c->diags, s->as.decl.value->span, "E0409",
                            "can't tell the type of '%s' from none; write it, like 'plant %s: "
                            "str? = none'",
                            s->as.decl.name, s->as.decl.name);
        }
        t = c->t.error;
    } else {
        t = value;
    }
    if (sym != NULL) {
        sym->ty = t;
    }
}

static void check_assign(Checker *c, PlumStmt *s) {
    PlumExpr *target = s->as.assign.target;
    PlumTokenKind op = s->as.assign.op;
    if (target->kind == PLUM_EXPR_TUPLE) {
        /* (a, b) = (b, a): the value must fit the names' types, item by item */
        PlumTy *want = check_expr(c, target, NULL);
        PlumTy *vt = check_expr(c, s->as.assign.value, want);
        if (!plum_ty_is_loose(vt) && vt->kind != PLUM_TY_TUPLE) {
            char a[TYBUF];
            plum_diag_error(c->diags, s->as.assign.value->span, "E0432",
                            "only a tuple can be taken apart into names, but this is %s",
                            tx(vt, a));
        } else if (!plum_ty_assignable(vt, want)) {
            mismatch(c, s->as.assign.value->span, want, vt);
        }
        return;
    }
    PlumTy *tt = check_expr(c, target, NULL);
    if (target->kind == PLUM_EXPR_INDEX && target->as.index.object->ty != NULL &&
        target->as.index.object->ty->kind == PLUM_TY_STR) {
        /* s[i] = ...: a str is a value that never changes (3.1) */
        const PlumExpr *str = target->as.index.object;
        if (str->kind == PLUM_EXPR_NAME) {
            const char *n = str->as.name;
            plum_diag_error(c->diags, target->span, "E0304",
                            "can't change part of a string: strings don't change; build a new "
                            "one, like %s = %s[0..i] + \"x\" + %s[i + 1..len(%s)]",
                            n, n, n, n);
        } else {
            plum_diag_error(c->diags, target->span, "E0304",
                            "can't change part of a string: strings don't change; build a new "
                            "one from slices and '+', and assign it in place of the old one");
        }
        check_expr(c, s->as.assign.value, NULL);
        return;
    }
    if (target->kind == PLUM_EXPR_INDEX && target->as.index.object->ty != NULL &&
        target->as.index.object->ty->kind == PLUM_TY_COUNTER) {
        /* c[x] = n: counts change through add() and remove(), which keep
         * every count 1 or more */
        const char *n = name_of(target->as.index.object);
        plum_diag_error(c->diags, target->span, "E0410",
                        "a counter's counts can't be assigned; count with %s.add(value, times), "
                        "or take a value out with %s.remove(value)",
                        n != NULL ? n : "c", n != NULL ? n : "c");
        check_expr(c, s->as.assign.value, NULL);
        return;
    }
    if (op == PLUM_TOK_EQ) {
        expect_type(c, s->as.assign.value, tt);
        return;
    }
    /* x op= y is x = x op y, and the result must still fit in x. */
    PlumTokenKind bin;
    switch (op) {
    case PLUM_TOK_PLUS_EQ:
        bin = PLUM_TOK_PLUS;
        break;
    case PLUM_TOK_MINUS_EQ:
        bin = PLUM_TOK_MINUS;
        break;
    case PLUM_TOK_STAR_EQ:
        bin = PLUM_TOK_STAR;
        break;
    case PLUM_TOK_SLASH_EQ:
        bin = PLUM_TOK_SLASH;
        break;
    case PLUM_TOK_SLASH_SLASH_EQ:
        bin = PLUM_TOK_SLASH_SLASH;
        break;
    case PLUM_TOK_PERCENT_EQ:
        bin = PLUM_TOK_PERCENT;
        break;
    case PLUM_TOK_STAR_STAR_EQ:
        bin = PLUM_TOK_STAR_STAR;
        break;
    case PLUM_TOK_AMP_EQ:
        bin = PLUM_TOK_AMP;
        break;
    case PLUM_TOK_PIPE_EQ:
        bin = PLUM_TOK_PIPE;
        break;
    case PLUM_TOK_CARET_EQ:
        bin = PLUM_TOK_CARET;
        break;
    case PLUM_TOK_LESS_LESS_EQ:
        bin = PLUM_TOK_LESS_LESS;
        break;
    default:
        bin = PLUM_TOK_GREATER_GREATER;
        break;
    }
    PlumTy *vt = check_expr(c, s->as.assign.value, NULL);
    PlumTy *rt = binary_type(c, bin, tt, vt, s->span);
    if (!plum_ty_assignable(rt, tt)) {
        char a[TYBUF], b[TYBUF];
        const char *n = name_of(target);
        if (op == PLUM_TOK_SLASH_EQ && tt->kind == PLUM_TY_INT) {
            plum_diag_error(c->diags, s->span, "E0402",
                            "'/=' makes a float, but '%s' is an int; use '//=' to divide whole "
                            "numbers",
                            n ? n : "the target");
        } else {
            plum_diag_error(c->diags, s->span, "E0402", "'%s' makes %s, but '%s' is %s",
                            plum_token_kind_text(op), tx(rt, a), n ? n : "the target", tx(tt, b));
        }
    }
}

/* Is `e` a call of xs.enumerate() on a list? */
static bool is_enumerate(const PlumExpr *e) {
    return e->kind == PLUM_EXPR_CALL && e->as.call.arg_count == 0 &&
           e->as.call.callee->kind == PLUM_EXPR_FIELD &&
           strcmp(e->as.call.callee->as.field.name, "enumerate") == 0;
}

static void check_for(Checker *c, PlumStmt *s) {
    PlumExpr *iterable = s->as.for_.iterable;
    if (is_enumerate(iterable)) {
        /* for i, x in items.enumerate(): a position and an item */
        PlumExpr *callee = iterable->as.call.callee;
        PlumTy *list = check_expr(c, callee->as.field.object, NULL);
        PlumTy *elem = c->t.unknown;
        if (list->kind == PLUM_TY_LIST) {
            elem = list->as.elem;
        } else if (!plum_ty_is_loose(list)) {
            char a[TYBUF];
            plum_diag_error(c->diags, callee->span, "E0412", "enumerate() needs a list, not %s",
                            tx(list, a));
        }
        callee->ty = c->t.unknown;
        iterable->ty = list;
        bool pair = s->as.for_.second != NULL || s->as.for_.second_pattern != NULL;
        if (s->symbol != NULL) {
            s->symbol->ty = pair ? c->t.integer : elem;
        }
        if (s->symbol2 != NULL) {
            s->symbol2->ty = elem;
        }
        if (s->as.for_.first_pattern != NULL) {
            bind_tuple(c, s->as.for_.first_pattern, pair ? c->t.integer : elem);
        }
        if (s->as.for_.second_pattern != NULL) {
            bind_tuple(c, s->as.for_.second_pattern, elem);
        }
        if (!pair) {
            plum_diag_error(c->diags, s->span, "E0412",
                            "enumerate() gives a position and an item: write 'for i, x in "
                            "items.enumerate()', or 'for x in items' for the items alone");
        }
        check_stmt(c, s->as.for_.body);
        return;
    }
    c->range_ok = iterable;
    c->step_ok = iterable;
    PlumTy *it = check_expr(c, iterable, NULL);
    PlumTy *first = c->t.unknown, *second = NULL;
    bool two = s->as.for_.second != NULL || s->as.for_.second_pattern != NULL;
    char a[TYBUF];
    switch (it->kind) {
    case PLUM_TY_RANGE:
        first = c->t.integer;
        break;
    case PLUM_TY_LIST:
    case PLUM_TY_SET:
    case PLUM_TY_CHANNEL:
    case PLUM_TY_DEQUE:
    case PLUM_TY_HEAP:
        first = it->as.elem;
        break;
    case PLUM_TY_COUNTER:
        first = it->as.elem;
        second = c->t.integer; /* for value, count in c */
        break;
    case PLUM_TY_STR:
        first = c->t.str;
        break;
    case PLUM_TY_MAP:
        first = it->as.map.key;
        second = it->as.map.value;
        break;
    case PLUM_TY_ERROR:
    case PLUM_TY_UNKNOWN:
        first = c->t.unknown;
        second = c->t.unknown;
        break;
    case PLUM_TY_OPTIONAL:
        plum_diag_error(c->diags, s->as.for_.iterable->span, "E0412",
                        "this may be none; check it with 'if plant' before looping over it");
        first = second = c->t.error;
        break;
    default:
        plum_diag_error(c->diags, s->as.for_.iterable->span, "E0412",
                        "can't loop over %s; loop over a range, a list, a set, a map or a str",
                        tx(it, a));
        first = second = c->t.error;
        break;
    }
    if (two && second == NULL) {
        plum_diag_error(c->diags, s->span, "E0412",
                        "two loop names need a map; for a position and a value write 'for i, x "
                        "in items.enumerate()'");
        second = c->t.error;
    }
    if (s->symbol != NULL) {
        s->symbol->ty = first;
    }
    if (s->symbol2 != NULL) {
        s->symbol2->ty = second;
    }
    if (s->as.for_.first_pattern != NULL) {
        bind_tuple(c, s->as.for_.first_pattern, first);
    }
    if (s->as.for_.second_pattern != NULL) {
        bind_tuple(c, s->as.for_.second_pattern, second);
    }
    check_stmt(c, s->as.for_.body);
}

/* A return in a block lambda whose result comes from its returns. */
static void return_in_lambda(Checker *c, Returns *r, PlumStmt *s) {
    PlumExpr *value = s->as.expr;
    char a[TYBUF], b[TYBUF];
    if (value == NULL) {
        if (!r->has_bare) {
            r->has_bare = true;
            r->bare = s->span;
        }
    } else {
        PlumTy *t = check_expr(c, value, NULL);
        if (r->reported) {
            return;
        }
        if (r->ty == NULL) {
            r->ty = t;
        } else {
            PlumTy *u = unify(c, r->ty, t);
            if (u == NULL) {
                plum_diag_error(c->diags, value->span, "E0402",
                                "this lambda returns %s here but %s before; its returns must "
                                "agree on one type, or give the lambda its type with "
                                "'plant f: (...) -> type = ...'",
                                tx(t, a), tx(r->ty, b));
                r->reported = true;
                return;
            }
            r->ty = u;
        }
    }
    if (r->has_bare && r->ty != NULL && !r->reported) {
        plum_diag_error(c->diags, r->bare, "E0411",
                        "this 'return' gives no value, but the lambda returns %s elsewhere; "
                        "every return needs a value",
                        tx(r->ty, a));
        r->reported = true;
    }
}

static void check_return(Checker *c, PlumStmt *s) {
    PlumTy *want = c->result;
    PlumExpr *value = s->as.expr;
    if (want == NULL && c->returns != NULL) {
        return_in_lambda(c, c->returns, s);
        return;
    }
    if (want == NULL) {
        if (value != NULL) {
            check_expr(c, value, NULL);
        }
        return;
    }
    if (plum_ty_is_loose(want)) {
        if (value != NULL) {
            check_expr(c, value, NULL);
        }
        return;
    }
    char a[TYBUF];
    if (want->kind == PLUM_TY_NONE) {
        if (value != NULL) {
            check_expr(c, value, NULL);
            plum_diag_error(c->diags, value->span, "E0411",
                            "this function returns nothing; to return a value, add '-> type' to "
                            "its signature");
        }
        return;
    }
    if (value == NULL) {
        plum_diag_error(c->diags, s->span, "E0411", "this function must return %s", tx(want, a));
        return;
    }
    expect_type(c, value, want);
}

static void check_catch_type(Checker *c, const PlumCatch *cat) {
    const PlumType *type = cat->type;
    PlumSymbol *binding = cat->symbol;
    PlumTy *t = type != NULL         ? from_syntax(c, type)
                : cat->error != NULL ? plum_ty_named(&c->t, PLUM_TY_TREE, cat->error)
                                     : c->t.unknown;
    if (!plum_ty_is_loose(t) && !is_error_tree(t)) {
        char a[TYBUF];
        plum_diag_error(c->diags, type->span, "E0413",
                        "only errors can be caught; %s doesn't extend Error", tx(t, a));
        t = c->t.error;
    }
    if (binding != NULL) {
        binding->ty = t;
    }
}

/*
 * W0403: a function that changes a list, map or set parameter in place,
 * `xs.push(1)` or `xs[0] = 1`, and never reads it otherwise, changes its
 * own copy for nothing (spec 6.3): the caller's value stays as it was.
 */
typedef struct ParamUse {
    const PlumSymbol *param;
    size_t names;   /* every mention */
    size_t changes; /* the ones that change it in place */
    const PlumStmt *sites[8];
    size_t site_count;
} ParamUse;

/* The name under `xs[i][j]`, if it is `param`. */
static bool based_on(const PlumExpr *e, const PlumSymbol *param) {
    while (e->kind == PLUM_EXPR_INDEX) {
        e = e->as.index.object;
    }
    return e->kind == PLUM_EXPR_NAME && e->symbol == param;
}

static bool param_name_visit(const PlumExpr *e, void *ctx) {
    ParamUse *u = ctx;
    if (e->kind == PLUM_EXPR_NAME && e->symbol == u->param) {
        u->names++;
    }
    return false;
}

static bool param_change_visit(const PlumStmt *s, void *ctx) {
    ParamUse *u = ctx;
    char why[160];
    bool change =
        (s->kind == PLUM_STMT_ASSIGN && s->as.assign.target->kind == PLUM_EXPR_INDEX &&
         based_on(s->as.assign.target, u->param)) ||
        (s->kind == PLUM_STMT_EXPR && in_place_reason(s->as.expr, why, sizeof why) != NULL &&
         based_on(s->as.expr->as.call.callee->as.field.object, u->param));
    if (change) {
        u->changes++;
        if (u->site_count < sizeof u->sites / sizeof u->sites[0]) {
            u->sites[u->site_count++] = s;
        }
    }
    return false;
}

static void warn_param_changes(Checker *c, const PlumBranch *b) {
    for (size_t i = 0; i < b->param_count; i++) {
        const PlumSymbol *param = b->params[i].symbol;
        if (param == NULL || param->ty == NULL) {
            continue;
        }
        const char *what = param->ty->kind == PLUM_TY_LIST      ? "list"
                           : param->ty->kind == PLUM_TY_MAP     ? "map"
                           : param->ty->kind == PLUM_TY_SET     ? "set"
                           : param->ty->kind == PLUM_TY_DEQUE   ? "deque"
                           : param->ty->kind == PLUM_TY_HEAP    ? "heap"
                           : param->ty->kind == PLUM_TY_COUNTER ? "counter"
                                                                : NULL;
        if (what == NULL) {
            continue;
        }
        ParamUse u = {param, 0, 0, {NULL}, 0};
        Walk w = {param_name_visit, param_change_visit, &u};
        walk_stmt(b->body, &w);
        walk_expr(b->arrow, &w);
        if (u.changes == 0 || u.names > u.changes) {
            continue; /* read afterwards (returned, say): the copy is used */
        }
        for (size_t k = 0; k < u.site_count; k++) {
            const PlumStmt *s = u.sites[k];
            const PlumExpr *at = s->kind == PLUM_STMT_ASSIGN ? s->as.assign.target : s->as.expr;
            plum_diag_warning(c->diags, at->span, "W0403",
                              "this changes the function's own copy of the parameter '%s', "
                              "never the caller's %s, and the copy isn't used after; return "
                              "the changed %s instead",
                              param->name, what, what);
        }
    }
}

/*
 * Statements in order. After `if a == none { return }`, a is not none
 * for the rest of them (spec 3.3).
 */
static void check_stmts(Checker *c, PlumStmt *const *stmts, size_t count) {
    Fact saved[64];
    size_t k = 0;
    for (size_t i = 0; i < count; i++) {
        PlumStmt *s = stmts[i];
        check_stmt(c, s);
        if (s->kind != PLUM_STMT_IF || i + 1 == count) {
            continue;
        }
        bool then_leaves = leaves(s->as.if_.then);
        bool else_leaves = s->as.if_.otherwise != NULL && leaves(s->as.if_.otherwise);
        if (then_leaves == else_leaves) {
            continue;
        }
        Fact facts[MAX_FACTS];
        size_t n = facts_of(s->as.if_.cond, !then_leaves, facts, 0);
        if (n > 64 - k) {
            n = 64 - k;
        }
        Region rest = {NULL, NULL, stmts + i + 1, count - i - 1};
        k += narrow(c, facts, n, &rest, saved + k);
    }
    unnarrow(c, saved, k);
}

static void check_stmt(Checker *c, PlumStmt *s) {
    switch (s->kind) {
    case PLUM_STMT_EXPR:
        if (s->as.expr->kind == PLUM_EXPR_MATCH) {
            c->match_statement = s->as.expr; /* its arms may give different types */
        }
        check_expr(c, s->as.expr, NULL);
        check_unused(c, s->as.expr);
        break;
    case PLUM_STMT_DECL:
        check_decl(c, s);
        break;
    case PLUM_STMT_ASSIGN:
        check_assign(c, s);
        break;
    case PLUM_STMT_BLOCK:
        check_stmts(c, s->as.block.stmts, s->as.block.count);
        break;
    case PLUM_STMT_IF:
        expect_bool(c, s->as.if_.cond, "the condition of 'if'");
        check_stmt_narrowed(c, s->as.if_.cond, true, s->as.if_.then);
        if (s->as.if_.otherwise != NULL) {
            check_stmt_narrowed(c, s->as.if_.cond, false, s->as.if_.otherwise);
        }
        break;
    case PLUM_STMT_IF_PLANT: {
        PlumTy *t = check_expr(c, s->as.if_.value, NULL);
        PlumTy *inner = c->t.error;
        if (t->kind == PLUM_TY_OPTIONAL) {
            inner = t->as.elem;
        } else if (is_narrowed(c, s->as.if_.value)) {
            inner = t; /* a condition already showed it isn't none */
        } else if (!plum_ty_is_loose(t)) {
            char a[TYBUF];
            plum_diag_error(c->diags, s->as.if_.value->span, "E0408",
                            "'if plant' unwraps a value that may be none, but this is always %s; "
                            "use 'plant' instead",
                            tx(t, a));
            inner = t;
        }
        if (s->symbol != NULL) {
            s->symbol->ty = inner;
        }
        check_stmt(c, s->as.if_.then);
        if (s->as.if_.otherwise != NULL) {
            check_stmt(c, s->as.if_.otherwise);
        }
        break;
    }
    case PLUM_STMT_WHILE:
        if (s->as.while_.name != NULL) {
            /* while plant x = value: x is the value's T while it isn't none */
            PlumTy *t = check_expr(c, s->as.while_.value, NULL);
            PlumTy *inner = c->t.error;
            if (t->kind == PLUM_TY_OPTIONAL) {
                inner = t->as.elem;
            } else if (!plum_ty_is_loose(t)) {
                char a[TYBUF];
                plum_diag_error(c->diags, s->as.while_.value->span, "E0408",
                                "'while plant' unwraps a value that may be none, but this is "
                                "always %s, so the loop would never end; use 'while good' and "
                                "'break'",
                                tx(t, a));
                inner = t;
            }
            if (s->symbol != NULL) {
                s->symbol->ty = inner;
            }
            check_stmt(c, s->as.while_.body);
            break;
        }
        expect_bool(c, s->as.while_.cond, "the condition of 'while'");
        check_stmt(c, s->as.while_.body);
        break;
    case PLUM_STMT_FOR:
        check_for(c, s);
        break;
    case PLUM_STMT_RETURN:
        check_return(c, s);
        break;
    case PLUM_STMT_THROW:
        check_thrown(c, s->as.expr);
        break;
    case PLUM_STMT_TRY:
        check_stmt(c, s->as.try_.body);
        for (size_t i = 0; i < s->as.try_.catch_count; i++) {
            PlumCatch *cat = &s->as.try_.catches[i];
            check_catch_type(c, cat);
            check_stmt(c, cat->body);
        }
        if (s->as.try_.finally != NULL) {
            check_stmt(c, s->as.try_.finally);
        }
        break;
    case PLUM_STMT_BRANCH:
        if (c->result != NULL || c->self_tree != NULL) {
            /* A function inside a function is checked where it stands. */
            PlumTy *sig = signature(c, &s->as.branch);
            if (s->symbol != NULL) {
                s->symbol->ty = sig;
            }
            swap_narrowed_vars(c);
            check_function(c, &s->as.branch, sig, NULL);
            swap_narrowed_vars(c);
        }
        break; /* module functions are checked after the top level */
    case PLUM_STMT_TREE:
    case PLUM_STMT_TRAIT:
    case PLUM_STMT_KIND:
    case PLUM_STMT_SEED:
    case PLUM_STMT_BREAK:
    case PLUM_STMT_CONTINUE:
    case PLUM_STMT_ERROR:
        break;
    }
}

/* A foreign function's signature: only what C can take (docs/ffi.md). */
static void check_foreign(Checker *c, const PlumBranch *b, const PlumTy *sig) {
    if (b->param_count > PLUM_FFI_MAX_ARGS) {
        plum_diag_error(c->diags, b->params[PLUM_FFI_MAX_ARGS].span, "E0804",
                        "foreign function '%s' has %zu parameters; a foreign function has at "
                        "most %d",
                        b->name, b->param_count, PLUM_FFI_MAX_ARGS);
    }
    for (size_t i = 0; i < b->param_count; i++) {
        const PlumParam *p = &b->params[i];
        const PlumTy *t = sig->as.func.params[i].ty;
        char code = plum_ty_is_loose(t) ? 'i' : plum_ty_ffi_code(t);
        char buf[TYBUF];
        if (p->fallback != NULL) {
            plum_diag_error(c->diags, p->fallback->span, "E0804",
                            "a foreign function's parameter can't have a default; C gets "
                            "every argument");
        } else if (code == 0 || code == 'n') {
            plum_diag_error(c->diags, p->type != NULL ? p->type->span : p->span, "E0803",
                            "a foreign function's parameter can't have the type %s; C takes "
                            "int, float, bool, str, str?, Pointer or Pointer?",
                            tx(t, buf));
        }
    }
    const PlumTy *r = sig->as.func.result;
    if (!plum_ty_is_loose(r) && plum_ty_ffi_code(r) == 0) {
        char buf[TYBUF];
        plum_diag_error(c->diags, b->result != NULL ? b->result->span : b->span, "E0803",
                        "a foreign function's result can't have the type %s; C gives int, "
                        "float, bool, str, str?, Pointer, Pointer? or nothing",
                        tx(r, buf));
    }
}

static void check_function(Checker *c, PlumBranch *b, PlumTy *sig, PlumSymbol *self_tree) {
    if (b->foreign != NULL) {
        check_foreign(c, b, sig);
    }
    PlumTy *outer_result = c->result;
    Returns *outer_returns = c->returns;
    c->returns = NULL;
    PlumSymbol *outer_self = c->self_tree;
    c->result = sig->as.func.result;
    if (self_tree != NULL) {
        c->self_tree = self_tree;
    }
    for (size_t i = 0; i < b->param_count; i++) {
        PlumParam *p = &b->params[i];
        if (p->symbol != NULL) {
            p->symbol->ty = sig->as.func.params[i].ty;
        }
        if (p->fallback != NULL) {
            expect_type(c, p->fallback, sig->as.func.params[i].ty);
        }
    }
    if (b->arrow != NULL) {
        PlumTy *want = sig->as.func.result;
        if (want->kind == PLUM_TY_NONE) {
            check_expr(c, b->arrow, NULL);
        } else {
            expect_type(c, b->arrow, want);
        }
    } else if (b->body != NULL) {
        check_stmt(c, b->body);
    }
    warn_param_changes(c, b);
    c->result = outer_result;
    c->returns = outer_returns;
    c->self_tree = outer_self;
}

/* ------------------------------------------------------------------ */
/* Trees and traits                                                    */
/* ------------------------------------------------------------------ */

/* The method `name` a tree actually runs: its own or a parent's, else a
 * trait's default. NULL when there is none (a trait method left out). */
static const PlumBranch *method_impl(const PlumSymbol *tree, const char *name) {
    for (const PlumSymbol *t = tree; t != NULL && t->decl != NULL; t = parent_tree(t)) {
        const PlumStmt *s = t->decl;
        for (size_t i = 0; i < s->as.tree.method_count; i++) {
            if (s->as.tree.methods[i].name == name) {
                return &s->as.tree.methods[i];
            }
        }
    }
    const PlumBranch *m = find_method(tree, name, 0);
    return m != NULL && (m->body != NULL || m->arrow != NULL) ? m : NULL;
}

static void signature_text(Checker *c, const PlumBranch *m, char *buf, size_t size) {
    char t[TYBUF];
    tx(m->ty != NULL ? m->ty : signature(c, m), t);
    snprintf(buf, size, "%s%s", m->name, strncmp(t, "branch", 6) == 0 ? t + 6 : t);
}

/* An override or a trait's method must keep its exact type: calls are
 * checked against the declaration the caller sees. */
static void expect_same_signature(Checker *c, const PlumBranch *m, const PlumBranch *base,
                                  const char *base_owner, PlumSpan span) {
    PlumTy *mine = m->ty != NULL ? m->ty : signature(c, m);
    PlumTy *theirs = base->ty != NULL ? base->ty : signature(c, base);
    if (plum_ty_equal(mine, theirs)) {
        return;
    }
    char a[TYBUF * 2], b[TYBUF * 2];
    signature_text(c, m, a, sizeof a);
    signature_text(c, base, b, sizeof b);
    plum_diag_error(c->diags, span, "E0421",
                    "%s must have the same parameters and result as in %s: %s", a, base_owner, b);
}

/* Is `t` the tree `tree` or a tree or trait it extends? */
static bool own_type(const PlumSymbol *tree, const PlumTy *t) {
    return t != NULL && (t->kind == PLUM_TY_TREE || t->kind == PLUM_TY_TRAIT) &&
           plum_tree_extends(tree, t->as.decl);
}

/* Methods the language calls itself have a fixed shape. */
static void check_special_method(Checker *c, const PlumSymbol *tree, const PlumBranch *m,
                                 PlumSpan span) {
    const PlumTy *f = m->ty;
    const char *want = NULL;
    if (strcmp(m->name, "to_str") == 0) {
        if (f->as.func.param_count != 0 || f->as.func.result->kind != PLUM_TY_STR) {
            want = "to_str() -> str";
        }
    } else if (strcmp(m->name, "to_str_precision") == 0) {
        if (f->as.func.param_count != 1 || f->as.func.params[0].ty->kind != PLUM_TY_INT ||
            f->as.func.result->kind != PLUM_TY_STR) {
            want = "to_str_precision(precision: int) -> str";
        }
    } else if (strcmp(m->name, "equals") == 0) {
        const PlumTy *p = f->as.func.param_count == 1 ? f->as.func.params[0].ty : NULL;
        if (!own_type(tree, p) || f->as.func.result->kind != PLUM_TY_BOOL) {
            want = "equals(other: <this tree>) -> bool";
        }
    } else if (strcmp(m->name, "init") == 0) {
        if (f->as.func.result->kind != PLUM_TY_NONE) {
            want = "init(...) with no result";
        }
    } else if (strcmp(m->name, "compare") == 0) {
        const PlumTy *p = f->as.func.param_count == 1 ? f->as.func.params[0].ty : NULL;
        if (!own_type(tree, p) || f->as.func.result->kind != PLUM_TY_INT) {
            want = "compare(other: <this tree>) -> int";
        }
    } else if (strcmp(m->name, "negate") == 0) {
        if (f->as.func.param_count != 0 || !own_type(tree, f->as.func.result)) {
            want = "negate() -> <this tree>";
        }
    } else if (strcmp(m->name, "from_int") == 0 || strcmp(m->name, "from_float") == 0) {
        /* a number beside an object in an operator becomes one with these */
        bool fl = m->name[5] == 'f';
        const PlumTy *p = f->as.func.param_count == 1 ? f->as.func.params[0].ty : NULL;
        if (p == NULL || p->kind != (fl ? PLUM_TY_FLOAT : PLUM_TY_INT) ||
            !own_type(tree, f->as.func.result)) {
            want = fl ? "from_float(x: float) -> <this tree>" : "from_int(n: int) -> <this tree>";
        }
    } else {
        /* plus, minus, times, divided_by, floor_divided_by, remainder,
         * raised_to: the operators + - * / // % ** */
        static const struct {
            const char *name, *shape;
            bool number; /* may take a number instead, for scaling */
        } ops[] = {
            {"plus", "plus(other: <this tree>) -> <this tree>", false},
            {"minus", "minus(other: <this tree>) -> <this tree>", false},
            {"times", "times(other: <this tree, int or float>) -> <this tree>", true},
            {"divided_by", "divided_by(other: <this tree, int or float>) -> <this tree>", true},
            {"floor_divided_by",
             "floor_divided_by(other: <this tree, int or float>) -> <this tree>", true},
            {"remainder", "remainder(other: <this tree, int or float>) -> <this tree>", true},
            {"raised_to", "raised_to(other: <this tree, int or float>) -> <this tree>", true},
        };
        for (size_t i = 0; i < sizeof ops / sizeof ops[0]; i++) {
            if (strcmp(m->name, ops[i].name) != 0) {
                continue;
            }
            const PlumTy *p = f->as.func.param_count == 1 ? f->as.func.params[0].ty : NULL;
            bool param_ok =
                own_type(tree, p) || (ops[i].number && p != NULL &&
                                      (p->kind == PLUM_TY_INT || p->kind == PLUM_TY_FLOAT));
            if (!param_ok || !own_type(tree, f->as.func.result)) {
                want = ops[i].shape;
            }
        }
    }
    if (want != NULL) {
        plum_diag_error(c->diags, span, "E0424", "the method %s must be written %s", m->name, want);
    }
}

/* Does the expression use self (or super)? Lambdas and matches count, to be safe. */
static bool uses_self(const PlumExpr *e) {
    if (e == NULL) {
        return false;
    }
    switch (e->kind) {
    case PLUM_EXPR_SELF:
    case PLUM_EXPR_SUPER:
    case PLUM_EXPR_LAMBDA:
    case PLUM_EXPR_MATCH:
        return true;
    case PLUM_EXPR_INTERP:
        for (size_t i = 0; i < e->as.interp.count; i++) {
            const PlumInterpPart *part = &e->as.interp.parts[i];
            if (uses_self(part->expr) || (part->width != NULL && uses_self(part->width)) ||
                (part->precision != NULL && uses_self(part->precision))) {
                return true;
            }
        }
        return false;
    case PLUM_EXPR_LIST:
    case PLUM_EXPR_TUPLE:
        for (size_t i = 0; i < e->as.list.count; i++) {
            if (uses_self(e->as.list.items[i])) {
                return true;
            }
        }
        return false;
    case PLUM_EXPR_MAP:
        for (size_t i = 0; i < e->as.map.count; i++) {
            if (uses_self(e->as.map.entries[i].key) || uses_self(e->as.map.entries[i].value)) {
                return true;
            }
        }
        return false;
    case PLUM_EXPR_UNARY:
        return uses_self(e->as.unary.operand);
    case PLUM_EXPR_BINARY:
        return uses_self(e->as.binary.left) || uses_self(e->as.binary.right);
    case PLUM_EXPR_RANGE:
        return uses_self(e->as.range.low) || uses_self(e->as.range.high) ||
               (e->as.range.step != NULL && uses_self(e->as.range.step));
    case PLUM_EXPR_IS:
    case PLUM_EXPR_AS:
        return uses_self(e->as.cast.value);
    case PLUM_EXPR_CALL:
        for (size_t i = 0; i < e->as.call.arg_count; i++) {
            if (uses_self(e->as.call.args[i].value)) {
                return true;
            }
        }
        return uses_self(e->as.call.callee);
    case PLUM_EXPR_INDEX:
        return uses_self(e->as.index.object) || uses_self(e->as.index.index);
    case PLUM_EXPR_FIELD:
        return uses_self(e->as.field.object);
    case PLUM_EXPR_IF:
        return uses_self(e->as.if_.cond) || uses_self(e->as.if_.then) ||
               uses_self(e->as.if_.otherwise);
    case PLUM_EXPR_TRY:
    case PLUM_EXPR_SPAWN:
    case PLUM_EXPR_THROW:
        return uses_self(e->as.inner);
    default:
        return false;
    }
}

/* The fields of `tree` and its parents that have no default. */
static size_t required_fields(const PlumSymbol *tree, const PlumField **out, size_t max) {
    size_t n = 0;
    for (const PlumSymbol *t = tree; t != NULL && t->decl != NULL; t = parent_tree(t)) {
        const PlumStmt *s = t->decl;
        for (size_t i = 0; i < s->as.tree.field_count && n < max; i++) {
            if (s->as.tree.fields[i].fallback == NULL) {
                out[n++] = &s->as.tree.fields[i];
            }
        }
    }
    return n;
}

/*
 * init runs on an object whose fields without defaults aren't set yet, so
 * it must set them first: its opening statements are `self.field = value`
 * (the value not using self), until every such field is set. After that,
 * self can be used freely.
 */
static void check_init(Checker *c, const PlumSymbol *tree, const PlumBranch *init) {
    const PlumField *need[256];
    size_t n = required_fields(tree, need, 256);
    bool set[256] = {false};
    size_t left = n;
    const PlumStmt *body = init->body;
    size_t count = body != NULL && body->kind == PLUM_STMT_BLOCK ? body->as.block.count : 0;
    PlumSpan where = body != NULL ? body->span : tree->span;
    for (size_t i = 0; i < count && left > 0; i++) {
        const PlumStmt *s = body->as.block.stmts[i];
        const PlumExpr *target = s->kind == PLUM_STMT_ASSIGN ? s->as.assign.target : NULL;
        if (target == NULL || s->as.assign.op != PLUM_TOK_EQ || target->kind != PLUM_EXPR_FIELD ||
            target->as.field.object->kind != PLUM_EXPR_SELF || uses_self(s->as.assign.value)) {
            where = s->span;
            break;
        }
        for (size_t k = 0; k < n; k++) {
            if (!set[k] && need[k]->name == target->as.field.name) {
                set[k] = true;
                left--;
            }
        }
        where = s->span;
    }
    for (size_t k = 0; k < n; k++) {
        if (!set[k]) {
            plum_diag_error(c->diags, where, "E0422",
                            "init must set self.%s before anything else uses self: start init "
                            "with 'self.%s = ...' for each field without a default",
                            need[k]->name, need[k]->name);
            return;
        }
    }
}

static void check_tree_decl(Checker *c, PlumStmt *s) {
    PlumSymbol *tree = s->symbol;
    if (tree == NULL) {
        return;
    }
    for (size_t k = 0; k < s->as.tree.method_count; k++) {
        PlumBranch *m = &s->as.tree.methods[k];
        m->ty = signature(c, m);
    }
    if (s->kind == PLUM_STMT_TRAIT) {
        return;
    }
    const char *init_name = plum_intern_cstr(c->names, "init");
    PlumSymbol *parent = parent_tree(tree);
    for (size_t k = 0; k < s->as.tree.method_count; k++) {
        PlumBranch *m = &s->as.tree.methods[k];
        PlumSpan span = m->body != NULL    ? m->body->span
                        : m->arrow != NULL ? m->arrow->span
                                           : s->span;
        check_special_method(c, tree, m, span);
        if (m->name == init_name) {
            check_init(c, tree, m);
            continue;
        }
        const PlumBranch *base = parent != NULL ? method_impl(parent, m->name) : NULL;
        if (base == NULL && parent != NULL) {
            base = find_method(parent, m->name, 0);
        }
        if (base != NULL) {
            expect_same_signature(c, m, base, parent->name, span);
        }
    }
    /* An inherited init can't set fields this tree adds. */
    bool own_init = false;
    for (size_t k = 0; k < s->as.tree.method_count; k++) {
        own_init = own_init || s->as.tree.methods[k].name == init_name;
    }
    const PlumBranch *inherited =
        own_init || parent == NULL ? NULL : find_method(parent, init_name, 0);
    if (inherited != NULL) {
        for (size_t i = 0; i < s->as.tree.field_count; i++) {
            if (s->as.tree.fields[i].fallback == NULL) {
                plum_diag_error(c->diags, s->as.tree.fields[i].span, "E0422",
                                "%s adds the field '%s' without a default, so it needs its own "
                                "init (the one it inherits doesn't set it)",
                                tree->name, s->as.tree.fields[i].name);
                break;
            }
        }
    }
    /* Every trait method must be there, with the trait's type. */
    for (size_t i = 0; i < s->as.tree.super_count; i++) {
        const PlumType *super = s->as.tree.supers[i];
        PlumSymbol *trait = super->kind == PLUM_TYPE_NAME ? super->as.name.symbol : NULL;
        if (trait == NULL || trait->kind != PLUM_SYM_TRAIT || trait->decl == NULL) {
            continue;
        }
        const PlumStmt *t = trait->decl;
        for (size_t k = 0; k < t->as.tree.method_count; k++) {
            const PlumBranch *want = &t->as.tree.methods[k];
            const PlumBranch *have = method_impl(tree, want->name);
            if (have == NULL) {
                char sig[TYBUF * 2];
                signature_text(c, want, sig, sizeof sig);
                plum_diag_error(c->diags, s->span, "E0420",
                                "%s doesn't have the method %s, which the trait %s needs",
                                tree->name, sig, trait->name);
            } else if (have != want) {
                expect_same_signature(c, have, want, trait->name, s->span);
            }
        }
    }
}

/* How many trees and traits deep a tree or trait may extend (E0428). */
#define MAX_LINEAGE 32

/*
 * 1 + the longest chain of trees and traits `sym` extends, measured once
 * (sym->lineage); -1 if it extends itself.
 */
static int measure_lineage(PlumSymbol *sym) {
    if (sym->decl == NULL ||
        (sym->decl->kind != PLUM_STMT_TREE && sym->decl->kind != PLUM_STMT_TRAIT)) {
        return 1; /* a built-in error tree */
    }
    if (sym->lineage != 0) {
        return sym->lineage; /* measured, or -1: being measured, so a circle */
    }
    sym->lineage = -1;
    int longest = 1;
    const PlumStmt *s = sym->decl;
    for (size_t i = 0; i < s->as.tree.super_count; i++) {
        const PlumType *super = s->as.tree.supers[i];
        PlumSymbol *up = super->kind == PLUM_TYPE_NAME ? super->as.name.symbol : NULL;
        if (up == NULL || (up->kind != PLUM_SYM_TREE && up->kind != PLUM_SYM_TRAIT)) {
            continue;
        }
        int d = measure_lineage(up);
        if (d < 0) {
            return -1; /* stays -1: whatever reaches it is in or above a circle */
        }
        longest = d + 1 > longest ? d + 1 : longest;
    }
    sym->lineage = longest;
    return longest;
}

/* Every field a tree's objects have, its parents' included. */
static size_t field_total(const PlumSymbol *tree) {
    size_t n = 0;
    for (const PlumSymbol *t = tree; t != NULL; t = parent_tree(t)) {
        n += t->decl != NULL ? t->decl->as.tree.field_count : 1; /* Error's message */
    }
    return n;
}

/*
 * Trees and traits may not extend themselves, nor nest past MAX_LINEAGE,
 * nor have more fields than a constructor takes. Checked first, since all
 * that follows walks up the parents. False after an error.
 */
static bool check_lineage(Checker *c, const PlumProgram *program) {
    for (size_t i = 0; i < program->count; i++) {
        PlumStmt *s = program->stmts[i];
        if ((s->kind != PLUM_STMT_TREE && s->kind != PLUM_STMT_TRAIT) || s->symbol == NULL) {
            continue;
        }
        int d = measure_lineage(s->symbol);
        if (d < 0) {
            plum_diag_error(c->diags, s->span, "E0427",
                            "%s extends itself, through the trees and traits it extends; break "
                            "the circle",
                            s->symbol->name);
            return false;
        }
        if (d > MAX_LINEAGE) {
            plum_diag_error(c->diags, s->span, "E0428",
                            "%s extends trees and traits %d deep, more than the %d allowed; "
                            "make the hierarchy flatter",
                            s->symbol->name, d, MAX_LINEAGE);
            return false;
        }
        if (s->kind == PLUM_STMT_TREE && field_total(s->symbol) > PLUM_MAX_PARAMS) {
            plum_diag_error(c->diags, s->span, "E0429",
                            "%s has %zu fields with its parents', more than the %d a tree can "
                            "have; group some into a tree of their own",
                            s->symbol->name, field_total(s->symbol), PLUM_MAX_PARAMS);
            return false;
        }
    }
    return true;
}

static void typecheck(const PlumProgram *program, PlumArena *arena, PlumInterner *names,
                      PlumDiagList *diags, const PlumExpr *echoed, bool entry) {
    Checker c;
    memset(&c, 0, sizeof c);
    plum_types_init(&c.t, arena);
    c.num_list = plum_ty_wrap(&c.t, PLUM_TY_LIST, c.t.floating);
    c.type_param = plum_ty_new(&c.t, PLUM_TY_UNKNOWN);
    c.arena = arena;
    c.names = names;
    c.diags = diags;
    c.echoed = echoed;
    c.home = entry ? NULL : program;

    /* 1. Signatures: every module function's type is known up front. */
    for (size_t i = 0; i < program->count; i++) {
        PlumStmt *s = program->stmts[i];
        if (s->kind == PLUM_STMT_BRANCH && s->symbol != NULL) {
            s->symbol->ty = signature(&c, &s->as.branch);
        }
    }
    if (!check_lineage(&c, program)) {
        return;
    }
    /* Methods' types, and the rules trees and traits follow. */
    for (size_t i = 0; i < program->count; i++) {
        PlumStmt *s = program->stmts[i];
        if (s->kind == PLUM_STMT_TRAIT) {
            check_tree_decl(&c, s);
        }
    }
    for (size_t i = 0; i < program->count; i++) {
        PlumStmt *s = program->stmts[i];
        if (s->kind == PLUM_STMT_TREE) {
            check_tree_decl(&c, s);
        }
    }
    /* 2. The top level, in order, giving module variables their types. */
    check_stmts(&c, program->stmts, program->count);
    /* 3. Function and method bodies, and field defaults. */
    for (size_t i = 0; i < program->count; i++) {
        PlumStmt *s = program->stmts[i];
        if (s->kind == PLUM_STMT_BRANCH && s->symbol != NULL) {
            check_function(&c, &s->as.branch, s->symbol->ty, NULL);
        } else if (s->kind == PLUM_STMT_TREE || s->kind == PLUM_STMT_TRAIT) {
            for (size_t k = 0; k < s->as.tree.field_count; k++) {
                PlumField *f = &s->as.tree.fields[k];
                PlumTy *ft = from_syntax(&c, f->type);
                if (f->weak && !plum_ty_is_loose(ft) &&
                    !(ft->kind == PLUM_TY_OPTIONAL &&
                      (ft->as.elem->kind == PLUM_TY_TREE || ft->as.elem->kind == PLUM_TY_TRAIT))) {
                    char a[TYBUF];
                    plum_diag_error(c.diags, f->span, "E0425",
                                    "a weak field holds an object that may be gone, so its type "
                                    "is an optional tree, like 'weak Node?'; this is %s",
                                    tx(ft, a));
                }
                if (f->fallback != NULL) {
                    expect_type(&c, f->fallback, from_syntax(&c, f->type));
                }
            }
            for (size_t k = 0; k < s->as.tree.method_count; k++) {
                PlumBranch *m = &s->as.tree.methods[k];
                check_function(&c, m, m->ty != NULL ? m->ty : signature(&c, m), s->symbol);
            }
        }
    }
}

void plum_typecheck(const PlumProgram *program, PlumArena *arena, PlumInterner *names,
                    PlumDiagList *diags) {
    typecheck(program, arena, names, diags, NULL, false);
}

void plum_typecheck_entry(const PlumProgram *program, PlumArena *arena, PlumInterner *names,
                          PlumDiagList *diags) {
    const PlumExpr *echoed = NULL;
    if (program->count == 1 && program->stmts[0]->kind == PLUM_STMT_EXPR) {
        echoed = program->stmts[0]->as.expr;
    }
    typecheck(program, arena, names, diags, echoed, true);
}
