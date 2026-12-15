/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "vm/methods.h"

#include "stdlib/native.h"
#include "util/alloc.h"
#include "vm/collections.h"
#include "vm/table.h"
#include "vm/vm.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const struct {
    PlumMethodReceiver receiver;
    const char *name;
    bool mutates;
} methods[] = {
#define PLUM_METHOD_ROW(id, receiver, name, mutates) {PLUM_RECEIVER_##receiver, name, mutates},
    PLUM_METHODS(PLUM_METHOD_ROW)
#undef PLUM_METHOD_ROW
};

int plum_method_find(PlumMethodReceiver receiver, const char *name) {
    for (int i = 0; i < PLUM_METHOD_COUNT; i++) {
        if (methods[i].receiver == receiver && strcmp(methods[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

const char *plum_method_name(PlumMethod m) {
    return (unsigned)m < PLUM_METHOD_COUNT ? methods[m].name : "?";
}

bool plum_method_calls_back(PlumMethod m) {
    return m >= PLUM_METHOD_LIST_MAP && m <= PLUM_METHOD_LIST_EQUAL_ITEMS;
}

bool plum_method_mutates(PlumMethod m) {
    return (unsigned)m < PLUM_METHOD_COUNT && methods[m].mutates;
}

/* ------------------------------------------------------------------ */
/* Their reference                                                     */
/* ------------------------------------------------------------------ */

/*
 * Every method a program can name has a line here (tests/unit/test_methods.c
 * checks). The type checker gives them their types (check/typecheck.c);
 * these signatures are what people read, with T, K and V for the item, key
 * and value types. A method that changes its receiver gives none.
 */
static const PlumNativeFunction list_reference[] = {
    {"push", "(self: list[T], value: T)", NULL, "add value at the end (in place)"},
    {"pop", "(self: list[T]) -> T", NULL,
     "remove the last item and give it; an IndexError if the list is empty"},
    {"insert", "(self: list[T], index: int, value: T)", NULL,
     "put value at index (0 to len), moving the items after it along (in place)"},
    {"remove_at", "(self: list[T], index: int) -> T", NULL, "remove the item at index and give it"},
    {"first", "(self: list[T]) -> T?", NULL, "the first item, or none if the list is empty"},
    {"last", "(self: list[T]) -> T?", NULL, "the last item, or none if the list is empty"},
    {"clear", "(self: list[T])", NULL, "remove every item (in place)"},
    {"repeat", "(self: list[T], times: int) -> list[T]", NULL,
     "the items that many times over: [0].repeat(3) is [0, 0, 0]"},
    {"reverse", "(self: list[T])", NULL,
     "reverse the order of the items in place; gives none (reversed() gives a new list)"},
    {"reversed", "(self: list[T]) -> list[T]", NULL, "a copy with the items in reverse order"},
    {"sort", "(self: list[T])", NULL,
     "sort in place, smallest first (numbers, strings or objects with compare()); gives none "
     "(sorted() gives a new list)"},
    {"sorted", "(self: list[T]) -> list[T]", NULL, "a sorted copy, smallest first"},
    {"sorted_by", "(self: list[T], key: (T) -> K) -> list[T]", NULL,
     "a copy sorted by key(item), a number or a str; equal keys keep their order"},
    {"max", "(self: list[T]) -> T?", NULL,
     "the largest item (numbers, strings or objects with compare()), the first of equal ones; "
     "none if the list is empty"},
    {"min", "(self: list[T]) -> T?", NULL,
     "the smallest item, the first of equal ones; none if the list is empty"},
    {"max_by", "(self: list[T], key: (T) -> K) -> T?", NULL,
     "the item with the largest key(item), a number or a str; none if the list is empty"},
    {"min_by", "(self: list[T], key: (T) -> K) -> T?", NULL,
     "the item with the smallest key(item); none if the list is empty"},
    {"sum", "(self: list[num]) -> num", NULL,
     "the items added up, 0 for an empty list; an int list gives an int, a float list a float"},
    {"contains", "(self: list[T], value: T) -> bool", NULL,
     "is value in the list? (the same as value in xs)"},
    {"index_of", "(self: list[T], value: T) -> int?", NULL,
     "the position of the first item equal to value, or none"},
    {"join", "(self: list[str], separator: str = \"\") -> str", NULL,
     "the strings one after another, with separator between them"},
    {"map", "(self: list[T], f: (T) -> U) -> list[U]", NULL, "a list of f(item) for every item"},
    {"filter", "(self: list[T], test: (T) -> bool) -> list[T]", NULL,
     "the items test gives good for, in order"},
    {"reduce", "(self: list[T], f: (A, T) -> A, initial: A) -> A", NULL,
     "f(total, item) for every item in turn, starting from initial"},
    {"any", "(self: list[T], test: (T) -> bool) -> bool", NULL,
     "does test give good for some item? (bad for an empty list)"},
    {"all", "(self: list[T], test: (T) -> bool) -> bool", NULL,
     "does test give good for every item? (good for an empty list)"},
    {"find", "(self: list[T], test: (T) -> bool) -> T?", NULL,
     "the first item test gives good for, or none"},
};

static const PlumNativeFunction map_reference[] = {
    {"get", "(self: map[K, V], key: K) -> V?", NULL,
     "the value of key, or none if it's missing (m[key] throws a KeyError)"},
    {"remove", "(self: map[K, V], key: K) -> V?", NULL,
     "remove key and give its value, or none if it wasn't there"},
    {"keys", "(self: map[K, V]) -> list[K]", NULL, "the keys, in the order they were added"},
    {"values", "(self: map[K, V]) -> list[V]", NULL, "the values, in the order of their keys"},
    {"clear", "(self: map[K, V])", NULL, "remove every key (in place)"},
};

static const PlumNativeFunction set_reference[] = {
    {"add", "(self: set[T], value: T)", NULL,
     "add value (in place); a value already there stays where it is"},
    {"remove", "(self: set[T], value: T) -> bool", NULL, "remove value; good if it was there"},
    {"contains", "(self: set[T], value: T) -> bool", NULL,
     "is value in the set? (the same as value in s)"},
    {"clear", "(self: set[T])", NULL, "remove every value (in place)"},
};

static const PlumNativeFunction deque_reference[] = {
    {"push_back", "(self: deque[T], value: T)", NULL, "add value at the back (in place), in O(1)"},
    {"push_front", "(self: deque[T], value: T)", NULL,
     "add value at the front (in place), in O(1)"},
    {"pop_back", "(self: deque[T]) -> T", NULL,
     "remove the item at the back and give it, in O(1); an IndexError if the deque is empty"},
    {"pop_front", "(self: deque[T]) -> T", NULL,
     "remove the item at the front and give it, in O(1); an IndexError if the deque is empty"},
    {"first", "(self: deque[T]) -> T?", NULL,
     "the item at the front, or none if the deque is empty"},
    {"last", "(self: deque[T]) -> T?", NULL, "the item at the back, or none if the deque is empty"},
    {"clear", "(self: deque[T])", NULL, "remove every item (in place)"},
    {"to_list", "(self: deque[T]) -> list[T]", NULL, "the items front to back, as a list"},
};

static const PlumNativeFunction heap_reference[] = {
    {"push", "(self: heap[T], value: T)", NULL,
     "add value (in place), in O(log n); a heap with a key calls it once, here"},
    {"pop", "(self: heap[T]) -> T", NULL,
     "remove the smallest item and give it, in O(log n); equal ones come out in the order they "
     "went in; an IndexError if the heap is empty"},
    {"peek", "(self: heap[T]) -> T?", NULL,
     "the smallest item without removing it, in O(1); none if the heap is empty"},
    {"clear", "(self: heap[T])", NULL, "remove every item (in place)"},
    {"sorted", "(self: heap[T]) -> list[T]", NULL,
     "the items in the order pop() would give them, as a list; the heap stays as it is"},
};

static const PlumNativeFunction counter_reference[] = {
    {"add", "(self: counter[T], value: T, times: int = 1)", NULL,
     "count value times more (in place); a count that falls to 0 or below removes the value"},
    {"remove", "(self: counter[T], value: T) -> int", NULL,
     "remove value and give the count it had, 0 if it wasn't there"},
    {"most_common", "(self: counter[T], n: int? = none) -> list[(T, int)]", NULL,
     "the n values counted most (all of them without n), with their counts, most first; equal "
     "counts in the order they were first counted"},
    {"total", "(self: counter[T]) -> int", NULL, "all the counts added up"},
    {"to_map", "(self: counter[T]) -> map[T, int]", NULL, "the counts as a map"},
    {"clear", "(self: counter[T])", NULL, "remove every value (in place)"},
};

#define REFERENCE(name, doc, table) {name, doc, table, sizeof table / sizeof table[0], NULL, 0}

static const PlumNativeModule references[] = {
    REFERENCE("list", "the methods of list[T], always available on lists", list_reference),
    REFERENCE("map", "the methods of map[K, V], always available on maps", map_reference),
    REFERENCE("set", "the methods of set[T], always available on sets", set_reference),
    REFERENCE("deque", "the methods of deque[T], always available on deques", deque_reference),
    REFERENCE("heap", "the methods of heap[T], always available on heaps", heap_reference),
    REFERENCE("counter", "the methods of counter[T], always available on counters",
              counter_reference),
};

const PlumNativeModule *plum_method_reference(const char *name) {
    for (size_t i = 0; i < sizeof references / sizeof references[0]; i++) {
        if (strcmp(references[i].name, name) == 0) {
            return &references[i];
        }
    }
    return NULL;
}

const PlumNativeModule *plum_method_reference_of(PlumMethodReceiver receiver) {
    return &references[receiver];
}

/* ------------------------------------------------------------------ */
/* Running them                                                        */
/* ------------------------------------------------------------------ */

/* Stable merge sort of values that are all numbers or all strings. */
static void merge_sort(PlumValue *items, PlumValue *tmp, size_t n) {
    if (n < 2) {
        return;
    }
    size_t mid = n / 2;
    merge_sort(items, tmp, mid);
    merge_sort(items + mid, tmp, n - mid);
    size_t i = 0, j = mid, k = 0;
    while (i < mid && j < n) {
        /* <= keeps equal items in their original order */
        tmp[k++] = plum_compare_values(items[i], items[j]) <= 0 ? items[i++] : items[j++];
    }
    while (i < mid) {
        tmp[k++] = items[i++];
    }
    while (j < n) {
        tmp[k++] = items[j++];
    }
    memcpy(items, tmp, n * sizeof(PlumValue));
}

static void sort_list(PlumList *list) {
    if (list->len < 2) {
        return;
    }
    PlumValue *tmp = plum_alloc_zeroed(list->len, sizeof(PlumValue));
    merge_sort(list->items, tmp, list->len);
    plum_free(tmp);
}

static PlumList *copy_list(const PlumList *list) {
    PlumList *copy = plum_list_new(list->len);
    for (size_t i = 0; i < list->len; i++) {
        copy->items[i] = plum_retain(list->items[i]);
    }
    copy->len = list->len;
    return copy;
}

/* Methods of maps and sets. */
static bool run_table_method(PlumMethod m, PlumValue *receiver, const PlumValue *args,
                             PlumValue *result) {
    PlumTable *t = methods[m].mutates ? plum_table_unique(receiver) : plum_as_table(*receiver);
    switch (m) {
    case PLUM_METHOD_MAP_GET: {
        const PlumValue *v = plum_table_find(t, args[0]);
        *result = v != NULL ? plum_retain(*v) : plum_none();
        return true;
    }
    case PLUM_METHOD_MAP_REMOVE:
    case PLUM_METHOD_SET_REMOVE: {
        PlumValue removed;
        bool found = plum_table_remove(t, args[0], &removed);
        if (m == PLUM_METHOD_SET_REMOVE) {
            *result = plum_bool(found);
            if (found) {
                plum_release(removed);
            }
        } else {
            *result = found ? removed : plum_none();
        }
        return true;
    }
    case PLUM_METHOD_MAP_KEYS:
    case PLUM_METHOD_MAP_VALUES: {
        PlumList *out = plum_list_new(t->count);
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(t, &pos)) != NULL) {
            plum_list_push(out, plum_retain(m == PLUM_METHOD_MAP_KEYS ? e->key : e->value));
        }
        *result = plum_obj(&out->obj);
        return true;
    }
    case PLUM_METHOD_MAP_CLEAR:
    case PLUM_METHOD_SET_CLEAR:
        plum_table_clear(t);
        return true;
    case PLUM_METHOD_SET_ADD:
        plum_table_put(t, plum_retain(args[0]), plum_none());
        return true;
    case PLUM_METHOD_SET_CONTAINS:
        *result = plum_bool(plum_table_find(t, args[0]) != NULL);
        return true;
    default:
        return false;
    }
}

/* Methods of deques. */
static bool run_deque_method(PlumMethod m, PlumValue *receiver, const PlumValue *args,
                             PlumValue *result, PlumErrorKind *kind, char *error,
                             size_t error_size) {
    PlumDeque *d = methods[m].mutates ? plum_deque_unique(receiver) : plum_as_deque(*receiver);
    switch (m) {
    case PLUM_METHOD_DEQUE_PUSH_BACK:
    case PLUM_METHOD_DEQUE_PUSH_FRONT:
        if (d->len >= PLUM_MAX_LIST) {
            *kind = PLUM_ERROR_VALUE;
            snprintf(error, error_size,
                     "%s: the deque would have more than %zu items, the most a deque can hold",
                     methods[m].name, PLUM_MAX_LIST);
            return false;
        }
        if (m == PLUM_METHOD_DEQUE_PUSH_BACK) {
            plum_deque_push_back(d, plum_retain(args[0]));
        } else {
            plum_deque_push_front(d, plum_retain(args[0]));
        }
        return true;
    case PLUM_METHOD_DEQUE_POP_BACK:
    case PLUM_METHOD_DEQUE_POP_FRONT:
        if (d->len == 0) {
            snprintf(error, error_size, "%s() on an empty deque", methods[m].name);
            return false;
        }
        *result =
            m == PLUM_METHOD_DEQUE_POP_BACK ? plum_deque_pop_back(d) : plum_deque_pop_front(d);
        return true;
    case PLUM_METHOD_DEQUE_FIRST:
    case PLUM_METHOD_DEQUE_LAST:
        if (d->len > 0) {
            *result = plum_retain(plum_deque_at(d, m == PLUM_METHOD_DEQUE_FIRST ? 0 : d->len - 1));
        }
        return true;
    case PLUM_METHOD_DEQUE_CLEAR:
        plum_deque_clear(d);
        return true;
    case PLUM_METHOD_DEQUE_TO_LIST:
        *result = plum_obj(&plum_deque_to_list(d)->obj);
        return true;
    default:
        snprintf(error, error_size, "internal error: unknown method %d", (int)m);
        return false;
    }
}

/* Methods of heaps. */
static bool run_heap_method(PlumMethod m, PlumValue *receiver, const PlumValue *args, int argc,
                            PlumValue *result, PlumErrorKind *kind, char *error,
                            size_t error_size) {
    PlumHeap *h = methods[m].mutates ? plum_heap_unique(receiver) : plum_as_heap(*receiver);
    switch (m) {
    case PLUM_METHOD_HEAP_PUSH: {
        bool keyed = !plum_is_none(h->key_fn);
        if (keyed != (argc > 1)) {
            /* the VM gives the key exactly when the heap has a key function */
            *kind = PLUM_ERROR_ERROR;
            snprintf(error, error_size, "internal error: a heap's push without its key");
            return false;
        }
        if (h->len >= PLUM_MAX_LIST) {
            *kind = PLUM_ERROR_VALUE;
            snprintf(error, error_size,
                     "push: the heap would have more than %zu items, the most a heap can hold",
                     PLUM_MAX_LIST);
            return false;
        }
        plum_heap_push(h, plum_retain(args[0]), keyed ? plum_retain(args[1]) : plum_none());
        return true;
    }
    case PLUM_METHOD_HEAP_POP:
        if (h->len == 0) {
            snprintf(error, error_size, "pop() on an empty heap");
            return false;
        }
        *result = plum_heap_pop(h);
        return true;
    case PLUM_METHOD_HEAP_PEEK:
        if (h->len > 0) {
            *result = plum_retain(h->entries[0].item);
        }
        return true;
    case PLUM_METHOD_HEAP_CLEAR:
        plum_heap_clear(h);
        return true;
    case PLUM_METHOD_HEAP_SORTED:
        *result = plum_obj(&plum_heap_sorted(h)->obj);
        return true;
    default:
        snprintf(error, error_size, "internal error: unknown method %d", (int)m);
        return false;
    }
}

/* Methods of counters, whose values are the counts of their keys, each 1
 * or more. */
static bool run_counter_method(PlumMethod m, PlumValue *receiver, const PlumValue *args,
                               PlumValue *result, PlumErrorKind *kind, char *error,
                               size_t error_size) {
    PlumTable *t = methods[m].mutates ? plum_table_unique(receiver) : plum_as_table(*receiver);
    switch (m) {
    case PLUM_METHOD_COUNTER_ADD: {
        /* times defaults to 1 (passed as none) */
        int64_t times = plum_is_none(args[1]) ? 1 : plum_as_int(args[1]);
        PlumValue *at = plum_table_find(t, args[0]);
        int64_t now = at != NULL ? plum_as_int(*at) : 0;
        if ((times > 0 && now > INT64_MAX - times) || (times < 0 && now < INT64_MIN - times)) {
            *kind = PLUM_ERROR_OVERFLOW;
            snprintf(error, error_size,
                     "integer overflow: a count of %lld + %lld doesn't fit in an int, in add()",
                     (long long)now, (long long)times);
            return false;
        }
        now += times;
        if (now <= 0) {
            PlumValue gone;
            if (at != NULL && plum_table_remove(t, args[0], &gone)) {
                plum_release_int(gone);
            }
        } else if (at != NULL) {
            plum_release_int(*at);
            *at = plum_int(now);
        } else {
            plum_table_put(t, plum_retain(args[0]), plum_int(now));
        }
        return true;
    }
    case PLUM_METHOD_COUNTER_REMOVE: {
        PlumValue gone;
        *result = plum_table_remove(t, args[0], &gone) ? gone : plum_int(0);
        return true;
    }
    case PLUM_METHOD_COUNTER_TOTAL: {
        int64_t total = 0;
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(t, &pos)) != NULL) {
            int64_t x = plum_as_int(e->value);
            if (total > INT64_MAX - x) {
                *kind = PLUM_ERROR_OVERFLOW;
                snprintf(error, error_size,
                         "integer overflow: %lld + %lld doesn't fit in an int, in total()",
                         (long long)total, (long long)x);
                return false;
            }
            total += x;
        }
        *result = plum_int(total);
        return true;
    }
    case PLUM_METHOD_COUNTER_MOST_COMMON: {
        /* n defaults to all of them (passed as none) */
        size_t want = t->count;
        if (!plum_is_none(args[0])) {
            int64_t n = plum_as_int(args[0]);
            if (n < 0) {
                *kind = PLUM_ERROR_VALUE;
                snprintf(error, error_size, "most_common(%lld): the count must be 0 or more",
                         (long long)n);
                return false;
            }
            if ((uint64_t)n < want) {
                want = (size_t)n;
            }
        }
        /* a stable merge sort of the entries by count, largest first */
        size_t n = t->count;
        const PlumTableEntry **all = plum_alloc_zeroed(n > 0 ? n : 1, sizeof *all);
        const PlumTableEntry **tmp = plum_alloc_zeroed(n > 0 ? n : 1, sizeof *tmp);
        int64_t pos = 0;
        size_t got = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(t, &pos)) != NULL && got < n) {
            all[got++] = e;
        }
        for (size_t width = 1; width < got; width *= 2) {
            for (size_t lo = 0; lo < got; lo += 2 * width) {
                size_t mid = lo + width < got ? lo + width : got;
                size_t hi = lo + 2 * width < got ? lo + 2 * width : got;
                size_t i = lo, j = mid, k = lo;
                while (i < mid && j < hi) {
                    /* >= keeps equal counts in the order they were first counted */
                    tmp[k++] = plum_as_int(all[i]->value) >= plum_as_int(all[j]->value) ? all[i++]
                                                                                        : all[j++];
                }
                while (i < mid) {
                    tmp[k++] = all[i++];
                }
                while (j < hi) {
                    tmp[k++] = all[j++];
                }
            }
            memcpy(all, tmp, got * sizeof *all);
        }
        PlumList *out = plum_list_new(want);
        for (size_t i = 0; i < want && i < got; i++) {
            PlumTuple *pair = plum_tuple_new(2);
            pair->items[0] = plum_retain(all[i]->key);
            pair->items[1] = plum_retain(all[i]->value);
            plum_list_push(out, plum_obj(&pair->obj));
        }
        plum_free(all);
        plum_free(tmp);
        *result = plum_obj(&out->obj);
        return true;
    }
    case PLUM_METHOD_COUNTER_TO_MAP: {
        PlumTable *map = plum_table_new(false, t->seed);
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(t, &pos)) != NULL) {
            plum_table_put(map, plum_retain(e->key), plum_retain(e->value));
        }
        *result = plum_obj(&map->obj);
        return true;
    }
    case PLUM_METHOD_COUNTER_CLEAR:
        plum_table_clear(t);
        return true;
    default:
        snprintf(error, error_size, "internal error: unknown method %d", (int)m);
        return false;
    }
}

/* Methods on everything but a list: kept out of plum_run_method, so a
 * list method pays one test, as before deques, heaps and counters. */
#if defined(__GNUC__)
__attribute__((noinline))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
static bool
run_other_method(PlumMethod m, PlumValue *receiver, const PlumValue *args, int argc,
                 PlumValue *result, PlumErrorKind *kind, char *error, size_t error_size) {
    switch (methods[m].receiver) {
    case PLUM_RECEIVER_DEQUE:
        return run_deque_method(m, receiver, args, result, kind, error, error_size);
    case PLUM_RECEIVER_HEAP:
        return run_heap_method(m, receiver, args, argc, result, kind, error, error_size);
    case PLUM_RECEIVER_COUNTER:
        return run_counter_method(m, receiver, args, result, kind, error, error_size);
    default:
        if (run_table_method(m, receiver, args, result)) {
            return true;
        }
        snprintf(error, error_size, "internal error: unknown method %d", (int)m);
        return false;
    }
}

bool plum_run_method(PlumMethod m, PlumValue *receiver, const PlumValue *args, int argc,
                     PlumValue *result, PlumErrorKind *kind, char *error, size_t error_size) {
    *result = plum_none();
    *kind = PLUM_ERROR_INDEX;
    if (methods[m].receiver != PLUM_RECEIVER_LIST) {
        return run_other_method(m, receiver, args, argc, result, kind, error, error_size);
    }
    PlumList *list = methods[m].mutates ? plum_list_unique(receiver) : plum_as_list(*receiver);

    switch (m) {
    case PLUM_METHOD_LIST_PUSH:
        plum_list_push(list, plum_retain(args[0]));
        return true;
    case PLUM_METHOD_LIST_POP:
        if (list->len == 0) {
            snprintf(error, error_size, "pop() on an empty list");
            return false;
        }
        *result = list->items[--list->len]; /* the reference moves to the result */
        return true;
    case PLUM_METHOD_LIST_INSERT:
    case PLUM_METHOD_LIST_REMOVE_AT: {
        int64_t i = plum_as_int(args[0]);
        bool insert = m == PLUM_METHOD_LIST_INSERT;
        int64_t limit = (int64_t)list->len + (insert ? 1 : 0);
        if (i < 0 || i >= limit) {
            snprintf(error, error_size, "%s(%lld) is out of range for a list of %zu item%s",
                     insert ? "insert" : "remove_at", (long long)i, list->len,
                     list->len == 1 ? "" : "s");
            return false;
        }
        size_t at = (size_t)i;
        if (insert) {
            plum_list_push(list, plum_none()); /* make room */
            memmove(&list->items[at + 1], &list->items[at],
                    (list->len - 1 - at) * sizeof(PlumValue));
            list->items[at] = plum_retain(args[1]);
        } else {
            *result = list->items[at];
            memmove(&list->items[at], &list->items[at + 1],
                    (list->len - 1 - at) * sizeof(PlumValue));
            list->len--;
        }
        return true;
    }
    case PLUM_METHOD_LIST_CLEAR:
        for (size_t i = 0; i < list->len; i++) {
            plum_release(list->items[i]);
        }
        list->len = 0;
        return true;
    case PLUM_METHOD_LIST_REVERSE:
        for (size_t i = 0, j = list->len; i + 1 < j; i++, j--) {
            PlumValue t = list->items[i];
            list->items[i] = list->items[j - 1];
            list->items[j - 1] = t;
        }
        return true;
    case PLUM_METHOD_LIST_SORT:
        sort_list(list);
        return true;
    case PLUM_METHOD_LIST_FIRST:
    case PLUM_METHOD_LIST_LAST:
        if (list->len > 0) {
            *result = plum_retain(list->items[m == PLUM_METHOD_LIST_FIRST ? 0 : list->len - 1]);
        }
        return true;
    case PLUM_METHOD_LIST_MAX:
    case PLUM_METHOD_LIST_MIN:
        /* numbers or strings (objects are compared by the VM, with compare()) */
        if (list->len > 0) {
            size_t best = 0;
            int want = m == PLUM_METHOD_LIST_MAX ? 1 : -1;
            for (size_t i = 1; i < list->len; i++) {
                if (plum_compare_values(list->items[i], list->items[best]) == want) {
                    best = i;
                }
            }
            *result = plum_retain(list->items[best]);
        }
        return true;
    case PLUM_METHOD_LIST_SUM_FLOAT: {
        double total = 0.0;
        for (size_t i = 0; i < list->len; i++) {
            PlumValue x = list->items[i];
            total += plum_is_int(x) ? (double)plum_as_int(x) : plum_as_float(x);
        }
        *result = plum_float(total);
        return true;
    }
    case PLUM_METHOD_LIST_SUM: {
        int64_t total = 0;
        for (size_t i = 0; i < list->len; i++) {
            int64_t x = plum_as_int(list->items[i]);
            if ((x > 0 && total > INT64_MAX - x) || (x < 0 && total < INT64_MIN - x)) {
                *kind = PLUM_ERROR_OVERFLOW;
                snprintf(error, error_size,
                         "integer overflow: %lld + %lld doesn't fit in an int, in sum()",
                         (long long)total, (long long)x);
                return false;
            }
            total += x;
        }
        *result = plum_int(total);
        return true;
    }
    case PLUM_METHOD_LIST_REPEAT: {
        int64_t times = plum_as_int(args[0]);
        *kind = PLUM_ERROR_VALUE;
        if (times < 0) {
            snprintf(error, error_size, "repeat(%lld): the count must be 0 or more",
                     (long long)times);
            return false;
        }
        if (list->len > 0 && (uint64_t)times > PLUM_MAX_LIST / list->len) {
            snprintf(error, error_size,
                     "repeat(%lld): the list would have more than %zu items, the most a list "
                     "can hold",
                     (long long)times, PLUM_MAX_LIST);
            return false;
        }
        size_t n = list->len * (size_t)times;
        PlumList *out = plum_list_new(n);
        for (int64_t t = 0; list->len > 0 && t < times; t++) {
            for (size_t i = 0; i < list->len; i++) {
                out->items[out->len++] = plum_retain(list->items[i]);
            }
        }
        *result = plum_obj(&out->obj);
        return true;
    }
    case PLUM_METHOD_LIST_REVERSED: {
        PlumList *copy = plum_list_new(list->len);
        for (size_t i = list->len; i > 0; i--) {
            copy->items[list->len - i] = plum_retain(list->items[i - 1]);
        }
        copy->len = list->len;
        *result = plum_obj(&copy->obj);
        return true;
    }
    case PLUM_METHOD_LIST_CONTAINS:
    case PLUM_METHOD_LIST_INDEX_OF:
        for (size_t i = 0; i < list->len; i++) {
            if (plum_values_equal(list->items[i], args[0])) {
                *result = m == PLUM_METHOD_LIST_CONTAINS ? plum_bool(true) : plum_int((int64_t)i);
                return true;
            }
        }
        *result = m == PLUM_METHOD_LIST_CONTAINS ? plum_bool(false) : plum_none();
        return true;
    case PLUM_METHOD_LIST_SORTED: {
        PlumList *copy = copy_list(list);
        sort_list(copy);
        *result = plum_obj(&copy->obj);
        return true;
    }
    case PLUM_METHOD_LIST_JOIN: {
        /* the separator defaults to "" (passed as none) */
        const PlumString *sep = argc > 0 && !plum_is_none(args[0]) ? plum_as_string(args[0]) : NULL;
        size_t sep_len = sep != NULL ? sep->len : 0;
        size_t total = 0;
        for (size_t i = 0; i < list->len; i++) {
            total = plum_add_size(total, plum_as_string(list->items[i])->len);
            if (i > 0) {
                total = plum_add_size(total, sep_len);
            }
        }
        if (total > PLUM_MAX_STRING) {
            *kind = PLUM_ERROR_VALUE;
            snprintf(error, error_size,
                     "join: the text would be longer than %zu bytes, the most a str can hold",
                     PLUM_MAX_STRING);
            return false;
        }
        PlumString *s = plum_string_alloc(total);
        size_t at = 0;
        for (size_t i = 0; i < list->len; i++) {
            if (i > 0 && sep_len > 0) {
                memcpy(s->chars + at, sep->chars, sep_len);
                at += sep_len;
            }
            const PlumString *part = plum_as_string(list->items[i]);
            memcpy(s->chars + at, part->chars, part->len);
            at += part->len;
        }
        *result = plum_obj(&s->obj);
        return true;
    }
    default:
        break;
    }
    snprintf(error, error_size, "internal error: unknown method %d", (int)m);
    return false;
}
