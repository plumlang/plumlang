/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The built-in methods of collections (list, map, set, deque, heap and
 * counter), listed once: the type checker gives them types, the compiler
 * numbers them, the VM runs them.
 *
 * X(ID, receiver, name, changes the receiver)
 *
 * The rows named "... (by equals)" have no name a program can write: the
 * compiler picks them for lists of objects with equals (spec 8.5), and
 * "sum (of floats)" for list[float], whose empty sum is 0.0.
 *
 * A method that changes its receiver, called on a variable (`xs.push(1)`),
 * works on the variable's own value in place, copying it first only if
 * another variable shares it (copy-on-write, spec 11.1).
 */
#ifndef PLUM_VM_METHODS_H
#define PLUM_VM_METHODS_H

#include <stdbool.h>

#define PLUM_METHODS(X)                                          \
    X(LIST_PUSH, LIST, "push", true)                             \
    X(LIST_POP, LIST, "pop", true)                               \
    X(LIST_INSERT, LIST, "insert", true)                         \
    X(LIST_REMOVE_AT, LIST, "remove_at", true)                   \
    X(LIST_CLEAR, LIST, "clear", true)                           \
    X(LIST_REVERSE, LIST, "reverse", true)                       \
    X(LIST_SORT, LIST, "sort", true)                             \
    X(LIST_CONTAINS, LIST, "contains", false)                    \
    X(LIST_INDEX_OF, LIST, "index_of", false)                    \
    X(LIST_SORTED, LIST, "sorted", false)                        \
    X(LIST_REVERSED, LIST, "reversed", false)                    \
    X(LIST_FIRST, LIST, "first", false)                          \
    X(LIST_LAST, LIST, "last", false)                            \
    X(LIST_REPEAT, LIST, "repeat", false)                        \
    X(LIST_MAX, LIST, "max", false)                              \
    X(LIST_MIN, LIST, "min", false)                              \
    X(LIST_SUM, LIST, "sum", false)                              \
    X(LIST_SUM_FLOAT, LIST, "sum (of floats)", false)            \
    X(LIST_JOIN, LIST, "join", false)                            \
    X(LIST_MAP, LIST, "map", false)                              \
    X(LIST_FILTER, LIST, "filter", false)                        \
    X(LIST_REDUCE, LIST, "reduce", false)                        \
    X(LIST_ANY, LIST, "any", false)                              \
    X(LIST_ALL, LIST, "all", false)                              \
    X(LIST_FIND, LIST, "find", false)                            \
    X(LIST_SORTED_BY, LIST, "sorted_by", false)                  \
    X(LIST_MAX_BY, LIST, "max_by", false)                        \
    X(LIST_MIN_BY, LIST, "min_by", false)                        \
    X(LIST_CONTAINS_EQUALS, LIST, "contains (by equals)", false) \
    X(LIST_INDEX_OF_EQUALS, LIST, "index_of (by equals)", false) \
    X(LIST_EQUAL_ITEMS, LIST, "== (by equals)", false)           \
    X(MAP_GET, MAP, "get", false)                                \
    X(MAP_REMOVE, MAP, "remove", true)                           \
    X(MAP_KEYS, MAP, "keys", false)                              \
    X(MAP_VALUES, MAP, "values", false)                          \
    X(MAP_CLEAR, MAP, "clear", true)                             \
    X(SET_ADD, SET, "add", true)                                 \
    X(SET_REMOVE, SET, "remove", true)                           \
    X(SET_CONTAINS, SET, "contains", false)                      \
    X(SET_CLEAR, SET, "clear", true)                             \
    X(DEQUE_PUSH_BACK, DEQUE, "push_back", true)                 \
    X(DEQUE_PUSH_FRONT, DEQUE, "push_front", true)               \
    X(DEQUE_POP_BACK, DEQUE, "pop_back", true)                   \
    X(DEQUE_POP_FRONT, DEQUE, "pop_front", true)                 \
    X(DEQUE_FIRST, DEQUE, "first", false)                        \
    X(DEQUE_LAST, DEQUE, "last", false)                          \
    X(DEQUE_CLEAR, DEQUE, "clear", true)                         \
    X(DEQUE_TO_LIST, DEQUE, "to_list", false)                    \
    X(HEAP_PUSH, HEAP, "push", true)                             \
    X(HEAP_POP, HEAP, "pop", true)                               \
    X(HEAP_PEEK, HEAP, "peek", false)                            \
    X(HEAP_CLEAR, HEAP, "clear", true)                           \
    X(HEAP_SORTED, HEAP, "sorted", false)                        \
    X(COUNTER_ADD, COUNTER, "add", true)                         \
    X(COUNTER_REMOVE, COUNTER, "remove", true)                   \
    X(COUNTER_MOST_COMMON, COUNTER, "most_common", false)        \
    X(COUNTER_TOTAL, COUNTER, "total", false)                    \
    X(COUNTER_TO_MAP, COUNTER, "to_map", false)                  \
    X(COUNTER_CLEAR, COUNTER, "clear", true)

typedef enum PlumMethod {
#define PLUM_METHOD_ENUM(id, receiver, name, mutates) PLUM_METHOD_##id,
    PLUM_METHODS(PLUM_METHOD_ENUM)
#undef PLUM_METHOD_ENUM
        PLUM_METHOD_COUNT
} PlumMethod;

/* The receiver kinds methods belong to. */
typedef enum PlumMethodReceiver {
    PLUM_RECEIVER_LIST,
    PLUM_RECEIVER_MAP,
    PLUM_RECEIVER_SET,
    PLUM_RECEIVER_DEQUE,
    PLUM_RECEIVER_HEAP,
    PLUM_RECEIVER_COUNTER,
    PLUM_RECEIVER_COUNT
} PlumMethodReceiver;

#include "vm/value.h"

#include <stddef.h>

/*
 * Run method `m`. `receiver` is the slot holding the receiver: a
 * variable's own slot, so a changing method copies a shared list into it
 * first, or a stack slot for a temporary. `args` are borrowed. On success
 * stores the result (with its own reference) and returns true; otherwise
 * writes the reason into `error`, and the error to throw into `kind`.
 *
 * A heap with a key function orders by what the function gives, which is
 * Plumlang code: the VM runs it, and passes its result to HEAP_PUSH as a
 * second argument after the item.
 */
bool plum_run_method(PlumMethod m, PlumValue *receiver, const PlumValue *args, int argc,
                     PlumValue *result, PlumErrorKind *kind, char *error, size_t error_size);

/* Does method `m` call a function it is given (map, filter, ...)? The VM
 * runs those itself, since they call back into Plumlang code. */
bool plum_method_calls_back(PlumMethod m);

/* The method `name` of `receiver`, or -1. */
int plum_method_find(PlumMethodReceiver receiver, const char *name);
const char *plum_method_name(PlumMethod m);
bool plum_method_mutates(PlumMethod m);

/*
 * The reference of the methods of list, map, set, deque, heap or counter: a
 * signature and a line
 * of text for each method a program can name, as a module of functions
 * that `plum stdlib list` prints and the language server shows. Not a
 * module to `seed`: these are always there. NULL for another name.
 */
struct PlumNativeModule;
const struct PlumNativeModule *plum_method_reference(const char *name);
/* The reference of a receiver's methods (below PLUM_RECEIVER_COUNT). */
const struct PlumNativeModule *plum_method_reference_of(PlumMethodReceiver receiver);

#endif /* PLUM_VM_METHODS_H */
