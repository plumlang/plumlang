/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "vm/collections.h"

#include "util/alloc.h"

#include <string.h>

/* ------------------------------------------------------------------ */
/* Deques                                                              */
/* ------------------------------------------------------------------ */

PlumDeque *plum_deque_new(void) {
    PlumDeque *d = plum_alloc_zeroed(1, sizeof *d);
    d->obj.refcount = 1;
    d->obj.type = PLUM_OBJ_DEQUE;
    plum_alloc_count(PLUM_MADE_DEQUE);
    return d;
}

/* Room for one more item: a buffer twice the size, the items moved to its
 * start in order. */
static void deque_grow(PlumDeque *d) {
    if (d->len < d->cap) {
        return;
    }
    size_t cap = d->cap < 8 ? 8 : plum_mul_size(d->cap, 2);
    PlumValue *items = plum_alloc_zeroed(cap, sizeof(PlumValue));
    for (size_t i = 0; i < d->len; i++) {
        items[i] = plum_deque_at(d, i);
    }
    plum_free(d->items);
    d->items = items;
    d->cap = cap;
    d->head = 0;
}

void plum_deque_push_back(PlumDeque *d, PlumValue v) {
    deque_grow(d);
    d->items[(d->head + d->len) & (d->cap - 1)] = v;
    d->len++;
}

void plum_deque_push_front(PlumDeque *d, PlumValue v) {
    deque_grow(d);
    d->head = (d->head + d->cap - 1) & (d->cap - 1);
    d->items[d->head] = v;
    d->len++;
}

PlumValue plum_deque_pop_back(PlumDeque *d) {
    d->len--;
    return d->items[(d->head + d->len) & (d->cap - 1)];
}

PlumValue plum_deque_pop_front(PlumDeque *d) {
    PlumValue v = d->items[d->head];
    d->head = (d->head + 1) & (d->cap - 1);
    d->len--;
    return v;
}

void plum_deque_clear(PlumDeque *d) {
    for (size_t i = 0; i < d->len; i++) {
        plum_release(plum_deque_at(d, i));
    }
    d->len = 0;
    d->head = 0;
}

PlumDeque *plum_deque_unique(PlumValue *slot) {
    PlumDeque *d = plum_as_deque(*slot);
    if (plum_obj_unique(&d->obj)) {
        return d;
    }
    PlumDeque *copy = plum_deque_new();
    if (d->len > 0) {
        copy->cap = d->cap;
        copy->items = plum_alloc_zeroed(d->cap, sizeof(PlumValue));
        for (size_t i = 0; i < d->len; i++) {
            copy->items[i] = plum_retain(plum_deque_at(d, i));
        }
        copy->len = d->len;
    }
    plum_release(*slot); /* this holder lets go of the shared one */
    *slot = plum_obj(&copy->obj);
    return copy;
}

PlumList *plum_deque_to_list(const PlumDeque *d) {
    PlumList *list = plum_list_new(d->len);
    for (size_t i = 0; i < d->len; i++) {
        list->items[i] = plum_retain(plum_deque_at(d, i));
    }
    list->len = d->len;
    return list;
}

/* ------------------------------------------------------------------ */
/* Heaps                                                               */
/* ------------------------------------------------------------------ */

PlumHeap *plum_heap_new(PlumValue key_fn) {
    PlumHeap *h = plum_alloc_zeroed(1, sizeof *h);
    h->obj.refcount = 1;
    h->obj.type = PLUM_OBJ_HEAP;
    plum_alloc_count(PLUM_MADE_HEAP);
    h->key_fn = key_fn;
    return h;
}

/* Does entry `a` come out before entry `b`? Keys first (the items, for a
 * heap without a key function), then the order they were pushed in. The
 * checker made sure every key of a heap is a number, a str or a tuple of
 * them, all of one type. */
static bool before(const PlumHeap *h, const PlumHeapEntry *a, const PlumHeapEntry *b) {
    bool keyed = !plum_is_none(h->key_fn);
    int c = plum_compare_values(keyed ? a->key : a->item, keyed ? b->key : b->item);
    return c != 0 ? c < 0 : a->order < b->order;
}

static void sift_up(PlumHeap *h, size_t i) {
    PlumHeapEntry e = h->entries[i];
    while (i > 0) {
        size_t parent = (i - 1) / 2;
        if (!before(h, &e, &h->entries[parent])) {
            break;
        }
        h->entries[i] = h->entries[parent];
        i = parent;
    }
    h->entries[i] = e;
}

static void sift_down(PlumHeap *h, size_t i) {
    PlumHeapEntry e = h->entries[i];
    for (;;) {
        size_t child = 2 * i + 1;
        if (child >= h->len) {
            break;
        }
        if (child + 1 < h->len && before(h, &h->entries[child + 1], &h->entries[child])) {
            child++;
        }
        if (!before(h, &h->entries[child], &e)) {
            break;
        }
        h->entries[i] = h->entries[child];
        i = child;
    }
    h->entries[i] = e;
}

void plum_heap_push(PlumHeap *h, PlumValue item, PlumValue key) {
    if (h->len == h->cap) {
        size_t cap = h->cap < 8 ? 8 : plum_mul_size(h->cap, 2);
        h->entries = plum_realloc_array(h->entries, cap, sizeof(PlumHeapEntry));
        h->cap = cap;
    }
    h->entries[h->len].item = item;
    h->entries[h->len].key = key;
    h->entries[h->len].order = h->next++;
    h->len++;
    sift_up(h, h->len - 1);
}

PlumHeap *plum_heap_of(const PlumList *items) {
    PlumHeap *h = plum_heap_new(plum_none());
    if (items->len == 0) {
        return h;
    }
    h->entries = plum_alloc_zeroed(items->len, sizeof(PlumHeapEntry));
    h->cap = items->len;
    for (size_t i = 0; i < items->len; i++) {
        h->entries[i].item = plum_retain(items->items[i]);
        h->entries[i].key = plum_none();
        h->entries[i].order = i;
    }
    h->len = items->len;
    h->next = items->len;
    for (size_t i = h->len / 2; i > 0; i--) {
        sift_down(h, i - 1);
    }
    return h;
}

PlumValue plum_heap_pop(PlumHeap *h) {
    PlumHeapEntry top = h->entries[0];
    h->len--;
    if (h->len > 0) {
        h->entries[0] = h->entries[h->len];
        sift_down(h, 0);
    }
    plum_release(top.key);
    return top.item;
}

void plum_heap_clear(PlumHeap *h) {
    for (size_t i = 0; i < h->len; i++) {
        plum_release(h->entries[i].item);
        plum_release(h->entries[i].key);
    }
    h->len = 0;
}

PlumHeap *plum_heap_unique(PlumValue *slot) {
    PlumHeap *h = plum_as_heap(*slot);
    if (plum_obj_unique(&h->obj)) {
        return h;
    }
    PlumHeap *copy = plum_heap_new(plum_retain(h->key_fn));
    if (h->len > 0) {
        copy->entries = plum_alloc_zeroed(h->len, sizeof(PlumHeapEntry));
        copy->cap = h->len;
        for (size_t i = 0; i < h->len; i++) {
            copy->entries[i].item = plum_retain(h->entries[i].item);
            copy->entries[i].key = plum_retain(h->entries[i].key);
            copy->entries[i].order = h->entries[i].order;
        }
        copy->len = h->len;
    }
    copy->next = h->next;
    plum_release(*slot); /* this holder lets go of the shared one */
    *slot = plum_obj(&copy->obj);
    return copy;
}

void plum_heap_order(const PlumHeap *h, size_t *order) {
    /* a bottom-up merge sort of positions; no two entries are equal, since
     * their order numbers differ */
    size_t n = h->len;
    for (size_t i = 0; i < n; i++) {
        order[i] = i;
    }
    if (n < 2) {
        return;
    }
    size_t *tmp = plum_alloc_zeroed(n, sizeof(size_t));
    for (size_t width = 1; width < n; width *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * width) {
            size_t mid = lo + width < n ? lo + width : n;
            size_t hi = lo + 2 * width < n ? lo + 2 * width : n;
            size_t i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                tmp[k++] = before(h, &h->entries[order[j]], &h->entries[order[i]]) ? order[j++]
                                                                                   : order[i++];
            }
            while (i < mid) {
                tmp[k++] = order[i++];
            }
            while (j < hi) {
                tmp[k++] = order[j++];
            }
        }
        memcpy(order, tmp, n * sizeof(size_t));
    }
    plum_free(tmp);
}

PlumList *plum_heap_sorted(const PlumHeap *h) {
    PlumList *list = plum_list_new(h->len);
    if (h->len == 0) {
        return list;
    }
    size_t *order = plum_alloc_zeroed(h->len, sizeof(size_t));
    plum_heap_order(h, order);
    for (size_t i = 0; i < h->len; i++) {
        list->items[i] = plum_retain(h->entries[order[i]].item);
    }
    list->len = h->len;
    plum_free(order);
    return list;
}
