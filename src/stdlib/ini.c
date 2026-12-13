/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The ini module: INI configuration files, [sections] of key = value
 * lines, as a map of maps.
 *
 * Reading: `;` and `#` start a comment line; a key and its value are
 * separated by the first `=` or `:`, both trimmed; keys before the first
 * section go in the section "". A value is the rest of the line as
 * written: no quotes are taken off and no comment at its end, since INI
 * dialects disagree on both. A later key or section of the same name adds
 * to (or replaces in) the earlier one.
 */
#include "stdlib/native.h"

#include "util/array.h"
#include "vm/table.h"

#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

typedef PLUM_ARRAY(char) Buf;

static bool is_blank(char c) {
    return c == ' ' || c == '\t';
}

/* [*start, *end) without blanks at either end. */
static void trim(const char *s, size_t *start, size_t *end) {
    while (*start < *end && is_blank(s[*start])) {
        (*start)++;
    }
    while (*end > *start && is_blank(s[*end - 1])) {
        (*end)--;
    }
}

/* The section `name` of `doc`, made if it isn't there yet. */
static PlumTable *section(PlumNative *n, PlumTable *doc, const char *name, size_t len) {
    PlumValue key = plum_str_value(name, len);
    PlumValue *found = plum_table_find(doc, key);
    if (found != NULL) {
        plum_release(key);
        return plum_table_unique(found);
    }
    PlumTable *t = plum_native_new_map(n);
    plum_table_put(doc, key, plum_obj(&t->obj));
    return t;
}

static bool i_parse(ARGS) {
    (void)argc;
    const PlumString *text = plum_as_string(args[0]);
    const char *s = text->chars;
    size_t len = text->len, at = 0;
    if (len >= 3 && memcmp(s, "\xEF\xBB\xBF", 3) == 0) {
        at = 3; /* a byte-order mark */
    }
    PlumTable *doc = plum_native_new_map(n);
    Buf current = {0}; /* the section's name */
    bool in_section = false;
    for (unsigned line = 1; at < len; line++) {
        size_t start = at;
        while (at < len && s[at] != '\n' && s[at] != '\r') {
            at++;
        }
        size_t end = at;
        if (at < len && s[at] == '\r') {
            at++;
        }
        if (at < len && s[at] == '\n') {
            at++;
        }
        trim(s, &start, &end);
        if (start == end || s[start] == ';' || s[start] == '#') {
            continue;
        }
        const char *problem = NULL;
        if (s[start] == '[') {
            if (s[end - 1] != ']') {
                problem = "the section's name has no closing ]";
            } else {
                size_t a = start + 1, b = end - 1;
                trim(s, &a, &b);
                if (a == b) {
                    problem = "the section has no name";
                } else {
                    current.len = 0;
                    plum_array_reserve(&current, b - a);
                    memcpy(current.items, s + a, b - a);
                    current.len = b - a;
                    in_section = true;
                    section(n, doc, current.items, current.len);
                    continue;
                }
            }
        } else {
            size_t sep = start;
            while (sep < end && s[sep] != '=' && s[sep] != ':') {
                sep++;
            }
            size_t ka = start, kb = sep, va = sep + 1, vb = end;
            if (sep == end) {
                problem = "expected key = value, or a [section]";
            } else if ((trim(s, &ka, &kb), ka == kb)) {
                problem = "the key is empty";
            } else {
                trim(s, &va, &vb);
                PlumTable *t = in_section ? section(n, doc, current.items, current.len)
                                          : section(n, doc, "", 0);
                plum_table_put(t, plum_str_value(s + ka, kb - ka), plum_str_value(s + va, vb - va));
                continue;
            }
        }
        plum_array_free(&current);
        plum_release(plum_obj(&doc->obj));
        return plum_native_throw(n, PLUM_ERROR_PARSE, "ini.parse: line %u: %s", line, problem);
    }
    plum_array_free(&current);
    *result = plum_obj(&doc->obj);
    return true;
}

static void put(Buf *b, const char *s, size_t len) {
    plum_array_reserve(b, len);
    memcpy(b->items + b->len, s, len);
    b->len += len;
}

static bool has_line_break(const PlumString *s) {
    return memchr(s->chars, '\n', s->len) != NULL || memchr(s->chars, '\r', s->len) != NULL;
}

static bool blank_ends(const PlumString *s) {
    return s->len > 0 && (is_blank(s->chars[0]) || is_blank(s->chars[s->len - 1]));
}

/* Why `name` can't be written as a section's name, or NULL. */
static const char *bad_section(const PlumString *name) {
    if (has_line_break(name)) {
        return "has a line break";
    }
    if (memchr(name->chars, ']', name->len) != NULL) {
        return "has a ]";
    }
    if (blank_ends(name)) {
        return "starts or ends with a space";
    }
    return NULL;
}

/* Why `key` can't be written as a key, or NULL. */
static const char *bad_key(const PlumString *key) {
    if (key->len == 0) {
        return "is empty";
    }
    if (has_line_break(key)) {
        return "has a line break";
    }
    if (memchr(key->chars, '=', key->len) != NULL || memchr(key->chars, ':', key->len) != NULL) {
        return "has a = or :";
    }
    if (key->chars[0] == '[' || key->chars[0] == ';' || key->chars[0] == '#') {
        return "starts with [, ; or #";
    }
    if (blank_ends(key)) {
        return "starts or ends with a space";
    }
    return NULL;
}

static void put_section(Buf *b, const PlumTable *t) {
    for (size_t i = 0; i < t->used; i++) {
        const PlumTableEntry *e = &t->entries[i];
        if (e->removed) {
            continue;
        }
        const PlumString *k = plum_as_string(e->key), *v = plum_as_string(e->value);
        put(b, k->chars, k->len);
        put(b, v->len > 0 ? " = " : " =", v->len > 0 ? 3 : 2);
        put(b, v->chars, v->len);
        put(b, "\n", 1);
    }
}

static bool i_stringify(ARGS) {
    (void)argc;
    const PlumTable *doc = plum_as_table(args[0]);
    /* check everything first, so nothing half-made is thrown away */
    for (size_t i = 0; i < doc->used; i++) {
        const PlumTableEntry *e = &doc->entries[i];
        if (e->removed) {
            continue;
        }
        const PlumString *name = plum_as_string(e->key);
        const char *why = bad_section(name);
        if (why != NULL) {
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "ini.stringify: the section name \"%s\" %s", name->chars, why);
        }
        const PlumTable *t = plum_as_table(e->value);
        for (size_t k = 0; k < t->used; k++) {
            const PlumTableEntry *f = &t->entries[k];
            if (f->removed) {
                continue;
            }
            const PlumString *key = plum_as_string(f->key), *value = plum_as_string(f->value);
            why = bad_key(key);
            if (why != NULL) {
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "ini.stringify: [%s]: the key \"%s\" %s", name->chars,
                                         key->chars, why);
            }
            why = has_line_break(value) ? "has a line break"
                  : blank_ends(value)   ? "starts or ends with a space"
                                        : NULL;
            if (why != NULL) {
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "ini.stringify: [%s]: the value of %s %s", name->chars,
                                         key->chars, why);
            }
        }
    }
    Buf b = {0};
    /* the keys outside any section first, as they must be */
    PlumValue top_key = plum_str_value("", 0);
    const PlumValue *top = plum_table_find(doc, top_key);
    plum_release(top_key);
    if (top != NULL) {
        put_section(&b, plum_as_table(*top));
    }
    for (size_t i = 0; i < doc->used; i++) {
        const PlumTableEntry *e = &doc->entries[i];
        const PlumString *name = e->removed ? NULL : plum_as_string(e->key);
        if (name == NULL || name->len == 0) {
            continue;
        }
        if (b.len > 0) {
            put(&b, "\n", 1);
        }
        put(&b, "[", 1);
        put(&b, name->chars, name->len);
        put(&b, "]\n", 2);
        put_section(&b, plum_as_table(e->value));
    }
    *result = plum_str_value(b.items != NULL ? b.items : "", b.len);
    plum_array_free(&b);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"parse", "(text: str) -> map[str, map[str, str]]", i_parse,
     "INI text as a map of sections, each a map of keys to values; keys before any [section] "
     "are in the section \"\""},
    {"stringify", "(sections: map[str, map[str, str]]) -> str", i_stringify,
     "sections as INI text: the section \"\" first without a header, then each [section]"},
};

const PlumNativeModule plum_module_ini = {
    "ini",     "read and write INI configuration files",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
