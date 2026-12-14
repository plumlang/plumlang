/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The regex module: regular expressions, matched in time linear in the
 * text (for one search), whatever the pattern.
 *
 * A pattern is parsed to a tree, and the tree compiled to a small program
 * for a Pike VM (Thompson's construction, with Pike's threads that carry
 * their capture positions): every thread advances one character at a
 * time, in lockstep, and a thread that reaches an instruction another has
 * already reached at that position is dropped. So a search runs at most
 * (program size) threads per character, with no backtracking. Threads keep
 * their priority order, which gives the leftmost-first match Perl, Python
 * and JavaScript give (not the longest one).
 *
 * Text is UTF-8 and the program works on code points: `.` is one
 * character, classes hold code points, and the i flag folds case beyond
 * ASCII (util/unicode.h). A byte that isn't valid UTF-8 is a character of
 * its own that only `.` and negated classes match.
 *
 * Compiled patterns are kept in a small cache for the program's run, so
 * calling regex.search in a loop doesn't parse the pattern each time.
 */
#include "stdlib/native.h"

#include "util/alloc.h"
#include "util/array.h"
#include "util/unicode.h"
#include "vm/table.h"
#include "vm/text.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

/* The largest program a pattern may compile to (repetitions expanded), and
 * the most instructions times capture slots (a search's memory). Smaller in
 * the fuzz build, where every input must run quickly. */
#ifndef PLUM_REGEX_MAX_PROGRAM
#define PLUM_REGEX_MAX_PROGRAM 65536
#endif
#define MAX_SLOTS_TIMES_PROGRAM ((size_t)1 << 21)
#define MAX_REPEAT              1000 /* the largest count in {n,m} */
#define MAX_NESTING             1000
#define CACHE_SIZE              16
#define UNSET                   SIZE_MAX

typedef PLUM_ARRAY(char) Buf;
typedef PLUM_ARRAY(PlumUnicodeRange) Ranges;

/* ------------------------------------------------------------------ */
/* The tree                                                            */
/* ------------------------------------------------------------------ */

typedef enum NodeKind {
    N_EMPTY,
    N_CHAR,   /* c; fold */
    N_ANY,    /* any character; dotall: also \n */
    N_CLASS,  /* classes[index] */
    N_CAT,    /* a then b */
    N_ALT,    /* a, else b */
    N_REPEAT, /* a, min to max times (max -1: no limit); greedy */
    N_GROUP,  /* a, captured as group `index` */
    N_ASSERT, /* an assertion of kind `index` */
} NodeKind;

typedef enum AssertKind {
    A_TEXT_START, /* \A, and ^ without m */
    A_TEXT_END,   /* \z, and $ without m */
    A_LINE_START, /* ^ with m */
    A_LINE_END,   /* $ with m */
    A_WORD,       /* \b */
    A_NOT_WORD,   /* \B */
} AssertKind;

typedef struct Node {
    NodeKind kind;
    bool flag; /* fold (CHAR, CLASS), dotall (ANY), greedy (REPEAT) */
    uint32_t c;
    int a, b;
    int min, max;
    int index;
} Node;

typedef struct Class {
    PlumUnicodeRange *ranges;
    size_t count;
    bool negate;
    bool fold;
} Class;

typedef struct Name {
    char *name;
    size_t len;
    int group;
} Name;

/* ------------------------------------------------------------------ */
/* The program                                                         */
/* ------------------------------------------------------------------ */

typedef enum Op {
    I_CHAR,   /* the character c (folded, with fold) */
    I_ANY,    /* any character */
    I_ANY_NL, /* any character but \n */
    I_CLASS,  /* a character of classes[x] */
    I_MATCH,
    I_JMP,    /* to x */
    I_SPLIT,  /* to x, and with a lower priority to y */
    I_SAVE,   /* the position into slot x */
    I_ASSERT, /* the assertion x holds here */
} Op;

typedef struct Inst {
    uint8_t op;
    bool fold;
    uint32_t c;
    int x, y;
} Inst;

typedef struct Regex {
    char *pattern;
    size_t pattern_len;
    bool full; /* compiled to match the whole text */
    Inst *code;
    size_t len;
    Class *classes;
    size_t class_count;
    int groups; /* capture groups, the whole match (0) included */
    Name *names;
    size_t name_count;
    bool folds; /* has an instruction that folds case */
} Regex;

static void rx_free(Regex *re) {
    if (re == NULL) {
        return;
    }
    for (size_t i = 0; i < re->class_count; i++) {
        plum_free(re->classes[i].ranges);
    }
    for (size_t i = 0; i < re->name_count; i++) {
        plum_free(re->names[i].name);
    }
    plum_free(re->classes);
    plum_free(re->names);
    plum_free(re->code);
    plum_free(re->pattern);
    plum_free(re);
}

/* ------------------------------------------------------------------ */
/* Parsing                                                             */
/* ------------------------------------------------------------------ */

typedef struct Parser {
    const char *src;
    size_t len;
    size_t pos; /* in bytes */
    bool fold, multiline, dotall;
    int depth;
    PLUM_ARRAY(Node) nodes;
    PLUM_ARRAY(Class) classes;
    PLUM_ARRAY(Name) names;
    int groups;
    bool failed;
    char error[200];
} Parser;

/* The character position (from 1) of byte `at`, for messages. */
static size_t char_at(const Parser *p, size_t at) {
    size_t count = 1;
    for (size_t i = 0; i < at && i < p->len; i++) {
        if (((unsigned char)p->src[i] & 0xC0) != 0x80) {
            count++;
        }
    }
    return count;
}

PLUM_PRINTF(2, 3)
static int fail(Parser *p, const char *fmt, ...) {
    if (!p->failed) {
        p->failed = true;
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(p->error, sizeof p->error, fmt, ap);
        va_end(ap);
    }
    return -1;
}

static int new_node(Parser *p, NodeKind kind) {
    Node node = {0};
    node.kind = kind;
    node.a = node.b = -1;
    plum_array_push(&p->nodes, node);
    return (int)p->nodes.len - 1;
}

static bool at_end(const Parser *p) {
    return p->pos >= p->len;
}

static char peek(const Parser *p) {
    return at_end(p) ? '\0' : p->src[p->pos];
}

static uint32_t next_char(Parser *p) {
    uint32_t c;
    p->pos += plum_unicode_decode(p->src + p->pos, p->len - p->pos, &c);
    return c;
}

static int hex_value(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

/* After \x or \u: HH (\x), HHHH (\u) or {H...}. */
static bool hex_escape(Parser *p, char kind, size_t start, uint32_t *out) {
    uint32_t v = 0;
    if (peek(p) == '{') {
        p->pos++;
        size_t digits = 0;
        while (!at_end(p) && peek(p) != '}') {
            int d = hex_value(peek(p));
            if (d < 0 || digits >= 8) {
                fail(p, "\\%c{...} at character %zu needs hexadecimal digits", kind,
                     char_at(p, start));
                return false;
            }
            v = v * 16 + (uint32_t)d;
            digits++;
            p->pos++;
        }
        if (at_end(p) || digits == 0) {
            fail(p, "\\%c{ at character %zu has no closing }", kind, char_at(p, start));
            return false;
        }
        p->pos++;
    } else {
        int want = kind == 'x' ? 2 : 4;
        for (int i = 0; i < want; i++) {
            int d = hex_value(peek(p));
            if (d < 0) {
                fail(p, "\\%c at character %zu needs %d hexadecimal digits", kind,
                     char_at(p, start), want);
                return false;
            }
            v = v * 16 + (uint32_t)d;
            p->pos++;
        }
    }
    if (v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) {
        fail(p, "\\%c at character %zu is not a character (0x%X)", kind, char_at(p, start),
             (unsigned)v);
        return false;
    }
    *out = v;
    return true;
}

static void add_range(Ranges *r, uint32_t lo, uint32_t hi) {
    plum_array_push(r, ((PlumUnicodeRange){lo, hi}));
}

static int by_start(const void *a, const void *b) {
    const PlumUnicodeRange *x = a, *y = b;
    return (x->lo > y->lo) - (x->lo < y->lo);
}

/* Sort and merge ranges in place. */
static void normalize(Ranges *r) {
    if (r->len == 0) {
        return;
    }
    qsort(r->items, r->len, sizeof r->items[0], by_start);
    size_t out = 0;
    for (size_t i = 1; i < r->len; i++) {
        PlumUnicodeRange *last = &r->items[out];
        if (r->items[i].lo <= last->hi + 1) {
            if (r->items[i].hi > last->hi) {
                last->hi = r->items[i].hi;
            }
        } else {
            r->items[++out] = r->items[i];
        }
    }
    r->len = out + 1;
}

/* The ranges of \d, \w or \s (negated: \D, \W, \S) added to r. */
static void add_perl_class(Ranges *r, char kind) {
    Ranges pos = {0};
    char lower = (char)(kind | 0x20);
    if (lower == 'd') {
        add_range(&pos, '0', '9');
    } else if (lower == 's') {
        for (size_t i = 0; i < plum_unicode_space_count; i++) {
            add_range(&pos, plum_unicode_spaces[i].lo, plum_unicode_spaces[i].hi);
        }
    } else {
        for (size_t i = 0; i < plum_unicode_letter_count; i++) {
            add_range(&pos, plum_unicode_letters[i].lo, plum_unicode_letters[i].hi);
        }
        for (size_t i = 0; i < plum_unicode_digit_count; i++) {
            add_range(&pos, plum_unicode_digits[i].lo, plum_unicode_digits[i].hi);
        }
        add_range(&pos, '_', '_');
    }
    normalize(&pos);
    if (kind == lower) {
        for (size_t i = 0; i < pos.len; i++) {
            add_range(r, pos.items[i].lo, pos.items[i].hi);
        }
    } else { /* the complement, up to and with the stand-in for bad bytes */
        uint32_t next = 0;
        for (size_t i = 0; i < pos.len; i++) {
            if (pos.items[i].lo > next) {
                add_range(r, next, pos.items[i].lo - 1);
            }
            next = pos.items[i].hi + 1;
        }
        add_range(r, next, PLUM_UNICODE_BAD);
    }
    plum_array_free(&pos);
}

/* Add the other cases of the characters in r (for the i flag). */
static void add_cases(Ranges *r) {
    size_t count = r->len;
    for (size_t i = 0; i < count; i++) {
        uint32_t lo = r->items[i].lo, hi = r->items[i].hi;
        if (hi >= 0x20000 || hi - lo > 0x10000) {
            continue; /* scripts with no case, or nearly everything anyway */
        }
        for (uint32_t c = lo; c <= hi; c++) {
            uint32_t other[3] = {plum_unicode_lower(c), plum_unicode_upper(c),
                                 plum_unicode_fold(c)};
            for (int k = 0; k < 3; k++) {
                if (other[k] != c) {
                    add_range(r, other[k], other[k]);
                }
            }
        }
    }
    normalize(r);
}

static int new_class(Parser *p, Ranges *r, bool negate) {
    normalize(r);
    if (p->fold) {
        add_cases(r);
    }
    Class cls = {r->items, r->len, negate, p->fold};
    plum_array_push(&p->classes, cls);
    int node = new_node(p, N_CLASS);
    p->nodes.items[node].index = (int)p->classes.len - 1;
    p->nodes.items[node].flag = p->fold;
    return node;
}

static bool is_punct(uint32_t c) {
    return c < 0x80 && c > 0x20 && c != 0x7F && !(c >= '0' && c <= '9') &&
           !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z');
}

/*
 * After a backslash at `start`: an escape that stands for one character.
 * Returns false (and fails) for one that doesn't, unless it is a class
 * (\d \w \s and their negations), which `*perl` then names.
 */
static bool char_escape(Parser *p, size_t start, bool in_class, uint32_t *out, char *perl) {
    *perl = '\0';
    if (at_end(p)) {
        fail(p, "the pattern ends with a lone \\");
        return false;
    }
    uint32_t c = next_char(p);
    switch (c) {
    case 'n':
        *out = '\n';
        return true;
    case 't':
        *out = '\t';
        return true;
    case 'r':
        *out = '\r';
        return true;
    case 'f':
        *out = '\f';
        return true;
    case 'v':
        *out = '\v';
        return true;
    case 'a':
        *out = 7;
        return true;
    case 'e':
        *out = 27;
        return true;
    case '0':
        *out = 0;
        return true;
    case 'x':
    case 'u':
        return hex_escape(p, (char)c, start, out);
    case 'd':
    case 'D':
    case 'w':
    case 'W':
    case 's':
    case 'S':
        *perl = (char)c;
        return false;
    case 'p':
    case 'P':
        fail(p, "\\%c at character %zu: Unicode property classes (\\p{L}) aren't supported",
             (char)c, char_at(p, start));
        return false;
    default:
        break;
    }
    if (c >= '1' && c <= '9') {
        fail(p,
             "\\%c at character %zu: backreferences aren't supported (they need backtracking, "
             "which would make matching slow)",
             (char)c, char_at(p, start));
        return false;
    }
    if (is_punct(c)) {
        *out = c;
        return true;
    }
    if (!in_class && (c == 'b' || c == 'B' || c == 'A' || c == 'z')) {
        fail(p, "\\%c at character %zu", (char)c, char_at(p, start)); /* handled by the caller */
        return false;
    }
    if (c < 0x80 && c > 0x20) {
        fail(p, "\\%c at character %zu is not an escape this module knows", (char)c,
             char_at(p, start));
    } else {
        fail(p, "the \\ at character %zu escapes a character that needs no escape",
             char_at(p, start));
    }
    return false;
}

static int parse_class(Parser *p) {
    size_t start = p->pos;
    p->pos++; /* [ */
    bool negate = false;
    if (peek(p) == '^') {
        negate = true;
        p->pos++;
    }
    Ranges r = {0};
    bool first = true;
    while (true) {
        if (at_end(p)) {
            plum_array_free(&r);
            return fail(p, "the [ at character %zu has no closing ]", char_at(p, start));
        }
        if (peek(p) == ']' && !first) {
            p->pos++;
            break;
        }
        first = false;
        size_t item = p->pos;
        uint32_t lo;
        if (peek(p) == '\\') {
            p->pos++;
            char perl;
            if (!char_escape(p, item, true, &lo, &perl)) {
                if (perl == '\0') {
                    plum_array_free(&r);
                    return -1;
                }
                add_perl_class(&r, perl);
                continue;
            }
        } else {
            lo = next_char(p);
        }
        uint32_t hi = lo;
        if (peek(p) == '-' && p->pos + 1 < p->len && p->src[p->pos + 1] != ']') {
            p->pos++;
            size_t at = p->pos;
            if (peek(p) == '\\') {
                p->pos++;
                char perl;
                if (!char_escape(p, at, true, &hi, &perl)) {
                    plum_array_free(&r);
                    if (perl != '\0') {
                        return fail(p, "the range at character %zu ends with \\%c, a class",
                                    char_at(p, item), perl);
                    }
                    return -1;
                }
            } else {
                hi = next_char(p);
            }
            if (hi < lo) {
                plum_array_free(&r);
                return fail(p, "the range %.*s at character %zu goes backwards",
                            (int)(p->pos - item), p->src + item, char_at(p, item));
            }
        }
        add_range(&r, lo, hi);
    }
    return new_class(p, &r, negate);
}

/* A group name, after (?P< or (?<, up to its >. */
static bool group_name(Parser *p, size_t start, int group) {
    size_t from = p->pos;
    while (!at_end(p) && peek(p) != '>') {
        char c = peek(p);
        bool ok = c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (p->pos > from && c >= '0' && c <= '9');
        if (!ok) {
            fail(p,
                 "the group name at character %zu must be letters, digits and _ (and not start "
                 "with a digit)",
                 char_at(p, start));
            return false;
        }
        p->pos++;
    }
    if (at_end(p) || p->pos == from) {
        fail(p, "the group name at character %zu is %s", char_at(p, start),
             at_end(p) ? "missing its >" : "empty");
        return false;
    }
    size_t len = p->pos - from;
    p->pos++; /* > */
    for (size_t i = 0; i < p->names.len; i++) {
        if (p->names.items[i].len == len &&
            memcmp(p->names.items[i].name, p->src + from, len) == 0) {
            fail(p, "two groups are named %.*s", (int)len, p->src + from);
            return false;
        }
    }
    Name name = {plum_strndup(p->src + from, len), len, group};
    plum_array_push(&p->names, name);
    return true;
}

static int parse_alt(Parser *p);

/* After "(?": flags up to ) (they last to the end of the group), or to :
 * (a group without capture, with those flags inside). */
static int parse_flags(Parser *p, size_t start, bool *scoped) {
    bool on = true, any = false;
    while (!at_end(p) && peek(p) != ')' && peek(p) != ':') {
        char c = peek(p);
        p->pos++;
        if (c == '-' && on) {
            on = false;
            continue;
        }
        if (c == 'i') {
            p->fold = on;
        } else if (c == 'm') {
            p->multiline = on;
        } else if (c == 's') {
            p->dotall = on;
        } else if (c == '=' || c == '!' || c == '<') {
            return fail(p,
                        "the group at character %zu is a lookaround, which isn't supported (it "
                        "would make matching slow)",
                        char_at(p, start));
        } else {
            return fail(p,
                        "the group at character %zu has an unknown flag '%c' (the flags are i, "
                        "m and s)",
                        char_at(p, start), c);
        }
        any = true;
    }
    if (at_end(p)) {
        return fail(p, "the ( at character %zu has no closing )", char_at(p, start));
    }
    if (!any && peek(p) == ')') {
        return fail(p, "the group at character %zu, (?), is empty", char_at(p, start));
    }
    *scoped = peek(p) == ':';
    p->pos++;
    return 0;
}

static int parse_group(Parser *p) {
    size_t start = p->pos;
    p->pos++; /* ( */
    if (++p->depth > MAX_NESTING) {
        return fail(p, "the pattern nests groups more than %d deep", MAX_NESTING);
    }
    int group = -1;
    bool fold = p->fold, multiline = p->multiline, dotall = p->dotall;
    if (peek(p) == '?') {
        p->pos++;
        if (peek(p) == ':') {
            p->pos++;
        } else if (peek(p) == 'P' || (peek(p) == '<' && p->pos + 1 < p->len &&
                                      p->src[p->pos + 1] != '=' && p->src[p->pos + 1] != '!')) {
            if (peek(p) == 'P') {
                p->pos++;
                if (peek(p) != '<') {
                    return fail(p,
                                "the group at character %zu: (?P must be followed by <name> "
                                "(named backreferences aren't supported)",
                                char_at(p, start));
                }
            }
            p->pos++; /* < */
            group = ++p->groups;
            if (!group_name(p, start, group)) {
                return -1;
            }
        } else {
            bool scoped = false;
            if (parse_flags(p, start, &scoped) < 0) {
                return -1;
            }
            if (!scoped) { /* (?i): the flags hold to the end of the enclosing group */
                p->depth--;
                return new_node(p, N_EMPTY);
            }
        }
    } else {
        group = ++p->groups;
    }
    int inner = parse_alt(p);
    if (inner < 0) {
        return -1;
    }
    if (peek(p) != ')') {
        return fail(p, "the ( at character %zu has no closing )", char_at(p, start));
    }
    p->pos++;
    p->depth--;
    p->fold = fold;
    p->multiline = multiline;
    p->dotall = dotall;
    if (group < 0) {
        return inner;
    }
    int node = new_node(p, N_GROUP);
    p->nodes.items[node].a = inner;
    p->nodes.items[node].index = group;
    return node;
}

static int assertion(Parser *p, AssertKind kind) {
    int node = new_node(p, N_ASSERT);
    p->nodes.items[node].index = (int)kind;
    return node;
}

static int literal(Parser *p, uint32_t c) {
    int node = new_node(p, N_CHAR);
    bool fold = p->fold && (plum_unicode_fold(c) != c || plum_unicode_upper(c) != c);
    p->nodes.items[node].c = fold ? plum_unicode_fold(c) : c;
    p->nodes.items[node].flag = fold;
    return node;
}

static int parse_atom(Parser *p) {
    size_t start = p->pos;
    char c = peek(p);
    switch (c) {
    case '(':
        return parse_group(p);
    case '[':
        return parse_class(p);
    case '.': {
        p->pos++;
        int node = new_node(p, N_ANY);
        p->nodes.items[node].flag = p->dotall;
        return node;
    }
    case '^':
        p->pos++;
        return assertion(p, p->multiline ? A_LINE_START : A_TEXT_START);
    case '$':
        p->pos++;
        return assertion(p, p->multiline ? A_LINE_END : A_TEXT_END);
    case '*':
    case '+':
    case '?':
        return fail(p, "the %c at character %zu has nothing before it to repeat", c,
                    char_at(p, start));
    case '\\': {
        p->pos++;
        char e = peek(p);
        if (e == 'b' || e == 'B' || e == 'A' || e == 'z') {
            p->pos++;
            return assertion(p, e == 'b'   ? A_WORD
                                : e == 'B' ? A_NOT_WORD
                                : e == 'A' ? A_TEXT_START
                                           : A_TEXT_END);
        }
        uint32_t ch;
        char perl;
        if (!char_escape(p, start, false, &ch, &perl)) {
            if (perl == '\0') {
                return -1;
            }
            Ranges r = {0};
            add_perl_class(&r, perl);
            return new_class(p, &r, false);
        }
        return literal(p, ch);
    }
    default:
        return literal(p, next_char(p));
    }
}

/* A number of at most MAX_REPEAT, or -1 (with p->pos unmoved) if none. */
static int repeat_count(Parser *p) {
    size_t from = p->pos;
    long v = 0;
    while (!at_end(p) && peek(p) >= '0' && peek(p) <= '9') {
        if (v <= MAX_REPEAT) {
            v = v * 10 + (peek(p) - '0');
        }
        p->pos++;
    }
    return p->pos == from ? -1 : (int)(v > MAX_REPEAT ? MAX_REPEAT + 1 : v);
}

/* After an atom: {n}, {n,} or {n,m}, as min and max; false (nothing read)
 * if the { doesn't start one, and it is then a plain {. */
static bool brace_repeat(Parser *p, int *min, int *max) {
    size_t from = p->pos;
    p->pos++;
    int lo = repeat_count(p), hi = lo;
    if (lo >= 0 && peek(p) == ',') {
        p->pos++;
        hi = repeat_count(p);
    }
    if (lo < 0 || peek(p) != '}') {
        p->pos = from;
        return false;
    }
    p->pos++;
    *min = lo;
    *max = hi;
    return true;
}

static bool is_repeat(Parser *p) {
    char c = peek(p);
    if (c == '*' || c == '+' || c == '?') {
        return true;
    }
    int lo, hi;
    size_t at = p->pos;
    if (c == '{' && brace_repeat(p, &lo, &hi)) {
        p->pos = at;
        return true;
    }
    return false;
}

static int parse_repeat(Parser *p) {
    int atom = parse_atom(p);
    if (atom < 0 || !is_repeat(p)) {
        return atom;
    }
    size_t start = p->pos;
    int min = 0, max = -1;
    char c = peek(p);
    if (c == '{') {
        brace_repeat(p, &min, &max);
        if (min > MAX_REPEAT || max > MAX_REPEAT) {
            return fail(p, "the repetition at character %zu counts past %d", char_at(p, start),
                        MAX_REPEAT);
        }
        if (max >= 0 && max < min) {
            return fail(p, "the repetition at character %zu has its maximum below its minimum",
                        char_at(p, start));
        }
    } else {
        p->pos++;
        min = c == '+' ? 1 : 0;
        max = c == '?' ? 1 : -1;
    }
    bool greedy = true;
    if (peek(p) == '?') {
        greedy = false;
        p->pos++;
    }
    if (is_repeat(p)) {
        return fail(p,
                    "the repetition at character %zu is repeated again; put the first in a group, "
                    "like (?:a*)+",
                    char_at(p, p->pos));
    }
    int node = new_node(p, N_REPEAT);
    Node *r = &p->nodes.items[node];
    r->a = atom;
    r->min = min;
    r->max = max;
    r->flag = greedy;
    return node;
}

/* A chain of `kind` nodes over items (right-leaning, so compiling it is a
 * loop, not a recursion as deep as the pattern is long). */
static int chain(Parser *p, NodeKind kind, const int *items, size_t count) {
    if (count == 0) {
        return new_node(p, N_EMPTY);
    }
    int node = items[count - 1];
    for (size_t i = count - 1; i > 0; i--) {
        int pair = new_node(p, kind);
        p->nodes.items[pair].a = items[i - 1];
        p->nodes.items[pair].b = node;
        node = pair;
    }
    return node;
}

static int parse_concat(Parser *p) {
    PLUM_ARRAY(int) items = {0};
    while (!at_end(p) && peek(p) != '|' && peek(p) != ')') {
        int item = parse_repeat(p);
        if (item < 0) {
            plum_array_free(&items);
            return -1;
        }
        plum_array_push(&items, item);
    }
    int node = chain(p, N_CAT, items.items, items.len);
    plum_array_free(&items);
    return node;
}

static int parse_alt(Parser *p) {
    PLUM_ARRAY(int) items = {0};
    while (true) {
        int item = parse_concat(p);
        if (item < 0) {
            plum_array_free(&items);
            return -1;
        }
        plum_array_push(&items, item);
        if (peek(p) != '|') {
            break;
        }
        p->pos++;
    }
    int node = chain(p, N_ALT, items.items, items.len);
    plum_array_free(&items);
    return node;
}

/* ------------------------------------------------------------------ */
/* Compiling                                                           */
/* ------------------------------------------------------------------ */

typedef struct Compiler {
    const Node *nodes;
    PLUM_ARRAY(Inst) code;
    bool too_big;
} Compiler;

static int emit(Compiler *c, Op op, int x, int y) {
    if (c->code.len >= PLUM_REGEX_MAX_PROGRAM) {
        c->too_big = true;
        return 0;
    }
    Inst inst = {(uint8_t)op, false, 0, x, y};
    plum_array_push(&c->code, inst);
    return (int)c->code.len - 1;
}

static void emit_node(Compiler *c, int index) {
    while (!c->too_big) {
        const Node *node = &c->nodes[index];
        switch (node->kind) {
        case N_EMPTY:
            return;
        case N_CHAR: {
            int at = emit(c, I_CHAR, 0, 0);
            if (!c->too_big) {
                c->code.items[at].c = node->c;
                c->code.items[at].fold = node->flag;
            }
            return;
        }
        case N_ANY:
            emit(c, node->flag ? I_ANY : I_ANY_NL, 0, 0);
            return;
        case N_CLASS: {
            int at = emit(c, I_CLASS, node->index, 0);
            if (!c->too_big) {
                c->code.items[at].fold = node->flag;
            }
            return;
        }
        case N_ASSERT:
            emit(c, I_ASSERT, node->index, 0);
            return;
        case N_GROUP:
            emit(c, I_SAVE, node->index * 2, 0);
            emit_node(c, node->a);
            emit(c, I_SAVE, node->index * 2 + 1, 0);
            return;
        case N_CAT:
            emit_node(c, node->a);
            index = node->b; /* the rest, without recursing */
            continue;
        case N_ALT: {
            /* split L1, L2; L1: a; jmp end; L2: b (itself maybe an ALT) ... */
            int split = emit(c, I_SPLIT, 0, 0);
            emit_node(c, node->a);
            int jump = emit(c, I_JMP, 0, 0);
            if (c->too_big) {
                return;
            }
            c->code.items[split].x = split + 1;
            c->code.items[split].y = (int)c->code.len;
            emit_node(c, node->b);
            if (!c->too_big) {
                c->code.items[jump].x = (int)c->code.len;
            }
            return;
        }
        case N_REPEAT: {
            bool greedy = node->flag;
            int min = node->min, max = node->max;
            if (max < 0) {
                /* a+ is "loop: a; split loop, next", and a* is (?:a+)?: "split
                 * loop, end; loop: a; split loop, end". Written so, rather than
                 * as one loop with a jump back, an iteration that matches
                 * nothing ends the loop with the priority it had, as in Perl:
                 * (|a)* matches "" in "aa", like (|a)+. */
                int skip = -1;
                if (min == 0) {
                    skip = emit(c, I_SPLIT, 0, 0);
                }
                for (int i = 0; i < min - 1 && !c->too_big; i++) {
                    emit_node(c, node->a);
                }
                int loop = (int)c->code.len;
                emit_node(c, node->a);
                int split = emit(c, I_SPLIT, 0, 0);
                if (!c->too_big) {
                    int next = (int)c->code.len;
                    c->code.items[split].x = greedy ? loop : next;
                    c->code.items[split].y = greedy ? next : loop;
                    if (skip >= 0) {
                        c->code.items[skip].x = greedy ? loop : next;
                        c->code.items[skip].y = greedy ? next : loop;
                    }
                }
                return;
            }
            for (int i = 0; i < min && !c->too_big; i++) {
                emit_node(c, node->a);
            }
            /* The optional ones: split body, end; body: a; split ...; end: */
            PLUM_ARRAY(int) splits = {0};
            for (int i = min; i < max && !c->too_big; i++) {
                plum_array_push(&splits, emit(c, I_SPLIT, 0, 0));
                emit_node(c, node->a);
            }
            if (!c->too_big) {
                int end = (int)c->code.len;
                for (size_t i = 0; i < splits.len; i++) {
                    Inst *s = &c->code.items[splits.items[i]];
                    int body = splits.items[i] + 1;
                    s->x = greedy ? body : end;
                    s->y = greedy ? end : body;
                }
            }
            plum_array_free(&splits);
            return;
        }
        }
        return;
    }
}

/*
 * Compile `pattern`; NULL with the reason in `error` if it isn't valid.
 * With `full`, the program matches only the whole text.
 */
static Regex *rx_compile(const char *pattern, size_t len, bool full, char *error,
                         size_t error_size) {
    Parser p = {0};
    p.src = pattern;
    p.len = len;
    int root = parse_alt(&p);
    if (root >= 0 && !at_end(&p)) {
        fail(&p, "the ) at character %zu closes no group", char_at(&p, p.pos));
        root = -1;
    }
    Regex *re = NULL;
    if (root >= 0) {
        Compiler c = {p.nodes.items, {0}, false};
        emit(&c, I_SAVE, 0, 0);
        emit_node(&c, root);
        if (full) {
            emit(&c, I_ASSERT, A_TEXT_END, 0);
        }
        emit(&c, I_SAVE, 1, 0);
        emit(&c, I_MATCH, 0, 0);
        size_t slots = (size_t)(p.groups + 1) * 2;
        if (c.too_big || c.code.len * slots > MAX_SLOTS_TIMES_PROGRAM) {
            fail(&p,
                 "the pattern is too big (once its repetitions are written out, at most %d "
                 "steps, fewer with many groups)",
                 PLUM_REGEX_MAX_PROGRAM);
            plum_array_free(&c.code);
        } else {
            re = plum_alloc_zeroed(1, sizeof *re);
            re->pattern = plum_strndup(pattern, len);
            re->pattern_len = len;
            re->full = full;
            re->code = c.code.items;
            re->len = c.code.len;
            re->groups = p.groups + 1;
            for (size_t i = 0; i < re->len; i++) {
                re->folds = re->folds || re->code[i].fold;
            }
        }
    }
    if (re != NULL) {
        re->classes = p.classes.items;
        re->class_count = p.classes.len;
        re->names = p.names.items;
        re->name_count = p.names.len;
    } else {
        snprintf(error, error_size, "%s", p.error);
        for (size_t i = 0; i < p.classes.len; i++) {
            plum_free(p.classes.items[i].ranges);
        }
        for (size_t i = 0; i < p.names.len; i++) {
            plum_free(p.names.items[i].name);
        }
        plum_array_free(&p.classes);
        plum_array_free(&p.names);
    }
    plum_array_free(&p.nodes);
    return re;
}

/* ------------------------------------------------------------------ */
/* Running: the Pike VM                                                */
/* ------------------------------------------------------------------ */

#define NONE_CHAR UINT32_MAX /* before the start, or past the end */

typedef struct Entry {
    int pc;
    int slot; /* >= 0: restore cur[slot] to old, instead of following pc */
    size_t old;
} Entry;

typedef struct List {
    int *pcs;
    size_t *caps; /* nslots for each thread */
    size_t len;
} List;

typedef struct Vm {
    const Regex *re;
    const char *text;
    size_t text_len;
    size_t nslots;
    List lists[2];
    size_t *mark; /* the step in which each instruction was last reached */
    size_t gen;
    Entry *stack;
    size_t *cur;
    bool any_match; /* stop at the first match found, not the leftmost-first one */
} Vm;

static void vm_init(Vm *vm, const Regex *re, const char *text, size_t len, size_t nslots) {
    memset(vm, 0, sizeof *vm);
    vm->re = re;
    vm->text = text;
    vm->text_len = len;
    vm->nslots = nslots;
    for (int i = 0; i < 2; i++) {
        vm->lists[i].pcs = plum_alloc(re->len * sizeof(int));
        vm->lists[i].caps = plum_alloc(plum_mul_size(re->len, nslots * sizeof(size_t)) + 1);
    }
    vm->mark = plum_alloc_zeroed(re->len, sizeof(size_t));
    vm->stack = plum_alloc(plum_mul_size(re->len * 2 + 2, sizeof(Entry)));
    vm->cur = plum_alloc(nslots * sizeof(size_t) + 1);
}

static void vm_free(Vm *vm) {
    for (int i = 0; i < 2; i++) {
        plum_free(vm->lists[i].pcs);
        plum_free(vm->lists[i].caps);
    }
    plum_free(vm->mark);
    plum_free(vm->stack);
    plum_free(vm->cur);
}

static bool is_word(uint32_t c) {
    return c != NONE_CHAR && (c == '_' || plum_unicode_is_letter(c) || plum_unicode_is_digit(c));
}

static bool assert_holds(AssertKind kind, uint32_t before, uint32_t after) {
    switch (kind) {
    case A_TEXT_START:
        return before == NONE_CHAR;
    case A_TEXT_END:
        return after == NONE_CHAR;
    case A_LINE_START:
        return before == NONE_CHAR || before == '\n';
    case A_LINE_END:
        return after == NONE_CHAR || after == '\n';
    case A_WORD:
        return is_word(before) != is_word(after);
    case A_NOT_WORD:
        return is_word(before) == is_word(after);
    }
    return false;
}

/* Add the thread at `pc0` with captures `caps` to `list`, following jumps,
 * splits, saves and assertions at text position `pos` (between the
 * characters `before` and `after`). */
static void add_thread(Vm *vm, List *list, int pc0, const size_t *caps, size_t pos, uint32_t before,
                       uint32_t after) {
    const Inst *code = vm->re->code;
    size_t nslots = vm->nslots;
    memcpy(vm->cur, caps, nslots * sizeof(size_t));
    size_t top = 0;
    vm->stack[top++] = (Entry){pc0, -1, 0};
    while (top > 0) {
        Entry e = vm->stack[--top];
        if (e.slot >= 0) {
            vm->cur[e.slot] = e.old;
            continue;
        }
        int pc = e.pc;
        if (vm->mark[pc] == vm->gen) {
            continue;
        }
        vm->mark[pc] = vm->gen;
        const Inst *in = &code[pc];
        switch ((Op)in->op) {
        case I_JMP:
            vm->stack[top++] = (Entry){in->x, -1, 0};
            break;
        case I_SPLIT:
            vm->stack[top++] = (Entry){in->y, -1, 0};
            vm->stack[top++] = (Entry){in->x, -1, 0};
            break;
        case I_SAVE:
            if ((size_t)in->x < nslots) {
                vm->stack[top++] = (Entry){0, in->x, vm->cur[in->x]};
                vm->cur[in->x] = pos;
            }
            vm->stack[top++] = (Entry){pc + 1, -1, 0};
            break;
        case I_ASSERT:
            if (assert_holds((AssertKind)in->x, before, after)) {
                vm->stack[top++] = (Entry){pc + 1, -1, 0};
            }
            break;
        default:
            list->pcs[list->len] = pc;
            memcpy(list->caps + list->len * nslots, vm->cur, nslots * sizeof(size_t));
            list->len++;
            break;
        }
    }
}

static bool class_has(const Class *cls, uint32_t c, uint32_t folded) {
    bool in = plum_unicode_in(cls->ranges, cls->count, c) ||
              (cls->fold && folded != c && plum_unicode_in(cls->ranges, cls->count, folded));
    return in != cls->negate;
}

/* The character at pos (NONE_CHAR at the end) and its length. */
static uint32_t char_at_pos(const Vm *vm, size_t pos, size_t *len) {
    if (pos >= vm->text_len) {
        *len = 0;
        return NONE_CHAR;
    }
    uint32_t c;
    *len = plum_unicode_decode(vm->text + pos, vm->text_len - pos, &c);
    return c;
}

/*
 * Search from byte `from` for the leftmost-first match: true, with the
 * capture positions in caps[0..nslots) (UNSET for a group that didn't take
 * part). With `anchored`, only a match that starts at `from` counts.
 */
static bool vm_search(Vm *vm, size_t from, bool anchored, size_t *caps) {
    const Regex *re = vm->re;
    size_t nslots = vm->nslots;
    List *clist = &vm->lists[0], *nlist = &vm->lists[1];
    clist->len = nlist->len = 0;
    bool matched = false;
    size_t sp = from;
    uint32_t before = NONE_CHAR;
    if (from > 0) {
        size_t back = plum_unicode_back(vm->text, from), len;
        before = char_at_pos(vm, back, &len);
    }
    size_t clen;
    uint32_t c = char_at_pos(vm, sp, &clen);
    vm->gen++; /* the step at `from` */
    while (true) {
        if (!matched && (!anchored || sp == from)) {
            /* A thread starting here, with the lowest priority. caps is
             * scratch until a match is found. */
            for (size_t i = 0; i < nslots; i++) {
                caps[i] = UNSET;
            }
            add_thread(vm, clist, 0, caps, sp, before, c);
        }
        if (clist->len == 0 && (matched || anchored || c == NONE_CHAR)) {
            break; /* no thread left, and none will start */
        }
        size_t nlen;
        uint32_t next = char_at_pos(vm, sp + clen, &nlen);
        uint32_t folded = re->folds && c != NONE_CHAR ? plum_unicode_fold(c) : c;
        vm->gen++;
        for (size_t i = 0; i < clist->len; i++) {
            int pc = clist->pcs[i];
            const size_t *tcaps = clist->caps + i * nslots;
            const Inst *in = &re->code[pc];
            bool step = false;
            switch ((Op)in->op) {
            case I_MATCH:
                matched = true;
                memcpy(caps, tcaps, nslots * sizeof(size_t));
                if (vm->any_match) {
                    return true;
                }
                i = clist->len; /* the threads after this one have lower priority: cut */
                continue;
            case I_CHAR:
                step = c != NONE_CHAR && (in->fold ? folded : c) == in->c;
                break;
            case I_ANY:
                step = c != NONE_CHAR;
                break;
            case I_ANY_NL:
                step = c != NONE_CHAR && c != '\n';
                break;
            case I_CLASS:
                step = c != NONE_CHAR && class_has(&re->classes[in->x], c, folded);
                break;
            default:
                break;
            }
            if (step) {
                add_thread(vm, nlist, pc + 1, tcaps, sp + clen, c, next);
            }
        }
        List *t = clist;
        clist = nlist;
        nlist = t;
        nlist->len = 0;
        if (c == NONE_CHAR) {
            break;
        }
        before = c;
        sp += clen;
        c = next;
        clen = nlen;
    }
    return matched;
}

/* ------------------------------------------------------------------ */
/* The cache of compiled patterns                                      */
/* ------------------------------------------------------------------ */

typedef struct Cache {
    Regex *items[CACHE_SIZE];
    size_t next; /* the one to replace next */
} Cache;

static const char cache_key = 0;

static void cache_free(void *data) {
    Cache *cache = data;
    for (size_t i = 0; i < CACHE_SIZE; i++) {
        rx_free(cache->items[i]);
    }
    plum_free(cache);
}

/* The compiled `pattern`, or NULL after throwing ValueError. */
static const Regex *regex_of(PlumNative *n, const char *who, PlumValue pattern, bool full) {
    const PlumString *s = plum_as_string(pattern);
    void **slot = plum_native_program_data(n, &cache_key, cache_free);
    if (*slot == NULL) {
        *slot = plum_alloc_zeroed(1, sizeof(Cache));
    }
    Cache *cache = *slot;
    for (size_t i = 0; i < CACHE_SIZE; i++) {
        Regex *re = cache->items[i];
        if (re != NULL && re->full == full && re->pattern_len == s->len &&
            memcmp(re->pattern, s->chars, s->len) == 0) {
            return re;
        }
    }
    char error[200];
    Regex *re = rx_compile(s->chars, s->len, full, error, sizeof error);
    if (re == NULL) {
        bool cut = s->len > 60;
        plum_native_throw(n, PLUM_ERROR_VALUE, "regex.%s: bad pattern \"%.*s%s\": %s", who,
                          cut ? 57 : (int)s->len, s->chars, cut ? "..." : "", error);
        return NULL;
    }
    rx_free(cache->items[cache->next]);
    cache->items[cache->next] = re;
    cache->next = (cache->next + 1) % CACHE_SIZE;
    return re;
}

/* ------------------------------------------------------------------ */
/* The functions                                                       */
/* ------------------------------------------------------------------ */

/* Every match in turn, the way find_all, replace and split see them: after
 * an empty match the search moves on a character, and an empty match right
 * where the last match ended doesn't count. */
typedef struct Matches {
    Vm vm;
    size_t pos;
    size_t prev_end; /* UNSET before the first */
    bool done;
} Matches;

static bool next_match(Matches *m, size_t *caps) {
    Vm *vm = &m->vm;
    while (!m->done && m->pos <= vm->text_len) {
        if (!vm_search(vm, m->pos, false, caps)) {
            m->done = true;
            return false;
        }
        size_t start = caps[0], end = caps[1];
        bool accept = true;
        if (end == start) {
            accept = start != m->prev_end;
            if (start >= vm->text_len) {
                m->done = true;
            } else {
                size_t len;
                char_at_pos(vm, start, &len);
                m->pos = start + len;
            }
        } else {
            m->pos = end;
        }
        m->prev_end = end;
        if (accept) {
            return true;
        }
    }
    m->done = true;
    return false;
}

static PlumValue slice(const char *text, size_t start, size_t end) {
    return start == UNSET || end == UNSET ? plum_str_value("", 0)
                                          : plum_str_value(text + start, end - start);
}

/* The groups of a match as a map: "0" the whole, "1" and on, and the names. */
static PlumValue groups_map(PlumNative *n, const Regex *re, const char *text, const size_t *caps) {
    struct PlumTable *map = plum_native_new_map(n);
    for (int g = 0; g < re->groups; g++) {
        char key[16];
        int len = snprintf(key, sizeof key, "%d", g);
        plum_table_put(map, plum_str_value(key, (size_t)len),
                       slice(text, caps[g * 2], caps[g * 2 + 1]));
    }
    for (size_t i = 0; i < re->name_count; i++) {
        int g = re->names[i].group;
        plum_table_put(map, plum_str_value(re->names[i].name, re->names[i].len),
                       slice(text, caps[g * 2], caps[g * 2 + 1]));
    }
    return plum_obj(&map->obj);
}

/* match and search: the groups of one match, or none. */
static bool one_match(PlumNative *n, const char *who, const PlumValue *args, bool full,
                      PlumValue *result) {
    const Regex *re = regex_of(n, who, args[0], full);
    if (re == NULL) {
        return false;
    }
    const PlumString *text = plum_as_string(args[1]);
    size_t nslots = (size_t)re->groups * 2;
    size_t *caps = plum_alloc(nslots * sizeof(size_t));
    Vm vm;
    vm_init(&vm, re, text->chars, text->len, nslots);
    bool found = vm_search(&vm, 0, full, caps);
    *result = found ? groups_map(n, re, text->chars, caps) : plum_none();
    vm_free(&vm);
    plum_free(caps);
    return true;
}

static bool rx_full_match(ARGS) {
    (void)argc;
    return one_match(n, "full_match", args, true, result);
}

static bool rx_search(ARGS) {
    (void)argc;
    return one_match(n, "search", args, false, result);
}

static bool rx_contains(ARGS) {
    (void)argc;
    const Regex *re = regex_of(n, "contains", args[0], false);
    if (re == NULL) {
        return false;
    }
    const PlumString *text = plum_as_string(args[1]);
    size_t caps[2];
    Vm vm;
    vm_init(&vm, re, text->chars, text->len, 2);
    vm.any_match = true;
    *result = plum_bool(vm_search(&vm, 0, false, caps));
    vm_free(&vm);
    return true;
}

/* find_all, and search_all with the groups. */
static bool all_matches(PlumNative *n, const char *who, const PlumValue *args, bool groups,
                        PlumValue *result) {
    const Regex *re = regex_of(n, who, args[0], false);
    if (re == NULL) {
        return false;
    }
    const PlumString *text = plum_as_string(args[1]);
    size_t nslots = groups ? (size_t)re->groups * 2 : 2;
    size_t *caps = plum_alloc(nslots * sizeof(size_t));
    Matches m = {{0}, 0, UNSET, false};
    vm_init(&m.vm, re, text->chars, text->len, nslots);
    PlumList *out = plum_list_new(0);
    while (next_match(&m, caps)) {
        if (out->len >= PLUM_MAX_LIST) {
            vm_free(&m.vm);
            plum_free(caps);
            plum_release(plum_obj(&out->obj));
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "regex.%s: more than %zu matches, the most a list can hold",
                                     who, PLUM_MAX_LIST);
        }
        plum_list_push(out, groups ? groups_map(n, re, text->chars, caps)
                                   : slice(text->chars, caps[0], caps[1]));
    }
    vm_free(&m.vm);
    plum_free(caps);
    *result = plum_obj(&out->obj);
    return true;
}

static bool rx_find_all(ARGS) {
    (void)argc;
    return all_matches(n, "find_all", args, false, result);
}

static bool rx_search_all(ARGS) {
    (void)argc;
    return all_matches(n, "search_all", args, true, result);
}

/* A part of a replacement: text as it is, or a group's text. */
typedef struct Part {
    size_t start, len; /* in the replacement, when group < 0 */
    int group;
} Part;

typedef PLUM_ARRAY(Part) Parts;

/* Parse a replacement: $1, ${1}, ${name}, and $$ for a $. */
static bool parse_replacement(PlumNative *n, const Regex *re, const PlumString *with,
                              Parts *parts) {
    const char *s = with->chars;
    size_t len = with->len, i = 0, lit = 0;
    while (i < len) {
        if (s[i] != '$') {
            i++;
            continue;
        }
        if (i > lit) {
            plum_array_push(parts, ((Part){lit, i - lit, -1}));
        }
        size_t at = i++;
        if (i < len && s[i] == '$') {
            plum_array_push(parts, ((Part){i, 1, -1}));
            lit = ++i;
            continue;
        }
        const char *name = NULL;
        size_t name_len = 0;
        if (i < len && s[i] >= '0' && s[i] <= '9') {
            name = s + i;
            while (i < len && s[i] >= '0' && s[i] <= '9') {
                i++;
            }
            name_len = (size_t)(s + i - name);
        } else if (i < len && s[i] == '{') {
            name = s + ++i;
            while (i < len && s[i] != '}') {
                i++;
            }
            if (i >= len) {
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "regex.replace: the ${ at character %zu of the "
                                         "replacement has no closing }",
                                         plum_utf8_length(s, at) + 1);
            }
            name_len = (size_t)(s + i - name);
            i++;
        } else {
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "regex.replace: the $ at character %zu of the replacement "
                                     "must be followed by a group number, {name}, or $ for a $",
                                     plum_utf8_length(s, at) + 1);
        }
        int group = -1;
        if (name_len > 0 && name[0] >= '0' && name[0] <= '9') {
            long v = 0;
            size_t k = 0;
            for (; k < name_len && name[k] >= '0' && name[k] <= '9' && v < 100000; k++) {
                v = v * 10 + (name[k] - '0');
            }
            if (k == name_len && v < re->groups) {
                group = (int)v;
            }
        } else {
            for (size_t k = 0; k < re->name_count; k++) {
                if (re->names[k].len == name_len &&
                    memcmp(re->names[k].name, name, name_len) == 0) {
                    group = re->names[k].group;
                }
            }
        }
        if (group < 0) {
            bool cut = name_len > 40;
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "regex.replace: the replacement refers to group %.*s%s, which "
                                     "the pattern doesn't have (it has %d)",
                                     cut ? 40 : (int)name_len, name, cut ? "..." : "",
                                     re->groups - 1);
        }
        plum_array_push(parts, ((Part){0, 0, group}));
        lit = i;
    }
    if (len > lit) {
        plum_array_push(parts, ((Part){lit, len - lit, -1}));
    }
    return true;
}

static bool put(PlumNative *n, Buf *b, const char *s, size_t len) {
    if (len > PLUM_MAX_STRING - b->len) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "regex.replace: the result would be longer than %zu bytes, the "
                                 "most a str can hold",
                                 PLUM_MAX_STRING);
    }
    if (len > 0) {
        plum_array_reserve(b, len);
        memcpy(b->items + b->len, s, len);
        b->len += len;
    }
    return true;
}

static bool rx_replace(ARGS) {
    (void)argc;
    const Regex *re = regex_of(n, "replace", args[0], false);
    if (re == NULL) {
        return false;
    }
    const PlumString *text = plum_as_string(args[1]);
    const PlumString *with = plum_as_string(args[2]);
    Parts parts = {0};
    if (!parse_replacement(n, re, with, &parts)) {
        plum_array_free(&parts);
        return false;
    }
    size_t nslots = (size_t)re->groups * 2;
    size_t *caps = plum_alloc(nslots * sizeof(size_t));
    Matches m = {{0}, 0, UNSET, false};
    vm_init(&m.vm, re, text->chars, text->len, nslots);
    Buf b = {0};
    size_t done = 0; /* the text up to here is in b */
    bool ok = true;
    while (ok && next_match(&m, caps)) {
        ok = put(n, &b, text->chars + done, caps[0] - done);
        for (size_t i = 0; ok && i < parts.len; i++) {
            const Part *part = &parts.items[i];
            if (part->group < 0) {
                ok = put(n, &b, with->chars + part->start, part->len);
            } else {
                size_t s = caps[part->group * 2], e = caps[part->group * 2 + 1];
                ok = s == UNSET || e == UNSET || put(n, &b, text->chars + s, e - s);
            }
        }
        done = caps[1];
    }
    ok = ok && put(n, &b, text->chars + done, text->len - done);
    if (ok) {
        *result = plum_str_value(b.items != NULL ? b.items : "", b.len);
    }
    plum_array_free(&b);
    vm_free(&m.vm);
    plum_free(caps);
    plum_array_free(&parts);
    return ok;
}

static bool rx_split(ARGS) {
    (void)argc;
    const Regex *re = regex_of(n, "split", args[0], false);
    if (re == NULL) {
        return false;
    }
    const PlumString *text = plum_as_string(args[1]);
    PlumList *out = plum_list_new(0);
    if (text->len == 0) {
        plum_list_push(out, plum_str_value("", 0));
        *result = plum_obj(&out->obj);
        return true;
    }
    size_t caps[2];
    Matches m = {{0}, 0, UNSET, false};
    vm_init(&m.vm, re, text->chars, text->len, 2);
    size_t begin = 0, end = 0;
    while (next_match(&m, caps)) {
        end = caps[0];
        if (caps[1] != 0) { /* an empty match at the very start splits nothing off */
            plum_list_push(out, plum_str_value(text->chars + begin, end - begin));
        }
        begin = caps[1];
    }
    if (end != text->len) {
        plum_list_push(out, plum_str_value(text->chars + begin, text->len - begin));
    }
    vm_free(&m.vm);
    *result = plum_obj(&out->obj);
    return true;
}

static bool rx_escape(ARGS) {
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    Buf b = {0};
    for (size_t i = 0; i < s->len; i++) {
        char c = s->chars[i];
        if (strchr("\\.+*?()|[]{}^$#&-~", c) != NULL && c != '\0') {
            if (!put(n, &b, "\\", 1)) {
                plum_array_free(&b);
                return false;
            }
        }
        if (!put(n, &b, &c, 1)) {
            plum_array_free(&b);
            return false;
        }
    }
    *result = plum_str_value(b.items != NULL ? b.items : "", b.len);
    plum_array_free(&b);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"full_match", "(pattern: str, text: str) -> map[str, str]?", rx_full_match,
     "the groups if the whole text matches, else none"},
    {"search", "(pattern: str, text: str) -> map[str, str]?", rx_search,
     "the groups of the first match anywhere in the text, or none"},
    {"contains", "(pattern: str, text: str) -> bool", rx_contains,
     "does the pattern match anywhere in the text?"},
    {"find_all", "(pattern: str, text: str) -> list[str]", rx_find_all,
     "the text of every match, left to right, not overlapping"},
    {"search_all", "(pattern: str, text: str) -> list[map[str, str]]", rx_search_all,
     "the groups of every match, left to right, not overlapping"},
    {"replace", "(pattern: str, text: str, replacement: str) -> str", rx_replace,
     "every match replaced; $1, ${name} and $0 in the replacement are the groups, $$ a $"},
    {"split", "(pattern: str, text: str) -> list[str]", rx_split,
     "the text split around every match"},
    {"escape", "(text: str) -> str", rx_escape,
     "the text with a \\ before every character that means something in a pattern"},
};

const PlumNativeModule plum_module_regex = {
    "regex",   "regular expressions, matched in linear time",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
