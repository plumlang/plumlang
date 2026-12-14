/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The types the checker works with (spec section 3): what a value is, as
 * opposed to PlumType, which is how a type is written in source.
 */
#ifndef PLUM_CHECK_TYPES_H
#define PLUM_CHECK_TYPES_H

#include "check/resolve.h"
#include "util/arena.h"
#include "util/array.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum PlumTyKind {
    PLUM_TY_ERROR,   /* an expression that already failed: accepted everywhere, never reported */
    PLUM_TY_UNKNOWN, /* not checked yet (Stage 5 features): accepted everywhere */
    PLUM_TY_NEVER,   /* throw and exit(): no value ever arrives, so it fits any type */
    PLUM_TY_NONE,
    PLUM_TY_BOOL,
    PLUM_TY_INT,
    PLUM_TY_FLOAT,
    PLUM_TY_STR,
    PLUM_TY_BYTE,
    PLUM_TY_RANGE, /* a..b */
    PLUM_TY_LIST,
    PLUM_TY_MAP,
    PLUM_TY_SET,
    PLUM_TY_OPTIONAL,
    PLUM_TY_FUNC,
    PLUM_TY_TASK,
    PLUM_TY_CHANNEL,
    PLUM_TY_TREE,    /* an object of a tree */
    PLUM_TY_TRAIT,   /* a value of any tree implementing the trait */
    PLUM_TY_KIND,    /* a value of a kind */
    PLUM_TY_JSON,    /* any JSON value: none, bool, numbers, str, lists and maps of them */
    PLUM_TY_HANDLE,  /* a resource from the runtime: Listener, Connection, UdpSocket */
    PLUM_TY_TUPLE,   /* (A, B): two or more values of their own types */
    PLUM_TY_DEQUE,   /* deque[T] (spec 3.4) */
    PLUM_TY_HEAP,    /* heap[T] */
    PLUM_TY_COUNTER, /* counter[T]: how many times each T was counted */
} PlumTyKind;

typedef struct PlumTyParam {
    const char *name; /* NULL for function types written as (A, B) -> R */
    PlumTy *ty;
    bool has_default;
} PlumTyParam;

struct PlumTy {
    PlumTyKind kind;
    union {
        PlumTy *elem; /* LIST, SET, OPTIONAL, TASK, CHANNEL, DEQUE, HEAP, COUNTER */
        struct {
            PlumTy *key;
            PlumTy *value;
        } map;
        struct {
            PlumTyParam *params;
            size_t param_count;
            PlumTy *result;
        } func;
        PlumSymbol *decl;   /* TREE, TRAIT, KIND */
        const char *handle; /* HANDLE: its name, interned */
        struct {
            PlumTy **items;
            size_t count;
        } tuple;
    } as;
};

/* The shared basic types. */
typedef struct PlumTypes {
    PlumArena *arena;
    PlumTy *error, *unknown, *never, *none, *boolean, *integer, *floating, *str, *byte, *range,
        *json;
} PlumTypes;

void plum_types_init(PlumTypes *types, PlumArena *arena);

PlumTy *plum_ty_new(PlumTypes *types, PlumTyKind kind);
PlumTy *plum_ty_wrap(PlumTypes *types, PlumTyKind kind, PlumTy *elem); /* list[T], T?, ... */
PlumTy *plum_ty_map(PlumTypes *types, PlumTy *key, PlumTy *value);
PlumTy *plum_ty_named(PlumTypes *types, PlumTyKind kind, PlumSymbol *decl);
/* (A, B, ...): the items are copied into the arena. */
PlumTy *plum_ty_tuple(PlumTypes *types, PlumTy *const *items, size_t count);

/* ERROR, UNKNOWN or NEVER: accepted anywhere, and nothing about it is
 * reported (a never value doesn't arrive, so nothing can go wrong with it). */
bool plum_ty_is_loose(const PlumTy *t);
bool plum_ty_is_numeric(const PlumTy *t); /* int, float, byte */
bool plum_ty_equal(const PlumTy *a, const PlumTy *b);

/*
 * Can a value of type `from` be used where `to` is expected? Equal types,
 * int (or byte) to float, T and none to T?, a tree to its parent trees and
 * traits, a tuple to a tuple whose items each take its items without a
 * conversion, and anything loose.
 */
bool plum_ty_assignable(const PlumTy *from, const PlumTy *to);

/* Does tree `decl` extend `ancestor` (a tree or a trait), directly or not? */
bool plum_tree_extends(const PlumSymbol *decl, const PlumSymbol *ancestor);

/*
 * A tree or trait and everything it extends, each once, in the order a
 * method is looked for: `decl`, then each tree or trait it extends in turn,
 * depth first. With `traits_only`, only traits are followed past `decl`.
 * Each is visited once, so traits that share ancestors (diamonds) cost no
 * more than the hierarchy's size. `out` is the caller's to free.
 */
typedef PLUM_ARRAY(const PlumSymbol *) PlumLineage;
void plum_lineage(const PlumSymbol *decl, bool traits_only, PlumLineage *out);

/* Can a value of type `t` be a map key or in a set: int, str, bool, byte,
 * a kind, or a tuple of them? */
bool plum_ty_hashable(const PlumTy *t);

/* Can values of type `t` be ordered with < by the VM alone: numbers,
 * strings, and tuples of them? */
bool plum_ty_ordered(const PlumTy *t);

/*
 * How a foreign (C) function passes a value of type `t` (docs/ffi.md):
 * 'i' int, 'f' float, 'b' bool, 's' str, 'S' str?, 'p' Pointer, 'P'
 * Pointer?, 'n' none (results only); 0 for a type C can't take.
 */
char plum_ty_ffi_code(const PlumTy *t);

/* The receiver (vm/methods.h: PlumMethodReceiver) of the built-in methods
 * of a list, map, set, deque, heap or counter type; -1 for any other. */
int plum_ty_receiver(const PlumTy *t);

/* Write a type as it is spelled in source ("list[str]", "int?") into buf. */
const char *plum_ty_text(const PlumTy *t, char *buf, size_t size);

#endif /* PLUM_CHECK_TYPES_H */
