/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "vm/value.h"

#include "compiler/chunk.h"
#include "util/alloc.h"
#include "util/fmt.h"
#include "vm/collections.h"
#include "vm/table.h"
#include "vm/text.h"

#include <string.h>

PlumString *plum_string_alloc_room(size_t len, size_t cap) {
    if (cap < len) {
        cap = len;
    }
    PlumString *s = plum_alloc(plum_add_size(sizeof(PlumString), plum_add_size(cap, 1)));
    s->obj.refcount = 1;
    s->obj.type = PLUM_OBJ_STRING;
    s->obj.flags = 0;
    plum_alloc_count(PLUM_MADE_STRING);
    s->len = len;
    s->chars = (char *)(s + 1);
    s->chars[len] = '\0';
    s->char_count = 0;
    s->counted = false;
    s->cap = cap <= UINT32_MAX ? (uint32_t)cap : 0; /* 0: no room past `len` */
    return s;
}

PlumString *plum_string_alloc(size_t len) {
    return plum_string_alloc_room(len, len);
}

/* Room for `need` bytes in a string `+=` is building: half as much again
 * as before, so appending a line at a time copies each byte a bounded
 * number of times. */
static size_t grown_room(size_t need, size_t cap) {
    size_t room = cap + cap / 2;
    if (room < 32) {
        room = 32;
    }
    if (room > PLUM_MAX_STRING) {
        room = PLUM_MAX_STRING;
    }
    return room < need ? need : room;
}

void plum_string_append(PlumValue *slot, const PlumValue *parts, size_t n) {
    PlumString *s = plum_as_string(*slot);
    PlumString *shared = NULL;
    size_t len = s->len;
    for (size_t i = 0; i < n; i++) {
        len = plum_add_size(len, plum_as_string(parts[i])->len);
    }
    size_t at = s->len;
    size_t cap = s->cap > s->len ? s->cap : s->len;
    if (!plum_obj_unique(&s->obj)) {
        /* copy-on-write; the parts may include the shared string itself,
         * which is let go of only once they are copied */
        shared = s;
        s = plum_string_alloc_room(len, grown_room(len, shared->len));
        memcpy(s->chars, shared->chars, shared->len);
        s->char_count = shared->char_count;
        s->counted = shared->counted;
        *slot = plum_obj(&s->obj);
    } else if (len > cap) {
        /* No one else can see it, so changing it is invisible; none of the
         * parts is `s`, which would make a second owner. */
        size_t room = grown_room(len, cap);
        s = plum_realloc(s, plum_add_size(sizeof(PlumString), plum_add_size(room, 1)));
        s->chars = (char *)(s + 1);
        s->cap = (uint32_t)room;
        *slot = plum_obj(&s->obj);
    }
    for (size_t i = 0; i < n; i++) {
        const PlumString *part = plum_as_string(parts[i]);
        memcpy(s->chars + at, part->chars, part->len);
        if (s->counted) {
            s->char_count += plum_utf8_length(part->chars, part->len);
        }
        at += part->len;
    }
    s->len = len;
    s->chars[len] = '\0';
    if (shared != NULL) {
        plum_release(plum_obj(&shared->obj));
    }
}

size_t plum_string_length(PlumString *s) {
    if (!s->counted) {
        s->char_count = plum_utf8_length(s->chars, s->len);
        s->counted = true;
    }
    return s->char_count;
}

size_t plum_string_offset(PlumString *s, size_t index) {
    if (plum_string_length(s) == s->len) {
        return index; /* ASCII */
    }
    size_t seen = 0, i = 0;
    for (; i < s->len; i++) {
        if (((unsigned char)s->chars[i] & 0xC0) != 0x80) {
            if (seen == index) {
                return i;
            }
            seen++;
        }
    }
    return i;
}

PlumString *plum_string_new(const char *chars, size_t len) {
    PlumString *s = plum_string_alloc(len);
    if (len > 0) {
        memcpy(s->chars, chars, len);
    }
    return s;
}

#if PLUM_NANBOX
PlumValue plum_int_boxed(int64_t i) {
    PlumBigInt *b = plum_alloc(sizeof *b);
    b->obj.refcount = 1;
    b->obj.type = PLUM_OBJ_INT;
    b->obj.flags = PLUM_OBJ_FROZEN;
    b->i = i;
    return plum_obj(&b->obj);
}

void plum_set_int_slow(PlumValue *slot, int64_t i) {
    PlumValue old = *slot;
    *slot = plum_int(i);
    plum_release_int(old);
}
#endif

PlumList *plum_list_new(size_t cap) {
    PlumList *list = plum_alloc_zeroed(1, sizeof *list);
    list->obj.refcount = 1;
    list->obj.type = PLUM_OBJ_LIST;
    plum_alloc_count(PLUM_MADE_LIST);
    if (cap > 0) {
        list->items = plum_alloc_zeroed(cap, sizeof(PlumValue));
        list->cap = cap;
    }
    return list;
}

void plum_list_push(PlumList *list, PlumValue v) {
    if (list->len == list->cap) {
        size_t cap = list->cap < 4 ? 4 : plum_mul_size(list->cap, 2);
        list->items = plum_realloc_array(list->items, cap, sizeof(PlumValue));
        list->cap = cap;
    }
    list->items[list->len++] = v;
}

PlumList *plum_list_unique(PlumValue *slot) {
    PlumList *list = plum_as_list(*slot);
    if (plum_obj_unique(&list->obj)) {
        return list;
    }
    PlumList *copy = plum_list_new(list->len);
    for (size_t i = 0; i < list->len; i++) {
        copy->items[i] = plum_retain(list->items[i]);
    }
    copy->len = list->len;
    plum_release(*slot); /* this holder lets go of the shared (or frozen) one */
    *slot = plum_obj(&copy->obj);
    return copy;
}

PlumTuple *plum_tuple_new(uint32_t len) {
    PlumTuple *t = plum_alloc(plum_add_size(sizeof *t, plum_mul_size(len, sizeof(PlumValue))));
    t->obj.refcount = 1;
    t->obj.type = PLUM_OBJ_TUPLE;
    t->obj.flags = 0;
    plum_alloc_count(PLUM_MADE_TUPLE);
    t->len = len;
    t->items = (PlumValue *)(t + 1);
    for (uint32_t i = 0; i < len; i++) {
        t->items[i] = plum_none();
    }
    return t;
}

PlumValue plum_json_null(void) {
    PlumObj *o = plum_alloc(sizeof *o);
    o->refcount = 1;
    o->type = PLUM_OBJ_JSON_NULL;
    o->flags = PLUM_OBJ_FROZEN;
    return plum_obj(o);
}

/* Does `v` hold a none within `levels` levels of lists, maps and tuples? */
static bool holds_none(PlumValue v, int levels) {
    if (plum_is_none(v)) {
        return true;
    }
    if (levels <= 0) {
        return false;
    }
    if (plum_is_obj(v, PLUM_OBJ_LIST)) {
        const PlumList *list = plum_as_list(v);
        for (size_t i = 0; i < list->len; i++) {
            if (holds_none(list->items[i], levels - 1)) {
                return true;
            }
        }
    } else if (plum_is_obj(v, PLUM_OBJ_TUPLE)) {
        const PlumTuple *t = plum_as_tuple(v);
        for (uint32_t i = 0; i < t->len; i++) {
            if (holds_none(t->items[i], levels - 1)) {
                return true;
            }
        }
    } else if (plum_is_obj(v, PLUM_OBJ_MAP) && !plum_as_table(v)->is_set) {
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(plum_as_table(v), &pos)) != NULL) {
            if (holds_none(e->value, levels - 1)) {
                return true;
            }
        }
    }
    return false;
}

/* A new reference to `v` with each none in its first `levels` levels a JSON null. */
static PlumValue json_from(PlumValue v, int levels) {
    if (plum_is_none(v)) {
        return plum_json_null();
    }
    if (!holds_none(v, levels)) {
        return plum_retain(v);
    }
    if (plum_is_obj(v, PLUM_OBJ_LIST)) {
        const PlumList *list = plum_as_list(v);
        PlumList *copy = plum_list_new(list->len);
        for (size_t i = 0; i < list->len; i++) {
            copy->items[i] = json_from(list->items[i], levels - 1);
        }
        copy->len = list->len;
        return plum_obj(&copy->obj);
    }
    if (plum_is_obj(v, PLUM_OBJ_TUPLE)) {
        const PlumTuple *t = plum_as_tuple(v);
        PlumTuple *copy = plum_tuple_new(t->len);
        for (uint32_t i = 0; i < t->len; i++) {
            copy->items[i] = json_from(t->items[i], levels - 1);
        }
        return plum_obj(&copy->obj);
    }
    /* a map (holds_none looks in nothing else): a copy, its values converted */
    PlumValue slot = plum_retain(v);
    PlumTable *copy = plum_table_unique(&slot);
    for (size_t i = 0; i < copy->used; i++) {
        PlumTableEntry *e = &copy->entries[i];
        if (!e->removed) {
            PlumValue old = e->value;
            e->value = json_from(old, levels - 1);
            plum_release(old);
        }
    }
    return slot;
}

PlumValue plum_to_json(PlumValue v, int levels, bool keep_top) {
    if (keep_top && plum_is_none(v)) {
        return v;
    }
    return json_from(v, levels);
}

PlumTreeInfo *plum_tree_info_new(const char *name, PlumTreeInfo *parent, int field_count,
                                 const char *const *field_names) {
    PlumTreeInfo *info = plum_alloc_zeroed(1, sizeof *info);
    info->obj.refcount = 1;
    info->obj.type = PLUM_OBJ_TREE_INFO;
    info->name = name;
    info->parent = parent;
    if (parent != NULL) {
        parent->obj.refcount++;
    }
    info->field_count = field_count;
    info->field_names =
        plum_alloc_zeroed(field_count > 0 ? (size_t)field_count : 1, sizeof(const char *));
    for (int i = 0; i < field_count; i++) {
        info->field_names[i] = field_names[i];
    }
    return info;
}

PlumObject *plum_object_new(PlumTreeInfo *tree) {
    size_t n = (size_t)tree->field_count;
    PlumObject *o = plum_alloc(plum_add_size(sizeof *o, plum_mul_size(n, sizeof(PlumValue))));
    o->obj.refcount = 1;
    o->obj.type = PLUM_OBJ_OBJECT;
    o->obj.flags = 0;
    plum_alloc_count(tree->kind != NULL ? PLUM_MADE_KIND : PLUM_MADE_OBJECT);
    o->tree = tree;
    o->weak = NULL;
    tree->obj.refcount++;
    o->fields = (PlumValue *)(o + 1);
    for (size_t i = 0; i < n; i++) {
        o->fields[i] = plum_none();
    }
    return o;
}

const char *plum_error_name(PlumErrorKind kind) {
    static const char *const names[] = {
#define PLUM_ERROR_NAME(id, name) name,
        PLUM_ERRORS(PLUM_ERROR_NAME)
#undef PLUM_ERROR_NAME
    };
    return (unsigned)kind < PLUM_ERROR_COUNT ? names[kind] : "Error";
}

PlumWeak *plum_weak_of(PlumObject *o) {
    if (o->weak != NULL) {
        o->weak->obj.refcount++;
        return o->weak;
    }
    PlumWeak *w = plum_alloc_zeroed(1, sizeof *w);
    w->obj.refcount = 1;
    w->obj.type = PLUM_OBJ_WEAK;
    plum_alloc_count(PLUM_MADE_WEAK);
    w->target = o;
    o->weak = w;
    return w;
}

bool plum_tree_is(const PlumTreeInfo *tree, const PlumTreeInfo *ancestor) {
    for (; tree != NULL; tree = tree->parent) {
        if (tree == ancestor) {
            return true;
        }
    }
    return false;
}

PlumCell *plum_cell_new(PlumValue v) {
    PlumCell *cell = plum_alloc(sizeof *cell);
    cell->obj.refcount = 1;
    cell->obj.type = PLUM_OBJ_CELL;
    cell->obj.flags = 0;
    plum_alloc_count(PLUM_MADE_CELL);
    cell->value = v;
    return cell;
}

PlumClosure *plum_closure_new(PlumFunction *fn) {
    PlumClosure *c = plum_alloc_zeroed(1, sizeof *c);
    c->obj.refcount = 1;
    c->obj.type = PLUM_OBJ_CLOSURE;
    plum_alloc_count(PLUM_MADE_CLOSURE);
    c->fn = fn;
    fn->obj.refcount++;
    c->count = fn->capture_count;
    c->cells = plum_alloc_zeroed(fn->capture_count > 0 ? (size_t)fn->capture_count : 1,
                                 sizeof(PlumCell *));
    return c;
}

PlumFunction *plum_function_new(const char *name, int arity) {
    PlumFunction *fn = plum_alloc_zeroed(1, sizeof *fn);
    fn->obj.refcount = 1;
    fn->obj.type = PLUM_OBJ_FUNCTION;
    fn->name = name;
    fn->arity = arity;
    fn->chunk = plum_alloc(sizeof *fn->chunk);
    plum_chunk_init(fn->chunk);
    return fn;
}

/*
 * Objects freed by one release, waiting for their own references to be let
 * go. Freeing works through this list instead of recursing, so a long chain
 * (a linked list of a million nodes) can't run the C stack out.
 */
typedef struct Pending {
    PlumObj *local[32];
    PlumObj **items;
    size_t len;
    size_t cap;
} Pending;

static void pending_push(Pending *p, PlumObj *obj) {
    if (p->len == p->cap) {
        size_t cap = p->cap * 2;
        if (p->items == p->local) {
            PlumObj **heap = plum_alloc_zeroed(cap, sizeof(PlumObj *));
            memcpy(heap, p->local, p->len * sizeof(PlumObj *));
            p->items = heap;
        } else {
            p->items = plum_realloc_array(p->items, cap, sizeof(PlumObj *));
        }
        p->cap = cap;
    }
    p->items[p->len++] = obj;
}

/* Let go of one reference; an object nothing holds joins the list. */
static void drop_ref(Pending *p, PlumValue v) {
    if (plum_is_ref(v) && --plum_as_obj(v)->refcount == 0) {
        pending_push(p, plum_as_obj(v));
    }
}

static void drop_obj(Pending *p, PlumObj *obj) {
    if (obj != NULL && --obj->refcount == 0) {
        pending_push(p, obj);
    }
}

/* Free one object, handing what it held to the list. */
static void free_object(PlumObj *obj, Pending *p) {
    switch ((PlumObjType)obj->type) {
    case PLUM_OBJ_STRING:
    case PLUM_OBJ_INT:
    case PLUM_OBJ_JSON_NULL:
        plum_free(obj);
        return;
    case PLUM_OBJ_FUNCTION: {
        PlumFunction *fn = (PlumFunction *)obj;
        plum_chunk_free(fn->chunk);
        plum_free(fn->chunk);
        plum_free(fn->captures);
        plum_free(fn);
        return;
    }
    case PLUM_OBJ_TREE_INFO: {
        PlumTreeInfo *info = (PlumTreeInfo *)obj;
        drop_obj(p, info->parent != NULL ? &info->parent->obj : NULL);
        plum_free(info->field_names);
        plum_free(info->methods);
        plum_free(info->traits);
        plum_free(info);
        return;
    }
    case PLUM_OBJ_OBJECT: {
        PlumObject *o = (PlumObject *)obj;
        for (int i = 0; i < o->tree->field_count; i++) {
            drop_ref(p, o->fields[i]);
        }
        drop_obj(p, &o->tree->obj);
        if (o->weak != NULL) {
            o->weak->target = NULL; /* weak references to it now read none */
        }
        plum_free(o);
        return;
    }
    case PLUM_OBJ_TASK:
        plum_task_destroy(obj);
        return;
    case PLUM_OBJ_HANDLE: {
        PlumHandle *h = (PlumHandle *)(void *)obj;
        if (h->fd >= 0 && h->close != NULL) {
            h->close(h);
        }
        plum_free(h->in);
        plum_free(h);
        return;
    }
    case PLUM_OBJ_CHANNEL:
        plum_channel_destroy(obj);
        return;
    case PLUM_OBJ_WEAK: {
        PlumWeak *w = (PlumWeak *)obj;
        if (w->target != NULL) {
            w->target->weak = NULL;
        }
        plum_free(w);
        return;
    }
    case PLUM_OBJ_CELL: {
        PlumCell *cell = (PlumCell *)obj;
        drop_ref(p, cell->value);
        plum_free(cell);
        return;
    }
    case PLUM_OBJ_CLOSURE: {
        PlumClosure *c = (PlumClosure *)obj;
        for (int i = 0; i < c->count; i++) {
            drop_obj(p, c->cells[i] != NULL ? &c->cells[i]->obj : NULL);
        }
        plum_free(c->cells);
        drop_obj(p, &c->fn->obj);
        plum_free(c);
        return;
    }
    case PLUM_OBJ_LIST: {
        PlumList *list = (PlumList *)obj;
        for (size_t i = 0; i < list->len; i++) {
            drop_ref(p, list->items[i]);
        }
        plum_free(list->items);
        plum_free(list);
        return;
    }
    case PLUM_OBJ_TUPLE: {
        PlumTuple *t = (PlumTuple *)(void *)obj;
        for (uint32_t i = 0; i < t->len; i++) {
            drop_ref(p, t->items[i]);
        }
        plum_free(t);
        return;
    }
    case PLUM_OBJ_DEQUE: {
        PlumDeque *d = (PlumDeque *)(void *)obj;
        for (size_t i = 0; i < d->len; i++) {
            drop_ref(p, plum_deque_at(d, i));
        }
        plum_free(d->items);
        plum_free(d);
        return;
    }
    case PLUM_OBJ_HEAP: {
        PlumHeap *h = (PlumHeap *)(void *)obj;
        for (size_t i = 0; i < h->len; i++) {
            drop_ref(p, h->entries[i].item);
            drop_ref(p, h->entries[i].key);
        }
        drop_ref(p, h->key_fn);
        plum_free(h->entries);
        plum_free(h);
        return;
    }
    case PLUM_OBJ_MAP: {
        PlumTable *t = (PlumTable *)obj;
        for (size_t i = 0; i < t->used; i++) {
            drop_ref(p, t->entries[i].key);
            drop_ref(p, t->entries[i].value);
        }
        t->used = 0;
        t->count = 0;
        plum_table_free(t);
        return;
    }
    }
}

void plum_release(PlumValue v) {
    if (!plum_is_ref(v) || --plum_as_obj(v)->refcount != 0) {
        return;
    }
    Pending p;
    p.items = p.local;
    p.len = 0;
    p.cap = sizeof p.local / sizeof p.local[0];
    pending_push(&p, plum_as_obj(v));
    while (p.len > 0) {
        free_object(p.items[--p.len], &p);
    }
    if (p.items != p.local) {
        plum_free(p.items);
    }
}

/* Pairs of values still to compare, for plum_values_equal. */
typedef struct Pairs {
    PlumValue *items; /* a, b, a, b, ... */
    size_t len;       /* values, two per pair */
    size_t cap;
    PlumValue local[32];
} Pairs;

static void pairs_push(Pairs *p, PlumValue a, PlumValue b) {
    if (p->len + 2 > p->cap) {
        size_t cap = plum_mul_size(p->cap, 2);
        PlumValue *items = plum_alloc_zeroed(cap, sizeof(PlumValue));
        memcpy(items, p->items, p->len * sizeof(PlumValue));
        if (p->items != p->local) {
            plum_free(p->items);
        }
        p->items = items;
        p->cap = cap;
    }
    p->items[p->len++] = a;
    p->items[p->len++] = b;
}

/*
 * Do a and b look the same at the top? What's inside lists, maps and kind
 * values goes on `todo` to compare after, so deeply nested values need no
 * deep C recursion.
 */
static bool equal_here(PlumValue a, PlumValue b, Pairs *todo) {
    PlumValueType ta = plum_value_type(a), tb = plum_value_type(b);
    if (ta == PLUM_VAL_INT && tb == PLUM_VAL_FLOAT) {
        return (double)plum_as_int(a) == plum_as_float(b);
    }
    if (ta == PLUM_VAL_FLOAT && tb == PLUM_VAL_INT) {
        return plum_as_float(a) == (double)plum_as_int(b);
    }
    if (ta != tb) {
        return false;
    }
    switch (ta) {
    case PLUM_VAL_NONE:
        return true;
    case PLUM_VAL_BOOL:
        return plum_as_bool(a) == plum_as_bool(b);
    case PLUM_VAL_INT:
        return plum_as_int(a) == plum_as_int(b);
    case PLUM_VAL_FLOAT:
        return plum_as_float(a) == plum_as_float(b);
    case PLUM_VAL_OBJ:
        if (plum_as_obj(a) == plum_as_obj(b)) {
            return true;
        }
        if (plum_as_obj(a)->type == PLUM_OBJ_JSON_NULL) {
            return plum_as_obj(b)->type == PLUM_OBJ_JSON_NULL; /* every null is the same */
        }
        if (plum_as_obj(a)->type == PLUM_OBJ_STRING && plum_as_obj(b)->type == PLUM_OBJ_STRING) {
            PlumString *x = plum_as_string(a), *y = plum_as_string(b);
            return x->len == y->len && memcmp(x->chars, y->chars, x->len) == 0;
        }
        if (plum_as_obj(a)->type == PLUM_OBJ_LIST && plum_as_obj(b)->type == PLUM_OBJ_LIST) {
            PlumList *x = plum_as_list(a), *y = plum_as_list(b);
            if (x->len != y->len) {
                return false;
            }
            for (size_t i = 0; i < x->len; i++) {
                pairs_push(todo, x->items[i], y->items[i]);
            }
            return true;
        }
        if (plum_as_obj(a)->type == PLUM_OBJ_TUPLE && plum_as_obj(b)->type == PLUM_OBJ_TUPLE) {
            const PlumTuple *x = plum_as_tuple(a), *y = plum_as_tuple(b);
            if (x->len != y->len) {
                return false;
            }
            for (uint32_t i = 0; i < x->len; i++) {
                pairs_push(todo, x->items[i], y->items[i]);
            }
            return true;
        }
        if (plum_as_obj(a)->type == PLUM_OBJ_MAP && plum_as_obj(b)->type == PLUM_OBJ_MAP) {
            const PlumTable *x = plum_as_table(a), *y = plum_as_table(b);
            if (x->count != y->count || x->is_set != y->is_set || x->is_counter != y->is_counter) {
                return false;
            }
            int64_t pos = 0;
            const PlumTableEntry *e;
            while ((e = plum_table_next(x, &pos)) != NULL) {
                const PlumValue *v = plum_table_find(y, e->key);
                if (v == NULL) {
                    return false;
                }
                pairs_push(todo, e->value, *v);
            }
            return true;
        }
        if (plum_as_obj(a)->type == PLUM_OBJ_DEQUE && plum_as_obj(b)->type == PLUM_OBJ_DEQUE) {
            const PlumDeque *x = plum_as_deque(a), *y = plum_as_deque(b);
            if (x->len != y->len) {
                return false;
            }
            for (size_t i = 0; i < x->len; i++) {
                pairs_push(todo, plum_deque_at(x, i), plum_deque_at(y, i));
            }
            return true;
        }
        if (plum_as_obj(a)->type == PLUM_OBJ_HEAP && plum_as_obj(b)->type == PLUM_OBJ_HEAP) {
            /* the same items, in the order they would pop */
            const PlumHeap *x = plum_as_heap(a), *y = plum_as_heap(b);
            if (x->len != y->len) {
                return false;
            }
            if (x->len == 0) {
                return true;
            }
            size_t *ox = plum_alloc_zeroed(x->len, sizeof(size_t));
            size_t *oy = plum_alloc_zeroed(y->len, sizeof(size_t));
            plum_heap_order(x, ox);
            plum_heap_order(y, oy);
            for (size_t i = 0; i < x->len; i++) {
                pairs_push(todo, x->entries[ox[i]].item, y->entries[oy[i]].item);
            }
            plum_free(ox);
            plum_free(oy);
            return true;
        }
        if (plum_as_obj(a)->type == PLUM_OBJ_OBJECT && plum_as_obj(b)->type == PLUM_OBJ_OBJECT) {
            /* kind values: the same case with equal contents; tree objects: identity */
            const PlumObject *x = plum_as_object(a), *y = plum_as_object(b);
            if (x->tree->kind == NULL || x->tree != y->tree) {
                return false;
            }
            for (int i = 0; i < x->tree->field_count; i++) {
                pairs_push(todo, x->fields[i], y->fields[i]);
            }
            return true;
        }
        return false;
    }
    return false;
}

bool plum_values_equal(PlumValue a, PlumValue b) {
    if (!plum_is_object(a) || plum_as_obj(a)->type == PLUM_OBJ_STRING) {
        return equal_here(a, b, NULL); /* nothing inside to compare */
    }
    Pairs todo;
    todo.items = todo.local;
    todo.len = 0;
    todo.cap = sizeof todo.local / sizeof todo.local[0];
    bool same = equal_here(a, b, &todo);
    while (same && todo.len > 0) {
        PlumValue y = todo.items[--todo.len];
        PlumValue x = todo.items[--todo.len];
        same = equal_here(x, y, &todo);
    }
    if (todo.items != todo.local) {
        plum_free(todo.items);
    }
    return same;
}

int plum_compare_values(PlumValue a, PlumValue b) {
    PlumValueType ta = plum_value_type(a), tb = plum_value_type(b);
    if (ta == PLUM_VAL_OBJ && plum_as_obj(a)->type == PLUM_OBJ_TUPLE) {
        /* item by item; the checker allows only numbers, strings and tuples
         * of them, so this nests no deeper than the tuple's type is written */
        const PlumTuple *x = plum_as_tuple(a), *y = plum_as_tuple(b);
        for (uint32_t i = 0; i < x->len && i < y->len; i++) {
            int c = plum_compare_values(x->items[i], y->items[i]);
            if (c != 0) {
                return c < 0 ? -1 : 1;
            }
        }
        return x->len < y->len ? -1 : x->len > y->len;
    }
    if (ta == PLUM_VAL_OBJ && tb == PLUM_VAL_OBJ) {
        PlumString *x = plum_as_string(a), *y = plum_as_string(b);
        size_t n = x->len < y->len ? x->len : y->len;
        int c = memcmp(x->chars, y->chars, n);
        return c != 0 ? c : (x->len < y->len ? -1 : x->len > y->len);
    }
    if (ta == PLUM_VAL_INT && tb == PLUM_VAL_INT) {
        int64_t i = plum_as_int(a), j = plum_as_int(b);
        return i < j ? -1 : i > j;
    }
    double x = ta == PLUM_VAL_INT ? (double)plum_as_int(a) : plum_as_float(a);
    double y = tb == PLUM_VAL_INT ? (double)plum_as_int(b) : plum_as_float(b);
    return x < y ? -1 : x > y;
}

void plum_print_value(FILE *out, PlumValue v) {
    char error[16];
    PlumString *s = plum_value_text(v, NULL, error, sizeof error);
    fwrite(s->chars, 1, s->len, out);
    plum_release(plum_obj(&s->obj));
}
