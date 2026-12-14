/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The yaml module: a safe subset of YAML 1.2 read into Json values, and
 * Json values written as YAML.
 *
 * Read: block and flow collections, plain, quoted and block scalars,
 * comments, several documents, anchors and aliases (repeating at most
 * MAX_ALIAS_NODES values, so a "billion laughs" document is an error),
 * merge keys (<<) and the standard tags (!!str, !!int, ...). Scalars
 * resolve by the YAML 1.2 core schema. Other tags are errors: nothing in a
 * document makes anything but maps, lists, str, int, float, bool and none.
 * Mappings are maps with str keys; a key is the text it is written as.
 *
 * Written: block style, two spaces of indentation; strings plain when they
 * read back as the same string, as a literal block when they have several
 * lines, and else double-quoted.
 */
#include "stdlib/native.h"

#include "orchard/toml.h" /* plum_utf8_valid */
#include "util/alloc.h"
#include "util/array.h"
#include "util/fmt.h"
#include "vm/table.h"

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

/* How deep collections may nest, reading and writing. */
#define MAX_DEPTH 512
/* How many values, and bytes of text, aliases may repeat in one call of
 * parse: a document can't grow past this by repeating itself. */
#define MAX_ALIAS_NODES 1000000
#define MAX_ALIAS_BYTES (16 * 1024 * 1024)

typedef PLUM_ARRAY(char) Buf;

static void put(Buf *b, const char *s, size_t len) {
    if (len == 0) {
        return;
    }
    plum_array_reserve(b, len);
    memcpy(b->items + b->len, s, len);
    b->len += len;
}

static void put_str(Buf *b, const char *s) {
    put(b, s, strlen(s));
}

static void put_n(Buf *b, char c, size_t count) {
    for (size_t i = 0; i < count; i++) {
        plum_array_push(b, c);
    }
}

static PlumValue buf_value(const Buf *b) {
    return plum_str_value(b->items != NULL ? b->items : "", b->len);
}

/* ------------------------------------------------------------------ */
/* Reading                                                             */
/* ------------------------------------------------------------------ */

typedef struct Anchor {
    const char *name;
    size_t len;
    PlumValue value;
    size_t size;  /* the values it stands for, counting what its own aliases repeat */
    size_t bytes; /* and the bytes of their text */
} Anchor;

typedef struct Parser {
    PlumNative *n;
    const char *who;
    const char *s; /* the text, with line breaks made \n, and a 0 at the end */
    size_t len;
    size_t at;
    int depth;
    size_t nodes;       /* values made so far, counting what aliases repeat */
    size_t bytes;       /* the bytes of their text (strings and keys) */
    size_t alias_nodes; /* what aliases repeat */
    size_t alias_bytes;
    PLUM_ARRAY(Anchor) anchors;
} Parser;

/* The tags parse knows. */
enum {
    TAG_NONE,
    TAG_BANG, /* "!": a plain scalar that is a str */
    TAG_STR,
    TAG_INT,
    TAG_FLOAT,
    TAG_BOOL,
    TAG_NULL,
    TAG_SEQ,
    TAG_MAP,
};

/* A node's anchor and tag, as written before it. */
typedef struct Props {
    const char *anchor;
    size_t anchor_len;
    int tag;
    size_t at; /* where they start */
    bool any;
} Props;

/* Where a block node starts. */
enum {
    CTX_DOC,    /* at the start of a document, on a line of its own */
    CTX_LINE,   /* after "key:" or "---": a collection must start on the next line */
    CTX_SEQ,    /* after "- " or "? ": a collection may start on the same line */
    CTX_MAPVAL, /* after "key:", where "- " at the key's own column is a list */
};

PLUM_PRINTF(3, 4)
static bool fail_at(Parser *p, size_t pos, const char *fmt, ...) {
    char msg[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    size_t line = 1, col = 1;
    for (size_t i = 0; i < pos && i < p->len; i++) {
        if (p->s[i] == '\n') {
            line++;
            col = 1;
        } else if (((unsigned char)p->s[i] & 0xC0) != 0x80) {
            col++;
        }
    }
    return plum_native_throw(p->n, PLUM_ERROR_PARSE, "%s: line %zu, column %zu: %s", p->who, line,
                             col, msg);
}

static char cur(const Parser *p) {
    return p->s[p->at];
}

static char peek(const Parser *p, size_t ahead) {
    return p->at + ahead <= p->len ? p->s[p->at + ahead] : '\0';
}

static bool is_blank(char c) {
    return c == ' ' || c == '\t';
}

/* A blank, the end of a line or the end of the text. */
static bool is_wsz(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\0';
}

static bool is_flow_indicator(char c) {
    return c == ',' || c == '[' || c == ']' || c == '{' || c == '}';
}

static size_t line_start(const Parser *p, size_t pos) {
    while (pos > 0 && p->s[pos - 1] != '\n') {
        pos--;
    }
    return pos;
}

static int col_of(const Parser *p, size_t pos) {
    size_t c = pos - line_start(p, pos);
    return c > (size_t)INT32_MAX ? INT32_MAX : (int)c;
}

static bool at_end(const Parser *p) {
    return p->at >= p->len;
}

/* "---" or "..." at the start of a line, then a blank or the end. */
static bool doc_marker_at(const Parser *p, size_t pos) {
    return (pos == 0 || p->s[pos - 1] == '\n') && p->len - pos >= 3 &&
           (memcmp(p->s + pos, "---", 3) == 0 || memcmp(p->s + pos, "...", 3) == 0) &&
           is_wsz(p->s[pos + 3]);
}

static void skip_space(Parser *p) {
    while (is_blank(cur(p))) {
        p->at++;
    }
}

/* Blanks, comments and line breaks; true if a line break was crossed. */
static bool skip_blank(Parser *p) {
    bool crossed = false;
    for (;;) {
        skip_space(p);
        if (cur(p) == '#' && (p->at == 0 || is_wsz(p->s[p->at - 1]))) {
            while (!at_end(p) && cur(p) != '\n') {
                p->at++;
            }
        }
        if (cur(p) == '\n') {
            p->at++;
            crossed = true;
            continue;
        }
        return crossed;
    }
}

/* The spaces that start the line of `pos`. */
static int lead_spaces(const Parser *p, size_t pos) {
    size_t i = line_start(p, pos), start = i;
    while (i < pos && p->s[i] == ' ') {
        i++;
    }
    return (int)(i - start > (size_t)INT32_MAX ? INT32_MAX : i - start);
}

/* A block line's indentation is spaces: a tab where at least `need`
 * spaces should be is an error. */
static bool check_indent(Parser *p, int need) {
    size_t start = line_start(p, p->at);
    if (memchr(p->s + start, '\t', p->at - start) != NULL && lead_spaces(p, p->at) < need) {
        return fail_at(p, start + (size_t)lead_spaces(p, p->at),
                       "a tab can't indent YAML; use spaces");
    }
    return true;
}

/* After a value: blanks and a comment to the end of the line. */
static bool end_line(Parser *p) {
    size_t before = p->at;
    skip_space(p);
    if (cur(p) == '#') {
        if (p->at == before && p->at > 0 && !is_wsz(p->s[p->at - 1])) {
            return fail_at(p, p->at, "a comment needs a blank before its '#'");
        }
        while (!at_end(p) && cur(p) != '\n') {
            p->at++;
        }
    }
    if (cur(p) == '\n' || at_end(p)) {
        return true;
    }
    if (cur(p) == ':') {
        return fail_at(p, p->at,
                       "a mapping can't start here: a key and its value can't follow another value "
                       "on the same line");
    }
    return fail_at(p, p->at, "unexpected '%c' after the value", cur(p));
}

/* ---- scalars ------------------------------------------------------ */

static bool all_digits(const char *s, size_t len, int base) {
    if (len == 0) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        bool ok = base == 8    ? (c >= '0' && c <= '7')
                  : base == 10 ? (c >= '0' && c <= '9')
                               : ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                                  (c >= 'A' && c <= 'F'));
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool word_is(const char *s, size_t len, const char *a, const char *b, const char *c) {
    size_t n = strlen(a);
    return len == n && (memcmp(s, a, n) == 0 || memcmp(s, b, n) == 0 || memcmp(s, c, n) == 0);
}

static bool is_null_text(const char *s, size_t len) {
    return len == 0 || (len == 1 && s[0] == '~') || word_is(s, len, "null", "Null", "NULL");
}

static int bool_text(const char *s, size_t len) {
    return word_is(s, len, "true", "True", "TRUE")      ? 1
           : word_is(s, len, "false", "False", "FALSE") ? 0
                                                        : -1;
}

/* [-+]? ( \. [0-9]+ | [0-9]+ ( \. [0-9]* )? ) ( [eE] [-+]? [0-9]+ )? */
static bool is_float_text(const char *s, size_t len) {
    size_t i = 0;
    if (i < len && (s[i] == '-' || s[i] == '+')) {
        i++;
    }
    size_t whole = i;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        i++;
    }
    bool digits = i > whole;
    if (i < len && s[i] == '.') {
        i++;
        size_t frac = i;
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            i++;
        }
        digits = digits || i > frac;
    }
    if (!digits) {
        return false;
    }
    if (i < len && (s[i] == 'e' || s[i] == 'E')) {
        i++;
        if (i < len && (s[i] == '-' || s[i] == '+')) {
            i++;
        }
        size_t exp = i;
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            i++;
        }
        if (i == exp) {
            return false;
        }
    }
    return i == len;
}

/* .inf, -.inf, .nan and the like; 0 if `s` is none of them. */
static int special_float(const char *s, size_t len, double *out) {
    size_t i = len > 0 && (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (word_is(s + i, len - i, ".inf", ".Inf", ".INF")) {
        *out = s[0] == '-' ? -HUGE_VAL : HUGE_VAL;
        return 1;
    }
    if (i == 0 && word_is(s, len, ".nan", ".NaN", ".NAN")) {
        *out = NAN;
        return 1;
    }
    return 0;
}

/* The text as a number of the core schema: 1 for an int, 2 for a float,
 * 0 for neither, -1 for an int too large for 64 bits. */
static int number_text(const char *s, size_t len, int64_t *i, double *f) {
    if (special_float(s, len, f)) {
        return 2;
    }
    char small[64];
    if (len == 0 || len >= sizeof small) {
        if (len >= sizeof small && is_float_text(s, len)) {
            char *text = plum_alloc(len + 1);
            memcpy(text, s, len);
            text[len] = '\0';
            *f = strtod(text, NULL);
            plum_free(text);
            return 2;
        }
        return 0;
    }
    memcpy(small, s, len);
    small[len] = '\0';
    int base = 10;
    const char *digits = small;
    if (len > 2 && small[0] == '0' && (small[1] == 'x' || small[1] == 'o')) {
        base = small[1] == 'x' ? 16 : 8;
        digits = small + 2;
    } else if (small[0] == '-' || small[0] == '+') {
        digits = small + 1;
    }
    if (all_digits(digits, strlen(digits), base)) {
        errno = 0;
        if (base == 10) {
            long long v = strtoll(small, NULL, 10);
            if (errno == 0) {
                *i = (int64_t)v;
                return 1;
            }
            *f = strtod(small, NULL); /* too large for an int: a float, as json.parse does */
            return 2;
        }
        unsigned long long v = strtoull(digits, NULL, base);
        if (errno != 0 || v > (unsigned long long)INT64_MAX) {
            return -1;
        }
        *i = (int64_t)v;
        return 1;
    }
    if (is_float_text(small, len)) {
        *f = strtod(small, NULL);
        return 2;
    }
    return 0;
}

/* A scalar's value: its text resolved by the core schema when it is plain,
 * or as its tag says. */
static bool resolve(Parser *p, const Buf *text, bool plain, int tag, size_t at, PlumValue *out) {
    const char *s = text->items != NULL ? text->items : "";
    size_t len = text->len;
    int64_t i = 0;
    double f = 0;
    if (tag == TAG_SEQ || tag == TAG_MAP) {
        return fail_at(p, at, "a scalar can't have the tag %s", tag == TAG_SEQ ? "!!seq" : "!!map");
    }
    if (tag == TAG_STR || tag == TAG_BANG || (tag == TAG_NONE && !plain)) {
        *out = buf_value(text);
        p->nodes++;
        p->bytes += len;
        return true;
    }
    if (tag == TAG_NONE || tag == TAG_NULL) {
        if (is_null_text(s, len)) {
            *out = plum_none();
            p->nodes++;
            return true;
        }
        if (tag == TAG_NULL) {
            return fail_at(p, at, "'%.*s' isn't a !!null: that is null, ~ or nothing",
                           (int)(len > 40 ? 40 : len), s);
        }
    }
    if (tag == TAG_NONE || tag == TAG_BOOL) {
        int b = bool_text(s, len);
        if (b >= 0) {
            *out = plum_bool(b == 1);
            p->nodes++;
            return true;
        }
        if (tag == TAG_BOOL) {
            return fail_at(p, at, "'%.*s' isn't a !!bool: that is true or false",
                           (int)(len > 40 ? 40 : len), s);
        }
    }
    int kind = number_text(s, len, &i, &f);
    if (kind == -1 && (tag == TAG_NONE || tag == TAG_INT)) {
        return fail_at(p, at, "the integer %.*s is too large for 64 bits",
                       (int)(len > 40 ? 40 : len), s);
    }
    if (tag == TAG_INT && kind != 1) {
        return fail_at(p, at, "'%.*s' isn't a !!int", (int)(len > 40 ? 40 : len), s);
    }
    if (tag == TAG_FLOAT) {
        if (kind == 1) {
            f = (double)i;
            kind = 2;
        } else if (kind != 2) {
            return fail_at(p, at, "'%.*s' isn't a !!float", (int)(len > 40 ? 40 : len), s);
        }
    }
    p->nodes++;
    p->bytes += kind == 0 ? len : 0;
    *out = kind == 1 ? plum_int(i) : kind == 2 ? plum_float(f) : buf_value(text);
    return true;
}

static void put_utf8(Buf *b, uint32_t cp) {
    char out[4];
    size_t k;
    if (cp < 0x80) {
        out[0] = (char)cp;
        k = 1;
    } else if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        k = 2;
    } else if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        k = 3;
    } else {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        k = 4;
    }
    put(b, out, k);
}

/* Inside a quoted scalar, at a line break: fold it (one break is a space,
 * each further one a \n) and skip the next line's leading blanks. */
static bool fold_quoted(Parser *p, Buf *b, size_t open, int indent) {
    size_t breaks = 0;
    while (cur(p) == '\n') {
        p->at++;
        breaks++;
        skip_space(p);
    }
    if (doc_marker_at(p, p->at) || at_end(p)) {
        return fail_at(p, open, "this quoted scalar has no closing quote");
    }
    if (lead_spaces(p, p->at) <= indent) {
        return fail_at(p, p->at,
                       "a quoted scalar's later lines must be indented more than its parent");
    }
    if (breaks == 1) {
        plum_array_push(b, ' ');
    } else {
        put_n(b, '\n', breaks - 1);
    }
    return true;
}

static int hex_digit(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

static bool double_quoted(Parser *p, Buf *b, int indent) {
    size_t open = p->at++;
    for (;;) {
        char c = cur(p);
        if (at_end(p)) {
            return fail_at(p, open, "this quoted scalar has no closing quote");
        }
        if (c == '"') {
            p->at++;
            return true;
        }
        if (is_blank(c)) {
            size_t j = p->at;
            while (is_blank(p->s[j])) {
                j++;
            }
            if (p->s[j] != '\n') {
                put(b, p->s + p->at, j - p->at);
            }
            p->at = j;
            continue;
        }
        if (c == '\n') {
            if (!fold_quoted(p, b, open, indent)) {
                return false;
            }
            continue;
        }
        if (c != '\\') {
            plum_array_push(b, c);
            p->at++;
            continue;
        }
        size_t esc = p->at++;
        char e = cur(p);
        p->at++;
        int digits = 0;
        switch (e) {
        case '0':
            plum_array_push(b, '\0');
            break;
        case 'a':
            plum_array_push(b, '\a');
            break;
        case 'b':
            plum_array_push(b, '\b');
            break;
        case 't':
        case '\t':
            plum_array_push(b, '\t');
            break;
        case 'n':
            plum_array_push(b, '\n');
            break;
        case 'v':
            plum_array_push(b, '\v');
            break;
        case 'f':
            plum_array_push(b, '\f');
            break;
        case 'r':
            plum_array_push(b, '\r');
            break;
        case 'e':
            plum_array_push(b, '\x1B');
            break;
        case ' ':
        case '"':
        case '/':
        case '\\':
            plum_array_push(b, e);
            break;
        case 'N':
            put_utf8(b, 0x85);
            break;
        case '_':
            put_utf8(b, 0xA0);
            break;
        case 'L':
            put_utf8(b, 0x2028);
            break;
        case 'P':
            put_utf8(b, 0x2029);
            break;
        case 'x':
            digits = 2;
            break;
        case 'u':
            digits = 4;
            break;
        case 'U':
            digits = 8;
            break;
        case '\n':
            /* an escaped line break: the lines join, without a space */
            skip_space(p);
            while (cur(p) == '\n') {
                plum_array_push(b, '\n');
                p->at++;
                skip_space(p);
            }
            break;
        default:
            return fail_at(p, esc, "'\\%c' isn't an escape YAML has", e != '\0' ? e : '0');
        }
        if (digits > 0) {
            uint32_t cp = 0;
            for (int k = 0; k < digits; k++) {
                int d = hex_digit(cur(p));
                if (d < 0) {
                    return fail_at(p, esc, "'\\%c' needs %d hex digits", e, digits);
                }
                cp = cp * 16 + (uint32_t)d;
                p->at++;
            }
            if ((cp >= 0xD800 && cp < 0xE000) || cp > 0x10FFFF) {
                return fail_at(p, esc, "U+%04X isn't a character UTF-8 can hold", (unsigned)cp);
            }
            put_utf8(b, cp);
        }
    }
}

static bool single_quoted(Parser *p, Buf *b, int indent) {
    size_t open = p->at++;
    for (;;) {
        char c = cur(p);
        if (at_end(p)) {
            return fail_at(p, open, "this quoted scalar has no closing quote");
        }
        if (c == '\'') {
            if (peek(p, 1) == '\'') {
                plum_array_push(b, '\'');
                p->at += 2;
                continue;
            }
            p->at++;
            return true;
        }
        if (is_blank(c)) {
            size_t j = p->at;
            while (is_blank(p->s[j])) {
                j++;
            }
            if (p->s[j] != '\n') {
                put(b, p->s + p->at, j - p->at);
            }
            p->at = j;
            continue;
        }
        if (c == '\n') {
            if (!fold_quoted(p, b, open, indent)) {
                return false;
            }
            continue;
        }
        plum_array_push(b, c);
        p->at++;
    }
}

/* Can a plain scalar start here? */
static bool plain_starts(const Parser *p, size_t pos, bool flow) {
    char c = p->s[pos], next = pos < p->len ? p->s[pos + 1] : '\0';
    if (c == '-' || c == '?' || c == ':') {
        return !is_wsz(next) && !(flow && is_flow_indicator(next));
    }
    return c != '\0' && c != '\n' && !is_blank(c) && strchr(",[]{}#&*!|>'\"%@`", c) == NULL;
}

/* One line of a plain scalar, without the blanks at its end. */
static void plain_line(Parser *p, bool flow, Buf *b) {
    size_t start = p->at, end = p->at;
    for (;;) {
        char c = cur(p);
        if (c == '\0' || c == '\n') {
            break;
        }
        if (c == ':') {
            char next = peek(p, 1);
            if (is_wsz(next) || (flow && is_flow_indicator(next))) {
                break;
            }
        }
        if (c == '#' && p->at > start && is_blank(p->s[p->at - 1])) {
            break;
        }
        if (flow && is_flow_indicator(c)) {
            break;
        }
        p->at++;
        if (!is_blank(c)) {
            end = p->at;
        }
    }
    put(b, p->s + start, end - start);
    p->at = end;
}

/* A plain scalar: its first line, then the lines that continue it (more
 * indented than `indent` in a block), folded. */
static void plain_scalar(Parser *p, bool flow, int indent, Buf *b) {
    plain_line(p, flow, b);
    for (;;) {
        size_t save = p->at;
        skip_space(p);
        if (cur(p) != '\n') {
            p->at = save;
            return;
        }
        size_t breaks = 0;
        while (cur(p) == '\n') {
            p->at++;
            breaks++;
            skip_space(p);
        }
        char c = cur(p), next = peek(p, 1);
        bool stop = at_end(p) || doc_marker_at(p, line_start(p, p->at)) ||
                    lead_spaces(p, p->at) <= indent || c == '#' ||
                    (c == ':' && (is_wsz(next) || (flow && is_flow_indicator(next)))) ||
                    (flow && is_flow_indicator(c));
        if (stop) {
            p->at = save;
            return;
        }
        if (breaks == 1) {
            plum_array_push(b, ' ');
        } else {
            put_n(b, '\n', breaks - 1);
        }
        plain_line(p, flow, b);
    }
}

/* ---- anchors, aliases and tags ------------------------------------ */

static void free_anchors(Parser *p) {
    for (size_t i = 0; i < p->anchors.len; i++) {
        plum_release(p->anchors.items[i].value);
    }
    p->anchors.len = 0;
}

static bool name_char(char c) {
    return !is_wsz(c) && !is_flow_indicator(c);
}

static bool tag_kind(Parser *p, const char *t, size_t len, size_t at, int *out) {
    static const struct {
        const char *name;
        int tag;
    } known[] = {{"str", TAG_STR},   {"int", TAG_INT}, {"float", TAG_FLOAT}, {"bool", TAG_BOOL},
                 {"null", TAG_NULL}, {"seq", TAG_SEQ}, {"map", TAG_MAP}};
    const char *name = NULL;
    size_t name_len = 0;
    static const char verbatim[] = "!<tag:yaml.org,2002:";
    if (len == 1) {
        *out = TAG_BANG;
        return true;
    }
    if (len > 2 && t[1] == '!') {
        name = t + 2;
        name_len = len - 2;
    } else if (len > sizeof verbatim && memcmp(t, verbatim, sizeof verbatim - 1) == 0 &&
               t[len - 1] == '>') {
        name = t + sizeof verbatim - 1;
        name_len = len - sizeof verbatim;
    }
    for (size_t i = 0; name != NULL && i < sizeof known / sizeof known[0]; i++) {
        if (strlen(known[i].name) == name_len && memcmp(known[i].name, name, name_len) == 0) {
            *out = known[i].tag;
            return true;
        }
    }
    return fail_at(p, at,
                   "the tag '%.*s' isn't supported: yaml reads only !!str, !!int, !!float, "
                   "!!bool, !!null, !!seq and !!map",
                   (int)(len > 60 ? 60 : len), t);
}

/* Anchors and tags before a node, in either order. */
static bool parse_props(Parser *p, Props *pr) {
    pr->at = p->at;
    for (;;) {
        char c = cur(p);
        if (c == '&' && pr->anchor == NULL) {
            size_t start = ++p->at;
            while (name_char(cur(p))) {
                p->at++;
            }
            if (p->at == start) {
                return fail_at(p, start - 1, "an anchor needs a name after '&'");
            }
            pr->anchor = p->s + start;
            pr->anchor_len = p->at - start;
        } else if (c == '!' && pr->tag == TAG_NONE) {
            size_t start = p->at;
            if (peek(p, 1) == '<') {
                while (!at_end(p) && cur(p) != '>' && cur(p) != '\n') {
                    p->at++;
                }
                if (cur(p) == '>') {
                    p->at++;
                }
            } else {
                while (name_char(cur(p))) {
                    p->at++;
                }
            }
            if (!tag_kind(p, p->s + start, p->at - start, start, &pr->tag)) {
                return false;
            }
        } else if (c == '&' || c == '!') {
            return fail_at(p, p->at, "a node can have one anchor and one tag");
        } else {
            return true;
        }
        pr->any = true;
        if (!is_wsz(cur(p)) && !is_flow_indicator(cur(p))) {
            return fail_at(p, p->at, "expected a blank after the anchor or tag");
        }
        skip_space(p);
    }
}

/* A node is made: check its tag, and keep it under its anchor. */
static bool finish(Parser *p, const Props *pr, bool is_seq, size_t before, size_t before_bytes,
                   PlumValue *v) {
    if ((pr->tag == TAG_SEQ && !is_seq) || (pr->tag == TAG_MAP && is_seq) ||
        (pr->tag != TAG_NONE && pr->tag != TAG_BANG && pr->tag != TAG_SEQ && pr->tag != TAG_MAP)) {
        plum_release(*v);
        return fail_at(p, pr->at, "this %s doesn't fit its tag", is_seq ? "sequence" : "mapping");
    }
    p->nodes++;
    if (pr->anchor != NULL) {
        Anchor a = {pr->anchor, pr->anchor_len, plum_retain(*v), p->nodes - before,
                    p->bytes - before_bytes};
        plum_array_push(&p->anchors, a);
    }
    return true;
}

/* A scalar from its text, with its props. */
static bool make_scalar(Parser *p, const Props *pr, Buf *text, bool plain, size_t at,
                        PlumValue *out) {
    size_t before = p->nodes, before_bytes = p->bytes;
    bool ok = resolve(p, text, plain, pr->tag, at, out);
    plum_array_free(text);
    if (ok && pr->anchor != NULL) {
        Anchor a = {pr->anchor, pr->anchor_len, plum_retain(*out), p->nodes - before,
                    p->bytes - before_bytes};
        plum_array_push(&p->anchors, a);
    }
    return ok;
}

static bool alias(Parser *p, const Props *pr, PlumValue *out) {
    size_t at = p->at;
    if (pr->any) {
        return fail_at(p, pr->at, "an alias can't have an anchor or a tag");
    }
    size_t start = ++p->at;
    while (name_char(cur(p))) {
        p->at++;
    }
    size_t len = p->at - start;
    if (len == 0) {
        return fail_at(p, at, "an alias needs a name after '*'");
    }
    for (size_t i = p->anchors.len; i-- > 0;) {
        const Anchor *a = &p->anchors.items[i];
        if (a->len == len && memcmp(a->name, p->s + start, len) == 0) {
            if (a->size > MAX_ALIAS_NODES - p->alias_nodes ||
                a->bytes > MAX_ALIAS_BYTES - p->alias_bytes) {
                return fail_at(p, at,
                               "aliases repeat more than %d values or %d MB of text; a document "
                               "that grows like this (a \"billion laughs\") isn't read",
                               MAX_ALIAS_NODES, MAX_ALIAS_BYTES / (1024 * 1024));
            }
            p->alias_nodes += a->size;
            p->alias_bytes += a->bytes;
            p->nodes += a->size;
            p->bytes += a->bytes;
            *out = plum_retain(a->value);
            return true;
        }
    }
    return fail_at(p, at, "there is no anchor '&%.*s' before this alias",
                   (int)(len > 60 ? 60 : len), p->s + start);
}

/* ---- mappings ----------------------------------------------------- */

/* A key is text: a str, or the text of another scalar. */
static bool key_text(Parser *p, PlumValue k, size_t at, PlumValue *out) {
    char tmp[PLUM_FLOAT_BUF + 8];
    switch (plum_value_type(k)) {
    case PLUM_VAL_NONE:
        return fail_at(p, at, "a key can't be null: a map's keys are str");
    case PLUM_VAL_BOOL:
        *out = plum_str_value(plum_as_bool(k) ? "true" : "false", plum_as_bool(k) ? 4 : 5);
        return true;
    case PLUM_VAL_INT:
        snprintf(tmp, sizeof tmp, "%lld", (long long)plum_as_int(k));
        *out = plum_str_value(tmp, strlen(tmp));
        return true;
    case PLUM_VAL_FLOAT: {
        double f = plum_as_float(k);
        const char *t = isnan(f)   ? ".nan"
                        : isinf(f) ? (f < 0 ? "-.inf" : ".inf")
                                   : plum_format_float(f, tmp);
        *out = plum_str_value(t, strlen(t));
        return true;
    }
    case PLUM_VAL_OBJ:
        break;
    }
    if (plum_is_obj(k, PLUM_OBJ_STRING)) {
        *out = plum_retain(k);
        return true;
    }
    return fail_at(p, at, "a key must be a scalar: mappings are read as maps with str keys");
}

typedef struct Mapping {
    PlumTable *map;
    PlumValue value;
    PlumTable *merged; /* keys that came from a merge (<<), which the mapping's own may replace */
    PlumValue merged_value;
} Mapping;

static void mapping_init(Parser *p, Mapping *m) {
    m->map = plum_native_new_map(p->n);
    m->value = plum_obj(&m->map->obj);
    m->merged = NULL;
    m->merged_value = plum_none();
}

static void mapping_done(Mapping *m) {
    plum_release(m->merged_value);
    m->merged = NULL;
    m->merged_value = plum_none();
}

static bool is_map(PlumValue v) {
    return plum_is_obj(v, PLUM_OBJ_MAP) && !plum_as_table(v)->is_set;
}

static void merge_from(Parser *p, Mapping *m, const PlumTable *from) {
    int64_t pos = 0;
    const PlumTableEntry *e;
    while ((e = plum_table_next(from, &pos)) != NULL) {
        if (plum_table_find(m->map, e->key) != NULL) {
            continue;
        }
        if (m->merged == NULL) {
            m->merged = plum_native_new_map(p->n);
            m->merged_value = plum_obj(&m->merged->obj);
        }
        plum_table_put(m->merged, plum_retain(e->key), plum_none());
        plum_table_put(m->map, plum_retain(e->key), plum_retain(e->value));
    }
}

/* Add key: value (both taken over); `merge` for a plain << key. */
static bool add_entry(Parser *p, Mapping *m, PlumValue key, PlumValue value, bool merge,
                      size_t at) {
    if (merge) {
        bool ok = true;
        if (is_map(value)) {
            merge_from(p, m, plum_as_table(value));
        } else if (plum_is_obj(value, PLUM_OBJ_LIST)) {
            const PlumList *list = plum_as_list(value);
            for (size_t i = 0; ok && i < list->len; i++) {
                ok = is_map(list->items[i]);
            }
            for (size_t i = 0; ok && i < list->len; i++) {
                merge_from(p, m, plum_as_table(list->items[i]));
            }
        } else {
            ok = false;
        }
        plum_release(key);
        plum_release(value);
        return ok ? true
                  : fail_at(p, at,
                            "the value of a merge key '<<' must be a mapping or a list "
                            "of mappings");
    }
    if (plum_table_find(m->map, key) != NULL) {
        PlumValue gone;
        if (m->merged == NULL || !plum_table_remove(m->merged, key, &gone)) {
            const PlumString *k = plum_as_string(key);
            bool ok = fail_at(p, at, "the key '%.*s' is repeated; a mapping's keys are unique",
                              (int)(k->len > 60 ? 60 : k->len), k->chars);
            plum_release(key);
            plum_release(value);
            return ok;
        }
        plum_release(gone);
    }
    p->bytes += plum_as_string(key)->len;
    plum_table_put(m->map, key, value);
    return true;
}

/* ---- flow collections --------------------------------------------- */

static bool block_node(Parser *p, int indent, int ctx, PlumValue *out);
static bool flow_node(Parser *p, int indent, PlumValue *out);

/* Blanks, line breaks and comments inside [ ] and { }. */
static bool skip_flow(Parser *p, size_t open, int indent) {
    bool crossed = skip_blank(p);
    if (doc_marker_at(p, p->at) || at_end(p)) {
        return fail_at(p, open, "this '%c' has no closing '%c'", p->s[open],
                       p->s[open] == '[' ? ']' : '}');
    }
    /* a closing bracket may go back to the parent's indentation, as many files write it */
    if (crossed && lead_spaces(p, p->at) <= indent && cur(p) != ']' && cur(p) != '}') {
        return fail_at(p, p->at,
                       "a flow collection's later lines must be indented more than its parent");
    }
    return true;
}

/* After a flow node at `end`: does a ':' make it a key? */
static bool flow_colon(Parser *p, size_t end) {
    if (cur(p) != ':') {
        return false;
    }
    char prev = end > 0 ? p->s[end - 1] : ' ';
    char next = peek(p, 1);
    return is_wsz(next) || is_flow_indicator(next) || prev == '"' || prev == '\'' || prev == ']' ||
           prev == '}';
}

/* key: value inside [ ] or { }, after the key; `close` ends the collection. */
static bool flow_value(Parser *p, int indent, size_t open, char close, PlumValue *out) {
    p->at++; /* the ':' */
    if (!skip_flow(p, open, indent)) {
        return false;
    }
    if (cur(p) == ',' || cur(p) == close) {
        *out = plum_none();
        p->nodes++;
        return true;
    }
    return flow_node(p, indent, out);
}

static bool flow_seq(Parser *p, int indent, const Props *pr, PlumValue *out) {
    size_t open = p->at++, before = p->nodes, before_bytes = p->bytes;
    PlumList *list = plum_list_new(0);
    PlumValue v = plum_obj(&list->obj);
    for (;;) {
        if (!skip_flow(p, open, indent)) {
            plum_release(v);
            return false;
        }
        if (cur(p) == ']') {
            p->at++;
            break;
        }
        size_t item_at = p->at;
        bool explicit_key = cur(p) == '?' && (is_wsz(peek(p, 1)) || is_flow_indicator(peek(p, 1)));
        PlumValue item;
        if (explicit_key) {
            p->at++;
            if (!skip_flow(p, open, indent)) {
                plum_release(v);
                return false;
            }
        }
        if (explicit_key && (cur(p) == ':' || cur(p) == ',' || cur(p) == ']')) {
            plum_release(v);
            return fail_at(p, item_at, "a key can't be null: a map's keys are str");
        }
        if (!flow_node(p, indent, &item)) {
            plum_release(v);
            return false;
        }
        size_t end = p->at;
        if (!skip_flow(p, open, indent)) {
            plum_release(item);
            plum_release(v);
            return false;
        }
        if (flow_colon(p, end) && !explicit_key && memchr(p->s + end, '\n', p->at - end) != NULL) {
            plum_release(item);
            plum_release(v);
            return fail_at(p, p->at, "a key in a flow sequence must be on the line of its ':'");
        }
        if (flow_colon(p, end) || explicit_key) {
            /* a pair: a map of one key */
            PlumValue key, value = plum_none();
            bool ok = key_text(p, item, item_at, &key);
            plum_release(item);
            if (ok && cur(p) == ':') {
                ok = flow_value(p, indent, open, ']', &value);
                if (!ok) {
                    plum_release(key);
                }
            }
            if (!ok) {
                plum_release(v);
                return false;
            }
            PlumTable *pair = plum_native_new_map(p->n);
            plum_table_put(pair, key, value);
            item = plum_obj(&pair->obj);
            p->nodes++;
            if (!skip_flow(p, open, indent)) {
                plum_release(item);
                plum_release(v);
                return false;
            }
        }
        plum_list_push(list, item);
        if (cur(p) == ',') {
            p->at++;
            continue;
        }
        if (cur(p) == ']') {
            p->at++;
            break;
        }
        plum_release(v);
        return fail_at(p, p->at, "expected ',' or ']' in the flow sequence");
    }
    if (!finish(p, pr, true, before, before_bytes, &v)) {
        return false;
    }
    *out = v;
    return true;
}

static bool flow_map(Parser *p, int indent, const Props *pr, PlumValue *out) {
    size_t open = p->at++, before = p->nodes, before_bytes = p->bytes;
    Mapping m;
    mapping_init(p, &m);
    for (;;) {
        if (!skip_flow(p, open, indent)) {
            goto failed;
        }
        if (cur(p) == '}') {
            p->at++;
            break;
        }
        size_t key_at = p->at;
        if (cur(p) == '?' && (is_wsz(peek(p, 1)) || is_flow_indicator(peek(p, 1)))) {
            p->at++;
            if (!skip_flow(p, open, indent)) {
                goto failed;
            }
        }
        if (cur(p) == ':' || cur(p) == ',' || cur(p) == '}') {
            fail_at(p, key_at, "a key can't be null: a map's keys are str");
            goto failed;
        }
        bool merge = cur(p) == '<' && peek(p, 1) == '<' &&
                     (is_wsz(peek(p, 2)) || peek(p, 2) == ':' || is_flow_indicator(peek(p, 2)));
        PlumValue k, key, value = plum_none();
        if (!flow_node(p, indent, &k)) {
            goto failed;
        }
        size_t end = p->at;
        bool ok = key_text(p, k, key_at, &key);
        plum_release(k);
        if (!ok) {
            goto failed;
        }
        if (!skip_flow(p, open, indent)) {
            plum_release(key);
            goto failed;
        }
        if (flow_colon(p, end) || cur(p) == ':') {
            if (!flow_value(p, indent, open, '}', &value)) {
                plum_release(key);
                goto failed;
            }
        } else {
            p->nodes++;
        }
        if (!add_entry(p, &m, key, value, merge, key_at) || !skip_flow(p, open, indent)) {
            goto failed;
        }
        if (cur(p) == ',') {
            p->at++;
            continue;
        }
        if (cur(p) == '}') {
            p->at++;
            break;
        }
        fail_at(p, p->at, "expected ',' or '}' in the flow mapping");
        goto failed;
    }
    mapping_done(&m);
    if (!finish(p, pr, false, before, before_bytes, &m.value)) {
        return false;
    }
    *out = m.value;
    return true;
failed:
    mapping_done(&m);
    plum_release(m.value);
    return false;
}

/* A node that isn't a block collection or block scalar: an alias, a flow
 * collection, a quoted or a plain scalar. */
static bool inline_node(Parser *p, int indent, bool flow, const Props *pr, PlumValue *out) {
    size_t at = p->at;
    char c = cur(p);
    if (++p->depth > MAX_DEPTH) {
        return fail_at(p, at, "nested more than %d deep", MAX_DEPTH);
    }
    bool ok;
    Buf text = {0};
    if (c == '*') {
        ok = alias(p, pr, out);
    } else if (c == '[') {
        ok = flow_seq(p, indent, pr, out);
    } else if (c == '{') {
        ok = flow_map(p, indent, pr, out);
    } else if (c == '"' || c == '\'') {
        ok = (c == '"' ? double_quoted(p, &text, indent) : single_quoted(p, &text, indent)) &&
             make_scalar(p, pr, &text, false, at, out);
    } else if (plain_starts(p, p->at, flow)) {
        plain_scalar(p, flow, indent, &text);
        ok = make_scalar(p, pr, &text, true, at, out);
    } else if (c == '@' || c == '`') {
        ok = fail_at(p, at, "'%c' is reserved and can't start a plain scalar; quote it", c);
    } else if (c == '%') {
        ok = fail_at(p, at, "'%%' can't start a plain scalar; quote it");
    } else if (c == ']' || c == '}' || c == ',') {
        ok = fail_at(p, at, "unexpected '%c'", c);
    } else {
        ok = fail_at(p, at, "expected a value");
    }
    plum_array_free(&text);
    p->depth--;
    return ok;
}

static bool flow_node(Parser *p, int indent, PlumValue *out) {
    Props pr = {0};
    if ((cur(p) == '&' || cur(p) == '!') && !parse_props(p, &pr)) {
        return false;
    }
    if (pr.any) {
        size_t open = p->at;
        skip_blank(p);
        if (at_end(p)) {
            return fail_at(p, open, "expected a value");
        }
    }
    if (pr.any && (cur(p) == ',' || cur(p) == ']' || cur(p) == '}' ||
                   (cur(p) == ':' && (is_wsz(peek(p, 1)) || is_flow_indicator(peek(p, 1)))))) {
        Buf empty = {0};
        return make_scalar(p, &pr, &empty, true, pr.at, out);
    }
    return inline_node(p, indent, true, &pr, out);
}

/* ---- block collections -------------------------------------------- */

/* Does the line from `pos` hold an implicit key: something, then ": "? */
static bool key_ahead(const Parser *p, size_t pos) {
    const char *s = p->s;
    size_t i = pos;
    while (s[i] == '&' || s[i] == '!') {
        while (!is_wsz(s[i])) {
            i++;
        }
        while (is_blank(s[i])) {
            i++;
        }
    }
    char c = s[i];
    if (c == '"' || c == '\'') {
        for (i++; s[i] != c || (c == '\'' && s[i + 1] == '\'');) {
            if (s[i] == '\0' || s[i] == '\n') {
                return false;
            }
            i += (c == '"' && s[i] == '\\' && s[i + 1] != '\0' && s[i + 1] != '\n') ||
                         (c == '\'' && s[i] == '\'')
                     ? 2
                     : 1;
        }
        i++;
    } else if (c == '[' || c == '{') {
        int depth = 0;
        do {
            if (s[i] == '\0' || s[i] == '\n') {
                return false;
            }
            if (s[i] == '[' || s[i] == '{') {
                depth++;
            } else if (s[i] == ']' || s[i] == '}') {
                depth--;
            } else if (s[i] == '"' || s[i] == '\'') {
                char q = s[i++];
                while (s[i] != q) {
                    if (s[i] == '\0' || s[i] == '\n') {
                        return false;
                    }
                    i += q == '"' && s[i] == '\\' && s[i + 1] != '\0' ? 2 : 1;
                }
            }
            i++;
        } while (depth > 0);
    } else if (c == '*') {
        while (name_char(s[i])) {
            i++;
        }
    } else {
        if (!plain_starts(p, i, false)) {
            return false;
        }
        for (;; i++) {
            if (s[i] == '\0' || s[i] == '\n') {
                return false;
            }
            if (s[i] == ':' && is_wsz(s[i + 1])) {
                return true;
            }
            if (s[i] == '#' && is_blank(s[i - 1])) {
                return false;
            }
        }
    }
    while (is_blank(s[i])) {
        i++;
    }
    return s[i] == ':' && is_wsz(s[i + 1]);
}

/* The end of the document or of the text. */
static bool at_doc_end(const Parser *p) {
    return at_end(p) || doc_marker_at(p, p->at);
}

/* An implicit key, on one line: an alias, a quoted or a plain scalar, with
 * an anchor or tag. */
static bool implicit_key(Parser *p, PlumValue *key, bool *merge) {
    Props pr = {0};
    size_t at = p->at;
    *merge = false;
    if ((cur(p) == '&' || cur(p) == '!') && !parse_props(p, &pr)) {
        return false;
    }
    char c = cur(p);
    PlumValue k;
    size_t start = p->at;
    if (c == '*') {
        if (!alias(p, &pr, &k)) {
            return false;
        }
    } else if (c == '"' || c == '\'') {
        Buf text = {0};
        if (!(c == '"' ? double_quoted(p, &text, -1) : single_quoted(p, &text, -1))) {
            plum_array_free(&text);
            return false;
        }
        if (memchr(p->s + start, '\n', p->at - start) != NULL) {
            plum_array_free(&text);
            return fail_at(p, start, "a key on one line can't be a quoted scalar of several");
        }
        if (!make_scalar(p, &pr, &text, false, start, &k)) {
            return false;
        }
    } else if (c == '[' || c == '{') {
        return fail_at(p, start, "a key must be a scalar: mappings are read as maps with str keys");
    } else if (plain_starts(p, p->at, false)) {
        Buf text = {0};
        plain_line(p, false, &text);
        *merge = !pr.any && text.len == 2 && memcmp(text.items, "<<", 2) == 0;
        /* the key is the text as written */
        *key = buf_value(&text);
        if (pr.tag != TAG_NONE && pr.tag != TAG_BANG && pr.tag != TAG_STR) {
            /* check the tag fits, then keep the text */
            PlumValue checked;
            Props tag_only = {NULL, 0, pr.tag, pr.at, true};
            Buf again = {0};
            put(&again, text.items, text.len);
            if (!make_scalar(p, &tag_only, &again, true, start, &checked)) {
                plum_array_free(&text);
                plum_release(*key);
                return false;
            }
            plum_release(checked);
        }
        if (pr.anchor != NULL) {
            Props anchor_only = pr;
            PlumValue anchored;
            if (!make_scalar(p, &anchor_only, &text, true, start, &anchored)) {
                plum_release(*key);
                return false;
            }
            plum_release(anchored);
        } else {
            plum_array_free(&text);
            p->nodes++;
        }
        return true;
    } else {
        return fail_at(p, at,
                       c == '-' ? "expected a key, found a sequence item: a mapping and a "
                                  "sequence can't share an indentation"
                                : "expected a key");
    }
    bool ok = key_text(p, k, start, key);
    plum_release(k);
    return ok;
}

static bool block_seq(Parser *p, int col, int parent, const Props *pr, PlumValue *out) {
    size_t before = p->nodes, before_bytes = p->bytes;
    PlumList *list = plum_list_new(0);
    PlumValue v = plum_obj(&list->obj);
    for (;;) {
        p->at++; /* the '-' */
        PlumValue item;
        if (!block_node(p, col, CTX_SEQ, &item)) {
            plum_release(v);
            return false;
        }
        plum_list_push(list, item);
        skip_blank(p);
        if (at_doc_end(p)) {
            break;
        }
        int c = col_of(p, p->at);
        if (c < col) {
            break;
        }
        if (!check_indent(p, col)) {
            plum_release(v);
            return false;
        }
        if (c == col && cur(p) == '-' && is_wsz(peek(p, 1))) {
            continue;
        }
        if (c == col && col == parent) {
            break; /* a key's list at the key's own indentation ends at the next key */
        }
        plum_release(v);
        return fail_at(p, p->at,
                       c > col ? "this line is indented more than the items of its sequence"
                               : "expected '- ' for the next item of the sequence");
    }
    if (!finish(p, pr, true, before, before_bytes, &v)) {
        return false;
    }
    *out = v;
    return true;
}

static bool block_map(Parser *p, int col, const Props *pr, PlumValue *out) {
    size_t before = p->nodes, before_bytes = p->bytes;
    Mapping m;
    mapping_init(p, &m);
    for (;;) {
        size_t key_at = p->at;
        PlumValue key, value;
        bool merge = false;
        if (cur(p) == '?' && is_wsz(peek(p, 1))) {
            p->at++;
            PlumValue k;
            if (!block_node(p, col, CTX_SEQ, &k)) {
                goto failed;
            }
            bool ok = key_text(p, k, key_at, &key);
            plum_release(k);
            if (!ok) {
                goto failed;
            }
            skip_blank(p);
            if (!at_doc_end(p) && col_of(p, p->at) == col && cur(p) == ':' && is_wsz(peek(p, 1))) {
                p->at++;
                if (!block_node(p, col, CTX_SEQ, &value)) {
                    plum_release(key);
                    goto failed;
                }
            } else {
                value = plum_none();
                p->nodes++;
            }
        } else {
            if (!implicit_key(p, &key, &merge)) {
                goto failed;
            }
            skip_space(p);
            if (cur(p) != ':' || !is_wsz(peek(p, 1))) {
                plum_release(key);
                fail_at(p, p->at, "expected ':' after the key");
                goto failed;
            }
            p->at++;
            if (!block_node(p, col, CTX_MAPVAL, &value)) {
                plum_release(key);
                goto failed;
            }
        }
        if (!add_entry(p, &m, key, value, merge, key_at)) {
            goto failed;
        }
        skip_blank(p);
        if (at_doc_end(p)) {
            break;
        }
        int c = col_of(p, p->at);
        if (c < col) {
            break;
        }
        if (!check_indent(p, col)) {
            goto failed;
        }
        if (c > col) {
            fail_at(p, p->at, "this line is indented more than the keys of its mapping");
            goto failed;
        }
    }
    mapping_done(&m);
    if (!finish(p, pr, false, before, before_bytes, &m.value)) {
        return false;
    }
    *out = m.value;
    return true;
failed:
    mapping_done(&m);
    plum_release(m.value);
    return false;
}

/* A block scalar, at its '|' or '>'; its lines are indented more than
 * `indent`. */
static bool block_scalar(Parser *p, int indent, const Props *pr, PlumValue *out) {
    size_t at = p->at;
    bool literal = cur(p) == '|';
    int chomp = 0; /* -1 strip, 0 clip, 1 keep */
    int explicit_indent = 0;
    p->at++;
    for (int k = 0; k < 2; k++) {
        char c = cur(p);
        if ((c == '-' || c == '+') && chomp == 0) {
            chomp = c == '-' ? -1 : 1;
            p->at++;
        } else if (c >= '1' && c <= '9' && explicit_indent == 0) {
            explicit_indent = c - '0';
            p->at++;
        } else if (c == '0') {
            return fail_at(p, p->at, "a block scalar's indentation is 1 to 9 spaces, not 0");
        }
    }
    if (!is_wsz(cur(p))) {
        return fail_at(p, p->at, "unexpected '%c' after '%c'", cur(p), literal ? '|' : '>');
    }
    if (!end_line(p)) {
        return false;
    }
    if (cur(p) == '\n') {
        p->at++;
    }
    size_t body = p->at;
    /* the indentation of the text: given, or that of its first line */
    int ci;
    if (explicit_indent > 0) {
        ci = indent + explicit_indent;
        if (ci < 0) {
            ci = 0;
        }
    } else {
        int most_empty = 0, found = -1;
        for (size_t i = body; i < p->len;) {
            size_t j = i;
            while (p->s[j] == ' ') {
                j++;
            }
            int spaces = (int)(j - i);
            if (p->s[j] == '\n') {
                most_empty = spaces > most_empty ? spaces : most_empty;
                i = j + 1;
                continue;
            }
            if (j >= p->len) {
                most_empty = spaces > most_empty ? spaces : most_empty;
            } else if (!doc_marker_at(p, i)) {
                found = spaces;
                if (p->s[j] == '\t' && found <= indent) {
                    return fail_at(p, j, "a tab can't indent a block scalar; use spaces");
                }
            }
            break;
        }
        ci = found > indent ? found : indent + 1;
        if (found <= indent && most_empty > ci) {
            ci = most_empty; /* only empty lines: all of them are */
        }
        if (ci < 0) {
            ci = 0;
        }
        if (found > indent && most_empty > ci) {
            return fail_at(p, body,
                           "an empty line at the start of a block scalar is indented more than its "
                           "text");
        }
    }
    Buf b = {0};
    size_t pending = 0, i = body;
    bool any = false, prev_more = false;
    while (i < p->len) {
        if (ci == 0 && doc_marker_at(p, i)) {
            break;
        }
        size_t j = i;
        while (p->s[j] == ' ' && (int)(j - i) < ci) {
            j++;
        }
        size_t eol = j;
        while (eol < p->len && p->s[eol] != '\n') {
            eol++;
        }
        bool blank = true;
        for (size_t k = i; k < eol; k++) {
            blank = blank && p->s[k] == ' ';
        }
        if ((int)(j - i) < ci && !(blank)) {
            break; /* less indented: the scalar has ended */
        }
        if ((int)(j - i) < ci || (blank && eol == j)) {
            if (eol >= p->len && eol == i) {
                break;
            }
            pending++;
            i = eol < p->len ? eol + 1 : eol;
            continue;
        }
        bool more = is_blank(p->s[j]);
        if (!any) {
            put_n(&b, '\n', pending);
        } else if (!literal && !prev_more && !more) {
            if (pending == 0) {
                plum_array_push(&b, ' ');
            } else {
                put_n(&b, '\n', pending);
            }
        } else {
            put_n(&b, '\n', pending + 1);
        }
        put(&b, p->s + j, eol - j);
        any = true;
        prev_more = more;
        pending = 0;
        i = eol < p->len ? eol + 1 : eol;
    }
    if (chomp == 1) {
        /* the end of the text ends the last line as a line break does */
        put_n(&b, '\n', (any ? 1 : 0) + pending);
    } else if (chomp == 0 && any) {
        plum_array_push(&b, '\n');
    }
    p->at = i;
    return make_scalar(p, pr, &b, false, at, out);
}

static bool empty_node(Parser *p, const Props *pr, PlumValue *out) {
    Buf empty = {0};
    return make_scalar(p, pr, &empty, true, pr->any ? pr->at : p->at, out);
}

/* Does the node end before it starts: the document ends, or the next
 * content is no more indented than its parent? */
static bool node_is_empty(const Parser *p, int indent, int ctx, bool newline) {
    if (at_doc_end(p)) {
        return true;
    }
    if (!newline) {
        return false;
    }
    int col = col_of(p, p->at);
    bool seq_here = cur(p) == '-' && is_wsz(peek(p, 1));
    return col <= indent && !(ctx == CTX_MAPVAL && col == indent && seq_here);
}

/* Is there a tab in the blanks just before `pos`? */
static bool tab_before(const Parser *p, size_t pos) {
    while (pos > 0 && is_blank(p->s[pos - 1])) {
        if (p->s[--pos] == '\t') {
            return true;
        }
    }
    return false;
}

static bool block_node_(Parser *p, int indent, int ctx, PlumValue *out) {
    Props pr = {0};
    bool newline = skip_blank(p);
    bool props_inline = false; /* props, then the node on the same line */
    while (!node_is_empty(p, indent, ctx, newline) && (cur(p) == '&' || cur(p) == '!')) {
        size_t save = p->at;
        if (newline && !check_indent(p, indent + 1)) {
            return false;
        }
        bool block_ok = newline || ctx == CTX_SEQ || ctx == CTX_DOC;
        if (block_ok && key_ahead(p, save)) {
            /* "&a key: value": the anchor is the key's */
            return block_map(p, col_of(p, save), &pr, out);
        }
        if (!parse_props(p, &pr)) {
            return false;
        }
        skip_space(p);
        if (cur(p) == '#' || cur(p) == '\n' || at_end(p)) {
            /* on a line of their own: the node is on the next lines */
            newline = skip_blank(p) || newline;
            continue;
        }
        props_inline = true;
        break;
    }
    if (node_is_empty(p, indent, ctx, newline)) {
        return empty_node(p, &pr, out);
    }
    int col = col_of(p, p->at);
    if (newline && !props_inline && !check_indent(p, indent + 1)) {
        return false;
    }
    bool block_ok = (newline || ctx == CTX_SEQ || ctx == CTX_DOC) && !props_inline;
    char c = cur(p);
    bool seq = c == '-' && is_wsz(peek(p, 1));
    bool map = !seq && ((c == '?' && is_wsz(peek(p, 1))) || key_ahead(p, p->at));
    if ((seq || map) && !block_ok) {
        return fail_at(p, p->at,
                       props_inline ? "an anchor or tag on the line of a block collection belongs "
                                      "on the line before it"
                       : seq        ? "a sequence can't start on the line of its key; start it on "
                                      "the next line"
                                    : "a mapping can't start on the line of another key; start "
                                      "it on the next line");
    }
    if ((seq || map) && !newline && tab_before(p, p->at)) {
        return fail_at(p, p->at, "a tab can't indent a nested collection; use spaces");
    }
    if (seq) {
        return block_seq(p, col, indent, &pr, out);
    }
    if (map) {
        return block_map(p, col, &pr, out);
    }
    if (c == '|' || c == '>') {
        return block_scalar(p, indent, &pr, out);
    }
    if (!inline_node(p, indent, false, &pr, out)) {
        return false;
    }
    if (!end_line(p)) {
        plum_release(*out);
        return false;
    }
    return true;
}

static bool block_node(Parser *p, int indent, int ctx, PlumValue *out) {
    if (++p->depth > MAX_DEPTH) {
        return fail_at(p, p->at, "nested more than %d deep", MAX_DEPTH);
    }
    bool ok = block_node_(p, indent, ctx, out);
    p->depth--;
    return ok;
}

/* ---- documents ---------------------------------------------------- */

/* The documents of the text, into `docs`; with `one`, a second is an
 * error. */
static bool parse_stream(Parser *p, PlumList *docs, bool one) {
    for (;;) {
        skip_blank(p);
        bool directives = false, version = false;
        while (!at_end(p) && cur(p) == '%' && col_of(p, p->at) == 0) {
            size_t at = p->at;
            if (p->len - at >= 5 && memcmp(p->s + at, "%TAG", 4) == 0 && is_blank(p->s[at + 4])) {
                return fail_at(p, at,
                               "%%TAG directives aren't supported: tags other than the "
                               "standard ones aren't read");
            }
            directives = true;
            if (p->len - at >= 6 && memcmp(p->s + at, "%YAML", 5) == 0 && is_blank(p->s[at + 5])) {
                if (version) {
                    return fail_at(p, at, "a document can have one %%YAML directive");
                }
                version = true;
                p->at += 5;
                skip_space(p);
                size_t v = p->at;
                while (cur(p) >= '0' && cur(p) <= '9') {
                    p->at++;
                }
                bool dot = cur(p) == '.' && p->at > v;
                p->at += dot ? 1 : 0;
                size_t minor = p->at;
                while (cur(p) >= '0' && cur(p) <= '9') {
                    p->at++;
                }
                if (!dot || p->at == minor || !is_wsz(cur(p))) {
                    return fail_at(p, v, "expected a version like 1.2 after %%YAML");
                }
                if (!end_line(p)) {
                    return false;
                }
            }
            while (!at_end(p) && cur(p) != '\n') {
                p->at++;
            }
            skip_blank(p);
        }
        if (at_end(p)) {
            if (directives) {
                return fail_at(p, p->at, "expected '---' after the directives");
            }
            return true;
        }
        int ctx = CTX_DOC;
        size_t doc_at = p->at;
        if (doc_marker_at(p, p->at) && cur(p) == '-') {
            p->at += 3;
            ctx = CTX_LINE;
        } else if (doc_marker_at(p, p->at)) {
            if (directives) {
                return fail_at(p, p->at, "expected '---' after the directives");
            }
            p->at += 3;
            if (!end_line(p)) {
                return false;
            }
            continue;
        } else if (directives) {
            return fail_at(p, p->at, "expected '---' after the directives");
        }
        if (one && docs->len == 1) {
            return fail_at(p, doc_at,
                           "a second document starts here; read several with yaml.parse_all");
        }
        PlumValue v;
        bool ok = block_node(p, -1, ctx, &v);
        free_anchors(p); /* an alias refers to its own document */
        if (!ok) {
            return false;
        }
        plum_list_push(docs, v);
        skip_blank(p);
        if (at_end(p)) {
            return true;
        }
        if (doc_marker_at(p, p->at) && cur(p) == '.') {
            p->at += 3;
            if (!end_line(p)) {
                return false;
            }
            continue;
        }
        if (doc_marker_at(p, p->at)) {
            continue;
        }
        return fail_at(p, p->at, "expected the end of the document here");
    }
}

/* The text with its line breaks made \n and without a byte-order mark,
 * checked: UTF-8 with no control characters but tab. */
static bool prepare(PlumNative *n, const char *who, const PlumString *text, Buf *b) {
    size_t from = text->len >= 3 && memcmp(text->chars, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    for (size_t i = from; i < text->len; i++) {
        unsigned char c = (unsigned char)text->chars[i];
        if (c == '\r') {
            plum_array_push(b, '\n');
            if (i + 1 < text->len && text->chars[i + 1] == '\n') {
                i++;
            }
            continue;
        }
        if ((c < 0x20 && c != '\t' && c != '\n') || c == 0x7F) {
            size_t line = 1;
            for (size_t k = 0; k < b->len; k++) {
                line += b->items[k] == '\n';
            }
            return plum_native_throw(n, PLUM_ERROR_PARSE,
                                     "%s: line %zu: a control character (byte %u) can't be in "
                                     "YAML text; write it as an escape in a double-quoted string",
                                     who, line, (unsigned)c);
        }
        plum_array_push(b, (char)c);
    }
    if (!plum_utf8_valid(b->items != NULL ? b->items : "", b->len)) {
        return plum_native_throw(n, PLUM_ERROR_PARSE, "%s: the text isn't valid UTF-8", who);
    }
    plum_array_push(b, '\0');
    b->len--;
    return true;
}

static bool parse_text(PlumNative *n, const char *who, PlumValue text, bool one, PlumList *docs) {
    Buf b = {0};
    if (!prepare(n, who, plum_as_string(text), &b)) {
        plum_array_free(&b);
        return false;
    }
    Parser p = {n, who, b.items != NULL ? b.items : "", b.len, 0, 0, 0, 0, 0, 0, {0}};
    bool ok = parse_stream(&p, docs, one);
    free_anchors(&p);
    plum_array_free(&p.anchors);
    plum_array_free(&b);
    return ok;
}

static bool y_parse(ARGS) {
    (void)argc;
    PlumList *docs = plum_list_new(1);
    if (!parse_text(n, "yaml.parse", args[0], true, docs)) {
        plum_release(plum_obj(&docs->obj));
        return false;
    }
    *result = docs->len > 0 ? plum_retain(docs->items[0]) : plum_none();
    plum_release(plum_obj(&docs->obj));
    return true;
}

static bool y_parse_all(ARGS) {
    (void)argc;
    PlumList *docs = plum_list_new(1);
    if (!parse_text(n, "yaml.parse_all", args[0], false, docs)) {
        plum_release(plum_obj(&docs->obj));
        return false;
    }
    *result = plum_obj(&docs->obj);
    return true;
}

/* ------------------------------------------------------------------ */
/* Writing                                                             */
/* ------------------------------------------------------------------ */

typedef struct Writer {
    PlumNative *n;
    Buf out;
} Writer;

static bool has_line_break_char(const char *s, size_t len) {
    for (size_t i = 0; i + 1 < len; i++) {
        unsigned char c = (unsigned char)s[i], d = (unsigned char)s[i + 1];
        if ((c == 0xC2 && d == 0x85) ||
            (c == 0xE2 && d == 0x80 && i + 2 < len &&
             ((unsigned char)s[i + 2] == 0xA8 || (unsigned char)s[i + 2] == 0xA9)) ||
            (c == 0xEF && d == 0xBB && i + 2 < len && (unsigned char)s[i + 2] == 0xBF)) {
            return true;
        }
    }
    return false;
}

/* Can `s` be written plain? As a value it must also read back as a str. */
static bool plain_ok(const char *s, size_t len, bool key) {
    if (len == 0 || s[0] == ' ' || s[len - 1] == ' ' || s[len - 1] == ':' ||
        strchr("-?:,[]{}#&*!|>'\"%@`", s[0]) != NULL) {
        return false;
    }
    if (len >= 3 && memcmp(s, "...", 3) == 0) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F || (c == ':' && s[i + 1] == ' ') ||
            (c == ' ' && s[i + 1] == '#')) {
            return false;
        }
    }
    if (has_line_break_char(s, len)) {
        return false;
    }
    if (key) {
        return !(len == 2 && s[0] == '<' && s[1] == '<');
    }
    int64_t i;
    double f;
    return !is_null_text(s, len) && bool_text(s, len) < 0 && number_text(s, len, &i, &f) == 0;
}

static void put_double_quoted(Buf *b, const char *s, size_t len) {
    plum_array_push(b, '"');
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        unsigned char d = i + 1 < len ? (unsigned char)s[i + 1] : 0;
        unsigned char e = i + 2 < len ? (unsigned char)s[i + 2] : 0;
        if (c == '"' || c == '\\') {
            plum_array_push(b, '\\');
            plum_array_push(b, (char)c);
        } else if (c == '\n') {
            put_str(b, "\\n");
        } else if (c == '\t') {
            put_str(b, "\\t");
        } else if (c == '\r') {
            put_str(b, "\\r");
        } else if (c == 0) {
            put_str(b, "\\0");
        } else if (c < 0x20 || c == 0x7F) {
            char esc[8];
            snprintf(esc, sizeof esc, "\\x%02X", c);
            put_str(b, esc);
        } else if (c == 0xC2 && d == 0x85) {
            put_str(b, "\\N");
            i++;
        } else if (c == 0xE2 && d == 0x80 && (e == 0xA8 || e == 0xA9)) {
            put_str(b, e == 0xA8 ? "\\L" : "\\P");
            i += 2;
        } else if (c == 0xEF && d == 0xBB && e == 0xBF) {
            put_str(b, "\\uFEFF");
            i += 2;
        } else {
            plum_array_push(b, (char)c);
        }
    }
    plum_array_push(b, '"');
}

/* Text of several lines, printable but for tabs, as a literal block. */
static bool literal_ok(const char *s, size_t len) {
    bool newline = false, content = false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\n') {
            newline = true;
        } else if ((c < 0x20 && c != '\t') || c == 0x7F) {
            return false;
        } else {
            content = true;
        }
    }
    return newline && content && !has_line_break_char(s, len);
}

static void pad(Buf *b, int indent) {
    put_n(b, ' ', indent > 0 ? (size_t)indent : 0);
}

/* A literal block: its header, then its lines at indent + 2. `top`: the
 * document's own value, whose parent indentation is -1. */
static void put_literal(Buf *b, const char *s, size_t len, int indent, bool top) {
    size_t trailing = 0;
    while (trailing < len && s[len - 1 - trailing] == '\n') {
        trailing++;
    }
    plum_array_push(b, '|');
    /* the first line with anything on it starts with a blank: say the indentation */
    size_t first = 0;
    while (first < len && s[first] == '\n') {
        first++;
    }
    if (first < len && is_blank(s[first])) {
        plum_array_push(b, top ? '3' : '2');
    }
    if (trailing == 0) {
        plum_array_push(b, '-');
    } else if (trailing > 1) {
        plum_array_push(b, '+');
    }
    plum_array_push(b, '\n');
    size_t body = len - trailing, start = 0;
    while (start <= body) {
        size_t end = start;
        while (end < body && s[end] != '\n') {
            end++;
        }
        if (end > start) {
            pad(b, indent + 2);
            put(b, s + start, end - start);
        }
        plum_array_push(b, '\n');
        start = end + 1;
    }
    put_n(b, '\n', trailing > 1 ? trailing - 1 : 0);
}

static bool is_seq_like(PlumValue v) {
    return plum_is_obj(v, PLUM_OBJ_LIST) || plum_is_obj(v, PLUM_OBJ_TUPLE) ||
           (plum_is_obj(v, PLUM_OBJ_MAP) && plum_as_table(v)->is_set);
}

static size_t seq_len(PlumValue v) {
    return plum_is_obj(v, PLUM_OBJ_LIST)    ? plum_as_list(v)->len
           : plum_is_obj(v, PLUM_OBJ_TUPLE) ? plum_as_tuple(v)->len
                                            : plum_as_table(v)->count;
}

static bool is_block(PlumValue v) {
    return (is_map(v) && plum_as_table(v)->count > 0) || (is_seq_like(v) && seq_len(v) > 0);
}

/* A scalar or an empty collection, then the end of its line. */
static bool put_scalar(Writer *w, PlumValue v, int indent, bool top) {
    char tmp[PLUM_FLOAT_BUF + 8];
    if (plum_is_json_null(v)) {
        put_str(&w->out, "null\n");
        return true;
    }
    switch (plum_value_type(v)) {
    case PLUM_VAL_NONE:
        put_str(&w->out, "null\n");
        return true;
    case PLUM_VAL_BOOL:
        put_str(&w->out, plum_as_bool(v) ? "true\n" : "false\n");
        return true;
    case PLUM_VAL_INT:
        snprintf(tmp, sizeof tmp, "%lld\n", (long long)plum_as_int(v));
        put_str(&w->out, tmp);
        return true;
    case PLUM_VAL_FLOAT: {
        double f = plum_as_float(v);
        put_str(&w->out, isnan(f)   ? ".nan"
                         : isinf(f) ? (f < 0 ? "-.inf" : ".inf")
                                    : plum_format_float(f, tmp));
        plum_array_push(&w->out, '\n');
        return true;
    }
    case PLUM_VAL_OBJ:
        break;
    }
    if (plum_is_obj(v, PLUM_OBJ_STRING)) {
        const PlumString *s = plum_as_string(v);
        if (!plum_utf8_valid(s->chars, s->len) && memchr(s->chars, '\0', s->len) == NULL) {
            return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                     "yaml.stringify: a string isn't valid UTF-8, which YAML "
                                     "must be");
        }
        if (plain_ok(s->chars, s->len, false)) {
            put(&w->out, s->chars, s->len);
            plum_array_push(&w->out, '\n');
        } else if (literal_ok(s->chars, s->len)) {
            put_literal(&w->out, s->chars, s->len, indent, top);
        } else {
            put_double_quoted(&w->out, s->chars, s->len);
            plum_array_push(&w->out, '\n');
        }
        return true;
    }
    if (is_map(v)) {
        put_str(&w->out, "{}\n");
        return true;
    }
    if (is_seq_like(v)) {
        put_str(&w->out, "[]\n");
        return true;
    }
    return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                             "yaml.stringify: only maps, lists, sets, tuples, str, int, float, "
                             "bool and none have a YAML form");
}

static bool put_block(Writer *w, PlumValue v, int indent, bool inline_first, int depth);

/* What follows "key:" or "-": a block on the next lines, or " scalar". */
static bool put_after(Writer *w, PlumValue v, int indent, bool in_seq, int depth) {
    if (is_block(v)) {
        if (in_seq) {
            plum_array_push(&w->out, ' ');
            return put_block(w, v, indent + 2, true, depth + 1);
        }
        plum_array_push(&w->out, '\n');
        return put_block(w, v, indent + 2, false, depth + 1);
    }
    plum_array_push(&w->out, ' ');
    return put_scalar(w, v, indent, false);
}

static bool put_block(Writer *w, PlumValue v, int indent, bool inline_first, int depth) {
    if (depth > MAX_DEPTH) {
        return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                 "yaml.stringify: nested more than %d deep (does a value hold "
                                 "itself?)",
                                 MAX_DEPTH);
    }
    bool first = true;
    if (is_map(v)) {
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(plum_as_table(v), &pos)) != NULL) {
            if (!(first && inline_first)) {
                pad(&w->out, indent);
            }
            first = false;
            if (!plum_is_obj(e->key, PLUM_OBJ_STRING)) {
                return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                         "yaml.stringify: a map's keys must be str");
            }
            const PlumString *k = plum_as_string(e->key);
            if (!plum_utf8_valid(k->chars, k->len) && memchr(k->chars, '\0', k->len) == NULL) {
                return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                         "yaml.stringify: a key isn't valid UTF-8, which YAML "
                                         "must be");
            }
            if (plain_ok(k->chars, k->len, true)) {
                put(&w->out, k->chars, k->len);
            } else {
                put_double_quoted(&w->out, k->chars, k->len);
            }
            plum_array_push(&w->out, ':');
            if (!put_after(w, e->value, indent, false, depth)) {
                return false;
            }
        }
        return true;
    }
    size_t count = seq_len(v);
    int64_t pos = 0;
    for (size_t i = 0; i < count; i++) {
        PlumValue item;
        if (plum_is_obj(v, PLUM_OBJ_LIST)) {
            item = plum_as_list(v)->items[i];
        } else if (plum_is_obj(v, PLUM_OBJ_TUPLE)) {
            item = plum_as_tuple(v)->items[i];
        } else {
            item = plum_table_next(plum_as_table(v), &pos)->key;
        }
        if (!(first && inline_first)) {
            pad(&w->out, indent);
        }
        first = false;
        plum_array_push(&w->out, '-');
        if (!put_after(w, item, indent, true, depth)) {
            return false;
        }
    }
    return true;
}

static bool y_stringify(ARGS) {
    (void)argc;
    Writer w = {n, {0}};
    bool ok =
        is_block(args[0]) ? put_block(&w, args[0], 0, false, 0) : put_scalar(&w, args[0], 0, true);
    if (ok) {
        *result = buf_value(&w.out);
    }
    plum_array_free(&w.out);
    return ok;
}

static const PlumNativeFunction functions[] = {
    {"parse", "(text: str) -> Json", y_parse,
     "one YAML document as a Json value (none for empty text); a ParseError says where it went "
     "wrong"},
    {"parse_all", "(text: str) -> list[Json]", y_parse_all,
     "every document of a YAML stream (documents split by ---), as a list"},
    {"stringify", "(value: Json) -> str", y_stringify,
     "a value as a YAML document in block style, which parse reads back as the same value"},
};

const PlumNativeModule plum_module_yaml = {
    "yaml",    "read and write YAML: a safe subset of YAML 1.2 into maps and lists",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
