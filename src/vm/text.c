/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "vm/text.h"

#include "util/alloc.h"
#include "util/array.h"
#include "util/fmt.h"
#include "vm/collections.h"
#include "vm/table.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef PLUM_ARRAY(char) Buf;

/* Values nested deeper than this print as "...": printing recurses (also
 * through to_str()), and kinds and trees can nest as deep as a program
 * likes. */
#define TEXT_DEPTH 256

static void put(Buf *b, const char *s, size_t n) {
    if (n == 0) {
        return; /* an empty buffer has no items to copy into (memcpy with NULL is undefined) */
    }
    plum_array_reserve(b, n);
    memcpy(b->items + b->len, s, n);
    b->len += n;
}

size_t plum_utf8_length(const char *s, size_t len) {
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if (((unsigned char)s[i] & 0xC0) != 0x80) {
            n++; /* count every byte that starts a character */
        }
    }
    return n;
}

/* Bytes taken by the first `chars` characters of s[0..len). */
static size_t utf8_prefix(const char *s, size_t len, size_t chars) {
    size_t i = 0, seen = 0;
    while (i < len) {
        if (((unsigned char)s[i] & 0xC0) != 0x80) {
            if (seen == chars) {
                break;
            }
            seen++;
        }
        i++;
    }
    return i;
}

typedef PlumFormat Spec;

static bool parse_spec(const char *f, Spec *spec, char *error, size_t error_size) {
    return plum_format_parse(f, spec, error, error_size);
}

/* Digits of |v| in `base`, with a '-' for negatives. */
static void int_base(char *out, int64_t v, int base, bool upper) {
    char digits[72];
    size_t n = 0;
    uint64_t u = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
    const char *set = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do {
        digits[n++] = set[u % (uint64_t)base];
        u /= (uint64_t)base;
    } while (u != 0);
    if (v < 0) {
        *out++ = '-';
    }
    while (n > 0) {
        *out++ = digits[--n];
    }
    *out = '\0';
}

/* A float in printf's `conversion` ('f' or 'e') with `precision` digits,
 * halves rounded away from zero (spec 4.10). */
static void float_text(char *out, size_t size, double f, char conversion, int precision) {
    int decimals = precision;
    if (conversion == 'e' && f != 0.0 && isfinite(f)) {
        /* the decimals of x.xxxe+E count from 10^E */
        char probe[40];
        snprintf(probe, sizeof probe, "%.17e", f);
        const char *e = strchr(probe, 'e');
        decimals = precision - (e != NULL ? atoi(e + 1) : 0);
    }
    f = plum_float_tie_away(f, decimals);
    snprintf(out, size, conversion == 'e' ? "%.*e" : "%.*f", precision, f);
}

/*
 * The number's text with its thousands separators and its zeros
 * (spec 4.10): "-1234.5" under "010,.1" is "-01,234.5".
 */
static void put_digits(Buf *b, const char *text, const Spec *spec, bool decimal) {
    size_t sign = text[0] == '-' ? 1 : 0;
    const char *body = text + sign;
    /* inf and nan have no digits to pad or group */
    if (!(body[0] >= '0' && body[0] <= '9') && !(body[0] >= 'a' && body[0] <= 'f') &&
        !(body[0] >= 'A' && body[0] <= 'F')) {
        put(b, text, strlen(text));
        return;
    }
    size_t whole = decimal ? strspn(body, "0123456789") : strlen(body);
    size_t rest = strlen(body + whole);
    size_t digits = whole;
    if (spec->zero && spec->width > 0) {
        size_t want = (size_t)spec->width;
        for (;;) {
            size_t len = sign + digits + rest + (spec->group ? (digits - 1) / 3 : 0);
            if (len >= want) {
                break;
            }
            digits++;
        }
    }
    put(b, text, sign);
    for (size_t i = 0; i < digits; i++) {
        size_t left = digits - i; /* digits from here to the point */
        if (spec->group && i > 0 && left % 3 == 0) {
            put(b, ",", 1);
        }
        if (i < digits - whole) {
            put(b, "0", 1);
        } else {
            put(b, &body[i - (digits - whole)], 1);
        }
    }
    put(b, body + whole, rest);
}

static bool put_number(Buf *b, PlumValue v, const Spec *spec, char *error, size_t error_size) {
    char tmp[512];
    bool is_int = plum_is_int(v);
    switch (spec->type) {
    case 'x':
    case 'X':
    case 'o':
    case 'b':
        if (!is_int) {
            snprintf(error, error_size, "format '%c' needs an int", spec->type);
            return false;
        }
        int_base(tmp, plum_as_int(v),
                 spec->type == 'b'   ? 2
                 : spec->type == 'o' ? 8
                                     : 16,
                 spec->type == 'X');
        put_digits(b, tmp, spec, false);
        return true;
    case 'd':
        if (!is_int) {
            snprintf(error, error_size, "format 'd' needs an int; use .0 to round a float");
            return false;
        }
        int_base(tmp, plum_as_int(v), 10, false);
        put_digits(b, tmp, spec, true);
        return true;
    default:
        break;
    }
    double f = is_int ? (double)plum_as_int(v) : plum_as_float(v);
    if (spec->type == 'e') {
        float_text(tmp, sizeof tmp, f, 'e', spec->precision >= 0 ? (int)spec->precision : 6);
    } else if (spec->type == 'f' || spec->precision >= 0) {
        float_text(tmp, sizeof tmp, f, 'f', spec->precision >= 0 ? (int)spec->precision : 6);
    } else if (is_int) {
        int_base(tmp, plum_as_int(v), 10, false);
    } else {
        plum_format_float(f, tmp);
    }
    put_digits(b, tmp, spec, true);
    return true;
}

/*
 * An object's own text: its to_str() (trait Show), or with a precision
 * its to_str_precision(precision), if its tree has the method; else NULL.
 * False if the method threw.
 */
static bool object_text(const PlumTextHook *hook, PlumValue v, int precision, int depth,
                        PlumString **text) {
    *text = NULL;
    if (hook == NULL) {
        return true;
    }
    /* what the method prints is nested this deep */
    int saved = hook->depth != NULL ? *hook->depth : 0;
    if (hook->depth != NULL) {
        *hook->depth = depth + 1;
    }
    bool ok = hook->object_text(hook->ctx, v, precision, text);
    if (hook->depth != NULL) {
        *hook->depth = saved;
    }
    return ok;
}

/* The plain text of a value; strings inside collections are quoted. */
static bool put_plain(Buf *b, PlumValue v, bool quote_strings, const PlumTextHook *hook,
                      int depth) {
    char tmp[PLUM_FLOAT_BUF + 160];
    if (depth > TEXT_DEPTH) {
        put(b, "...", 3);
        return true;
    }
    switch (plum_value_type(v)) {
    case PLUM_VAL_NONE:
        put(b, "none", 4);
        return true;
    case PLUM_VAL_BOOL:
        put(b, plum_as_bool(v) ? "good" : "bad", plum_as_bool(v) ? 4 : 3);
        return true;
    case PLUM_VAL_INT:
        snprintf(tmp, sizeof tmp, "%lld", (long long)plum_as_int(v));
        put(b, tmp, strlen(tmp));
        return true;
    case PLUM_VAL_FLOAT:
        plum_format_float(plum_as_float(v), tmp);
        put(b, tmp, strlen(tmp));
        return true;
    case PLUM_VAL_OBJ:
        break;
    }
    switch ((PlumObjType)plum_as_obj(v)->type) {
    case PLUM_OBJ_STRING: {
        PlumString *s = plum_as_string(v);
        if (!quote_strings) {
            put(b, s->chars, s->len);
            return true;
        }
        /* The same escapes as a string literal in source. */
        put(b, "\"", 1);
        for (size_t i = 0; i < s->len; i++) {
            unsigned char c = (unsigned char)s->chars[i];
            const char *esc = c == '\n'   ? "\\n"
                              : c == '\t' ? "\\t"
                              : c == '\r' ? "\\r"
                              : c == '"'  ? "\\\""
                              : c == '\\' ? "\\\\"
                              : c == '{'  ? "\\{"
                              : c == '}'  ? "\\}"
                                          : NULL;
            if (esc != NULL) {
                put(b, esc, strlen(esc));
            } else if (c < 0x20) {
                snprintf(tmp, sizeof tmp, "\\u{%X}", (unsigned)c);
                put(b, tmp, strlen(tmp));
            } else {
                put(b, (const char *)&s->chars[i], 1);
            }
        }
        put(b, "\"", 1);
        return true;
    }
    case PLUM_OBJ_FUNCTION:
    case PLUM_OBJ_CLOSURE: {
        const PlumFunction *fn =
            plum_as_obj(v)->type == PLUM_OBJ_CLOSURE ? plum_as_closure(v)->fn : plum_as_function(v);
        snprintf(tmp, sizeof tmp, "<branch %.150s>", fn->name);
        put(b, tmp, strlen(tmp));
        return true;
    }
    case PLUM_OBJ_CELL:
        return put_plain(b, plum_as_cell(v)->value, quote_strings, hook, depth); /* never seen */
    case PLUM_OBJ_OBJECT: {
        PlumString *text = NULL;
        if (!object_text(hook, v, -1, depth, &text)) {
            return false;
        }
        if (text != NULL) {
            put(b, text->chars, text->len);
            plum_release(plum_obj(&text->obj));
            return true;
        }
        const PlumObject *o = plum_as_object(v);
        if (o->tree->kind != NULL) {
            /* a kind value prints as written: Direction.North, Shape.Circle(1.0) */
            put(b, o->tree->name, strlen(o->tree->name));
            if (o->tree->field_count > 0) {
                put(b, "(", 1);
                for (int i = 0; i < o->tree->field_count; i++) {
                    if (i > 0) {
                        put(b, ", ", 2);
                    }
                    if (!put_plain(b, o->fields[i], true, hook, depth + 1)) {
                        return false;
                    }
                }
                put(b, ")", 1);
            }
            return true;
        }
        snprintf(tmp, sizeof tmp, "<%.150s>", o->tree->name);
        put(b, tmp, strlen(tmp));
        return true;
    }
    case PLUM_OBJ_TASK:
        put(b, "<task>", 6);
        return true;
    case PLUM_OBJ_HANDLE:
        snprintf(tmp, sizeof tmp, "<%s>", plum_as_handle(v)->kind);
        put(b, tmp, strlen(tmp));
        return true;
    case PLUM_OBJ_CHANNEL:
        put(b, "<channel>", 9);
        return true;
    case PLUM_OBJ_JSON_NULL: /* a Json that is JSON's null (#271) */
        put(b, "null", 4);
        return true;
    case PLUM_OBJ_WEAK: /* never seen by programs: reading one gives its object */
        put(b, "<weak>", 6);
        return true;
    case PLUM_OBJ_INT: /* a boxed int: plum_value_type says PLUM_VAL_INT, above */
        snprintf(tmp, sizeof tmp, "%lld", (long long)plum_as_int(v));
        put(b, tmp, strlen(tmp));
        return true;
    case PLUM_OBJ_TREE_INFO:
        snprintf(tmp, sizeof tmp, "<tree %.150s>", plum_as_tree_info(v)->name);
        put(b, tmp, strlen(tmp));
        return true;
    case PLUM_OBJ_LIST: {
        PlumList *list = plum_as_list(v);
        put(b, "[", 1);
        for (size_t i = 0; i < list->len; i++) {
            if (i > 0) {
                put(b, ", ", 2);
            }
            if (!put_plain(b, list->items[i], true, hook, depth + 1)) {
                return false;
            }
        }
        put(b, "]", 1);
        return true;
    }
    case PLUM_OBJ_TUPLE: {
        const PlumTuple *t = plum_as_tuple(v);
        put(b, "(", 1);
        for (uint32_t i = 0; i < t->len; i++) {
            if (i > 0) {
                put(b, ", ", 2);
            }
            if (!put_plain(b, t->items[i], true, hook, depth + 1)) {
                return false;
            }
        }
        put(b, ")", 1);
        return true;
    }
    case PLUM_OBJ_DEQUE: {
        /* deque([1, 2]), front to back */
        const PlumDeque *d = plum_as_deque(v);
        put(b, "deque([", 7);
        for (size_t i = 0; i < d->len; i++) {
            if (i > 0) {
                put(b, ", ", 2);
            }
            if (!put_plain(b, plum_deque_at(d, i), true, hook, depth + 1)) {
                return false;
            }
        }
        put(b, "])", 2);
        return true;
    }
    case PLUM_OBJ_HEAP: {
        /* heap([1, 2]), in the order the items would pop */
        const PlumHeap *h = plum_as_heap(v);
        size_t *order = plum_alloc_zeroed(h->len > 0 ? h->len : 1, sizeof(size_t));
        plum_heap_order(h, order);
        bool ok = true;
        put(b, "heap([", 6);
        for (size_t i = 0; ok && i < h->len; i++) {
            if (i > 0) {
                put(b, ", ", 2);
            }
            ok = put_plain(b, h->entries[order[i]].item, true, hook, depth + 1);
        }
        plum_free(order);
        put(b, "])", 2);
        return ok;
    }
    case PLUM_OBJ_MAP: {
        /* {"a": 1} and {:} for maps, set([1, 2]) for sets, counter({"a": 2})
         * for counters, in insertion order */
        PlumTable *t = plum_as_table(v);
        if (t->is_counter) {
            put(b, "counter(", 8);
        }
        if (!t->is_set && t->count == 0) {
            put(b, t->is_counter ? "{:})" : "{:}", t->is_counter ? 4 : 3);
            return true;
        }
        put(b, t->is_set ? "set([" : "{", t->is_set ? 5 : 1);
        int64_t pos = 0;
        bool first = true;
        const PlumTableEntry *e;
        while ((e = plum_table_next(t, &pos)) != NULL) {
            if (!first) {
                put(b, ", ", 2);
            }
            first = false;
            if (!put_plain(b, e->key, true, hook, depth + 1)) {
                return false;
            }
            if (!t->is_set) {
                put(b, ": ", 2);
                if (!put_plain(b, e->value, true, hook, depth + 1)) {
                    return false;
                }
            }
        }
        put(b, t->is_set ? "])" : t->is_counter ? "})" : "}", t->is_set || t->is_counter ? 2 : 1);
        return true;
    }
    }
    return true;
}

PlumString *plum_value_text(PlumValue v, const char *format, char *error, size_t error_size) {
    return plum_value_text_with(v, format, NULL, error, error_size);
}

PlumString *plum_value_text_with(PlumValue v, const char *format, const PlumTextHook *hook,
                                 char *error, size_t error_size) {
    Spec spec;
    if (format != NULL && format[0] == '\0') {
        format = NULL;
    }
    if (!parse_spec(format, &spec, error, error_size)) {
        return NULL;
    }
    Buf b = {0};
    bool number = plum_is_int(v) || plum_is_float(v);

    if (number) {
        if (!put_number(&b, v, &spec, error, error_size)) {
            plum_array_free(&b);
            return NULL;
        }
    } else {
        if (spec.type != 0 || spec.zero || spec.group) {
            snprintf(error, error_size, "format '%c' needs a number",
                     spec.type != 0 ? spec.type
                     : spec.zero    ? '0'
                                    : ',');
            return NULL;
        }
        PlumString *own = NULL;
        if (plum_is_obj(v, PLUM_OBJ_STRING) && spec.precision >= 0) {
            PlumString *s = plum_as_string(v);
            put(&b, s->chars, utf8_prefix(s->chars, s->len, (size_t)spec.precision));
        } else if (plum_is_obj(v, PLUM_OBJ_OBJECT) && spec.precision >= 0 &&
                   !object_text(hook, v, (int)spec.precision,
                                hook != NULL && hook->depth != NULL ? *hook->depth : 0, &own)) {
            plum_array_free(&b);
            if (error_size > 0) {
                error[0] = '\0'; /* to_str_precision() threw */
            }
            return NULL;
        } else if (own != NULL) {
            /* "{x:.2}": the object's to_str_precision(2) */
            put(&b, own->chars, own->len);
            plum_release(plum_obj(&own->obj));
        } else if (!put_plain(&b, v, false, hook,
                              hook != NULL && hook->depth != NULL ? *hook->depth : 0)) {
            plum_array_free(&b);
            if (error_size > 0) {
                error[0] = '\0'; /* to_str() threw */
            }
            return NULL;
        }
    }

    /* Pad to the width with the fill character. */
    size_t chars = plum_utf8_length(b.items ? b.items : "", b.len);
    size_t width = spec.width > 0 ? (size_t)spec.width : 0;
    if (chars >= width) {
        PlumString *s = plum_string_new(b.items ? b.items : "", b.len);
        plum_array_free(&b);
        return s;
    }
    size_t pad = width - chars;
    char align = spec.align != 0 ? spec.align : number ? '>' : '<';
    size_t left = align == '>' ? pad : align == '^' ? pad / 2 : 0;
    size_t right = pad - left;
    size_t fill_len = strlen(spec.fill);
    Buf out = {0};
    for (size_t i = 0; i < left; i++) {
        put(&out, spec.fill, fill_len);
    }
    put(&out, b.items, b.len);
    for (size_t i = 0; i < right; i++) {
        put(&out, spec.fill, fill_len);
    }
    PlumString *s = plum_string_new(out.items, out.len);
    plum_array_free(&b);
    plum_array_free(&out);
    return s;
}
