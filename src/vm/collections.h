/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Deques and heaps at run time (spec 3.4). Like lists, both are values:
 * assigning one shares it, and a change through a shared one copies it
 * first (plum_deque_unique, plum_heap_unique). Counters are tables
 * (vm/table.h).
 *
 * A deque is a ring buffer: `cap` is zero or a power of two, and item i
 * (0 at the front) sits at items[(head + i) & (cap - 1)], so either end
 * grows or shrinks in O(1).
 *
 * A heap is a binary min-heap of entries. An entry's key is what it is
 * ordered by: the item itself, or what the heap's key function gave for it
 * when it was pushed (spec 3.4: the function runs once per push, in the
 * VM, since it is Plumlang code). Entries with equal keys come out in the
 * order they went in: each carries the number of its push, which breaks
 * ties, so the order a heap pops in is fully determined.
 */
#ifndef PLUM_VM_COLLECTIONS_H
#define PLUM_VM_COLLECTIONS_H

#include "vm/value.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct PlumDeque {
    PlumObj obj;
    size_t len;
    size_t cap;  /* zero or a power of two */
    size_t head; /* where item 0 is */
    PlumValue *items;
} PlumDeque;

static inline PlumDeque *plum_as_deque(PlumValue v) {
    return (PlumDeque *)(void *)plum_as_obj(v);
}

/* Item `i` (0 is the front, below len), borrowed. */
static inline PlumValue plum_deque_at(const PlumDeque *d, size_t i) {
    return d->items[(d->head + i) & (d->cap - 1)];
}

/* An empty deque with one reference. */
PlumDeque *plum_deque_new(void);
/* Add `v` at the back or the front, taking over its reference. The deque
 * must not be shared, and must have fewer than PLUM_MAX_LIST items. */
void plum_deque_push_back(PlumDeque *d, PlumValue v);
void plum_deque_push_front(PlumDeque *d, PlumValue v);
/* Take the item at the back or the front (the deque isn't empty); its
 * reference moves to the result. */
PlumValue plum_deque_pop_back(PlumDeque *d);
PlumValue plum_deque_pop_front(PlumDeque *d);
void plum_deque_clear(PlumDeque *d);
/* The deque in `*slot`, copied first if shared (copy-on-write). */
PlumDeque *plum_deque_unique(PlumValue *slot);
/* Its items, front to back, as a new list. */
PlumList *plum_deque_to_list(const PlumDeque *d);

typedef struct PlumHeapEntry {
    PlumValue item;
    PlumValue key;  /* none when the heap has no key function */
    uint64_t order; /* the number of its push: equal keys pop first in, first out */
} PlumHeapEntry;

typedef struct PlumHeap {
    PlumObj obj;
    size_t len;
    size_t cap;
    PlumHeapEntry *entries; /* entries[0] is the smallest */
    PlumValue key_fn;       /* (T) -> K, or none: ordered by the items */
    uint64_t next;          /* the order number of the next push */
} PlumHeap;

static inline PlumHeap *plum_as_heap(PlumValue v) {
    return (PlumHeap *)(void *)plum_as_obj(v);
}

/* An empty heap with one reference, ordered by `key_fn` (whose reference
 * it takes over), or by its items when that is none. */
PlumHeap *plum_heap_new(PlumValue key_fn);
/* A heap of a list's items, ordered by the items themselves: O(n). */
PlumHeap *plum_heap_of(const PlumList *items);
/* Add `item` with `key` (none for a heap without a key function), taking
 * over both references. The heap must not be shared. */
void plum_heap_push(PlumHeap *h, PlumValue item, PlumValue key);
/* Take the smallest item (the heap isn't empty); its reference moves to
 * the result. */
PlumValue plum_heap_pop(PlumHeap *h);
void plum_heap_clear(PlumHeap *h);
/* The heap in `*slot`, copied first if shared (copy-on-write). */
PlumHeap *plum_heap_unique(PlumValue *slot);
/* The positions of its entries in the order they would pop, into `order`
 * (room for h->len). */
void plum_heap_order(const PlumHeap *h, size_t *order);
/* Its items in the order they would pop, as a new list. */
PlumList *plum_heap_sorted(const PlumHeap *h);

#endif /* PLUM_VM_COLLECTIONS_H */
