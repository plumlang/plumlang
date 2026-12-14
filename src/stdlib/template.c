/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The template module: text and HTML from templates and data.
 *
 *     {{ expr }}               the value, HTML-escaped (unless `| raw`)
 *     {% if expr %} {% elif expr %} {% else %} {% end %}
 *     {% for x in expr %} {% for key, value in expr %} {% else %} {% end %}
 *     {% include "name" %}
 *     {# a comment #}
 *
 * Expressions read the data: names, `.field`, `.0`, `[expr]`, literals,
 * `==` `!=` `<` `<=` `>` `>=` `in`, `not` `and` `or`, and filters
 * (`| upper`, `| join(", ")`). A tag alone on its line takes the line with
 * it; `{%-` and `-%}` take the whitespace before or after.
 *
 * A template is parsed whole before anything is rendered, so a mistake
 * in it is a ParseError with its line and column, from load and check
 * as well as render. Nothing in a template runs code: expressions only
 * read the data.
 */
#include "stdlib/native.h"

#include "orchard/toml.h" /* plum_utf8_valid */
#include "stdlib/platform.h"
#include "util/alloc.h"
#include "util/array.h"
#include "vm/table.h"
#include "vm/text.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

/* How deep blocks may nest in a template, and expressions in a tag. */
#define MAX_BLOCKS     100
#define MAX_EXPR_DEPTH 64
/* How deep includes may nest while rendering, and how much one render
 * may do: a template that includes another twice, which includes another
 * twice, ... can't take forever or fill the memory. */
#define MAX_INCLUDES 32
#define MAX_STEPS    10000000
#define MAX_OUTPUT   (256 * 1024 * 1024)
/* What load reads: how many files, how deep, how large each. */
#define MAX_FILES      10000
#define MAX_DIR_DEPTH  16
#define MAX_FILE_BYTES (16 * 1024 * 1024)

typedef PLUM_ARRAY(char) Buf;

static void put(Buf *b, const char *s, size_t len) {
    if (len == 0) {
        return;
    }
    plum_array_reserve(b, len);
    memcpy(b->items + b->len, s, len);
    b->len += len;
}

static void put_escaped(Buf *b, const char *s, size_t len) {
    size_t from = 0;
    for (size_t i = 0; i < len; i++) {
        const char *rep = NULL;
        switch (s[i]) {
        case '&':
            rep = "&amp;";
            break;
        case '<':
            rep = "&lt;";
            break;
        case '>':
            rep = "&gt;";
            break;
        case '"':
            rep = "&quot;";
            break;
        case '\'':
            rep = "&#39;";
            break;
        default:
            continue;
        }
        put(b, s + from, i - from);
        put(b, rep, strlen(rep));
        from = i + 1;
    }
    put(b, s + from, len - from);
}

static bool is_str(PlumValue v) {
    return plum_is_obj(v, PLUM_OBJ_STRING);
}

static bool is_map(PlumValue v) {
    return plum_is_obj(v, PLUM_OBJ_MAP) && !plum_as_table(v)->is_set;
}

/* ------------------------------------------------------------------ */
/* Templates, parsed                                                   */
/* ------------------------------------------------------------------ */

typedef enum ExprKind {
    E_LIT,    /* value */
    E_NAME,   /* value: the name */
    E_ATTR,   /* a.value: a field (str) or an index (int) */
    E_INDEX,  /* a[b] */
    E_NOT,    /* not a */
    E_AND,    /* a and b */
    E_OR,     /* a or b */
    E_CMP,    /* a op b */
    E_IN,     /* a in b */
    E_FILTER, /* a | filter(args) */
} ExprKind;

typedef enum CmpOp { OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE } CmpOp;

typedef enum Filter {
    F_RAW,
    F_UPPER,
    F_LOWER,
    F_TRIM,
    F_LENGTH,
    F_JOIN,
    F_DEFAULT,
    F_JSON,
    F_URL,
    F_FIRST,
    F_LAST,
} Filter;

static const struct {
    const char *name;
    int args;
} filters[] = {
    [F_RAW] = {"raw", 0},         [F_UPPER] = {"upper", 0},   [F_LOWER] = {"lower", 0},
    [F_TRIM] = {"trim", 0},       [F_LENGTH] = {"length", 0}, [F_JOIN] = {"join", 1},
    [F_DEFAULT] = {"default", 1}, [F_JSON] = {"json", 0},     [F_URL] = {"url", 0},
    [F_FIRST] = {"first", 0},     [F_LAST] = {"last", 0},
};

#define FILTER_COUNT (sizeof filters / sizeof filters[0])

typedef struct Expr Expr;
struct Expr {
    ExprKind kind;
    int op;         /* CmpOp, or Filter */
    size_t at, end; /* where it is in the source */
    Expr *a, *b;    /* b: E_FILTER's argument */
    PlumValue value;
};

typedef enum NodeKind { N_TEXT, N_OUT, N_IF, N_FOR, N_INCLUDE } NodeKind;

typedef struct Node Node;
typedef PLUM_ARRAY(Node *) NodeList;

struct Node {
    NodeKind kind;
    size_t at;         /* the tag, in the source */
    size_t start, len; /* N_TEXT */
    Expr *expr;        /* N_OUT, N_IF's condition, N_FOR's sequence */
    NodeList body;
    NodeList other;       /* N_IF: the else part (an elif is an N_IF in it); N_FOR: its else */
    PlumValue var1, var2; /* N_FOR's names (var2 none without a second) */
    bool uses_loop;       /* N_FOR: does its body read `loop`? */
    PlumValue name;       /* N_INCLUDE */
};

typedef struct Template {
    const char *name;
    const char *src;
    size_t len;
    NodeList body;
    PLUM_ARRAY(Node *) nodes;
    PLUM_ARRAY(Expr *) exprs;
    PLUM_ARRAY(Node *) includes;
} Template;

static void template_free(Template *t) {
    if (t == NULL) {
        return;
    }
    for (size_t i = 0; i < t->nodes.len; i++) {
        Node *node = t->nodes.items[i];
        plum_array_free(&node->body);
        plum_array_free(&node->other);
        plum_release(node->var1);
        plum_release(node->var2);
        plum_release(node->name);
        plum_free(node);
    }
    for (size_t i = 0; i < t->exprs.len; i++) {
        plum_release(t->exprs.items[i]->value);
        plum_free(t->exprs.items[i]);
    }
    plum_array_free(&t->nodes);
    plum_array_free(&t->exprs);
    plum_array_free(&t->includes);
    plum_array_free(&t->body);
    plum_free(t);
}

/* The line (from 1) and column (in characters, from 1) of src[at]. */
static void line_col(const char *src, size_t at, size_t *line, size_t *col) {
    size_t l = 1, c = 1;
    for (size_t i = 0; i < at; i++) {
        if (src[i] == '\n') {
            l++;
            c = 1;
        } else if (((unsigned char)src[i] & 0xC0) != 0x80) {
            c++;
        }
    }
    *line = l;
    *col = c;
}

/* ------------------------------------------------------------------ */
/* Splitting the source into text and tags                             */
/* ------------------------------------------------------------------ */

typedef enum TokKind { T_TEXT, T_OUT, T_BLOCK, T_COMMENT } TokKind;

typedef struct Tok {
    TokKind kind;
    size_t start, end;         /* T_TEXT: the text; a tag: what's inside */
    size_t tag_start, tag_end; /* a tag: from its {{ to past its }} */
    bool trim_before, trim_after;
} Tok;

typedef PLUM_ARRAY(Tok) Toks;

typedef struct Parser {
    PlumNative *n;
    Template *t;
    const char *src;
    size_t len;
    Toks toks;
    size_t ti; /* the next token */
    /* the tokens of the tag being read */
    struct Lex {
        int kind;
        size_t at, end;
    } *lex;
    size_t lex_len, lex_cap, li;
    int depth;               /* of expressions */
    PLUM_ARRAY(Node *) fors; /* the for blocks around what's being read */
} Parser;

PLUM_PRINTF(3, 4)
static bool fail_at(Parser *p, size_t at, const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    size_t line = 0, col = 0;
    line_col(p->src, at, &line, &col);
    return plum_native_throw(p->n, PLUM_ERROR_PARSE, "%s:%zu:%zu: %s", p->t->name, line, col, msg);
}

/* Past the closing `}}` (`%}`, `#}`) of a tag whose inside starts at i,
 * skipping string literals in it; 0 if there's none. */
static size_t find_close(const char *s, size_t len, size_t i, char kind) {
    while (i + 1 < len) {
        char c = s[i];
        if (kind != '#' && (c == '"' || c == '\'')) {
            size_t k = i + 1;
            while (k < len && s[k] != c && s[k] != '\n') {
                k += s[k] == '\\' && k + 1 < len ? 2 : 1;
            }
            /* an unclosed string is reported when the tag is read */
            i = k < len && s[k] == c ? k + 1 : i + 1;
            continue;
        }
        if (c == (kind == '{' ? '}' : kind) && s[i + 1] == '}') {
            return i + 2;
        }
        i++;
    }
    return 0;
}

static bool tokenize(Parser *p) {
    const char *s = p->src;
    size_t len = p->len, at = 0;
    for (;;) {
        size_t i = at;
        while (i + 1 < len &&
               !(s[i] == '{' && (s[i + 1] == '{' || s[i + 1] == '%' || s[i + 1] == '#'))) {
            i++;
        }
        if (i + 1 >= len) {
            i = len;
        }
        Tok text = {T_TEXT, at, i, 0, 0, false, false};
        plum_array_push(&p->toks, text);
        if (i >= len) {
            return true;
        }
        char kind = s[i + 1];
        Tok tag = {
            kind == '{' ? T_OUT : kind == '%' ? T_BLOCK : T_COMMENT, i + 2, 0, i, 0, false, false};
        if (tag.start < len && s[tag.start] == '-') {
            tag.trim_before = true;
            tag.start++;
        }
        size_t close = find_close(s, len, tag.start, kind);
        if (close == 0) {
            return fail_at(p, i, "this %s isn't closed with '%s'",
                           kind == '{'   ? "'{{'"
                           : kind == '%' ? "'{%'"
                                         : "comment",
                           kind == '{'   ? "}}"
                           : kind == '%' ? "%}"
                                         : "#}");
        }
        tag.tag_end = close;
        tag.end = close - 2;
        if (tag.end > tag.start && s[tag.end - 1] == '-') {
            tag.trim_after = true;
            tag.end--;
        }
        plum_array_push(&p->toks, tag);
        at = close;
    }
}

static bool blank(char c) {
    return c == ' ' || c == '\t';
}

static bool space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* A block tag or comment alone on its line takes the line with it; then
 * `{%-` and `-%}` take the whitespace on their side. Tokens alternate:
 * text, tag, text, ..., text. */
static void trim(Parser *p) {
    const char *s = p->src;
    Tok *toks = p->toks.items;
    for (size_t i = 1; i < p->toks.len; i += 2) {
        if (toks[i].kind == T_OUT) {
            continue;
        }
        Tok *prev = &toks[i - 1], *next = &toks[i + 1];
        size_t b = prev->end;
        while (b > prev->start && blank(s[b - 1])) {
            b--;
        }
        /* (s[b - 1] is before this text only when a tag on the line
         * before took the line break) */
        if (b > 0 && s[b - 1] != '\n') {
            continue;
        }
        size_t a = next->start;
        while (a < next->end && blank(s[a])) {
            a++;
        }
        size_t eol = 0;
        if (a == p->len) {
            eol = 0;
        } else if (a < next->end && s[a] == '\n') {
            eol = 1;
        } else if (a + 1 < next->end && s[a] == '\r' && s[a + 1] == '\n') {
            eol = 2;
        } else {
            continue;
        }
        prev->end = b;
        next->start = a + eol;
    }
    for (size_t i = 1; i < p->toks.len; i += 2) {
        Tok *prev = &toks[i - 1], *next = &toks[i + 1];
        if (toks[i].trim_before) {
            while (prev->end > prev->start && space(s[prev->end - 1])) {
                prev->end--;
            }
        }
        if (toks[i].trim_after) {
            while (next->start < next->end && space(s[next->start])) {
                next->start++;
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Expressions                                                         */
/* ------------------------------------------------------------------ */

enum { L_END, L_NAME, L_STR, L_INT, L_FLOAT, L_OP };

static bool name_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool name_char(char c) {
    return name_start(c) || (c >= '0' && c <= '9');
}

static bool digit(char c) {
    return c >= '0' && c <= '9';
}

static void lex_push(Parser *p, int kind, size_t at, size_t end) {
    if (p->lex_len == p->lex_cap) {
        p->lex_cap = p->lex_cap == 0 ? 16 : p->lex_cap * 2;
        p->lex = plum_realloc(p->lex, p->lex_cap * sizeof *p->lex);
    }
    p->lex[p->lex_len].kind = kind;
    p->lex[p->lex_len].at = at;
    p->lex[p->lex_len].end = end;
    p->lex_len++;
}

/* The tokens of a tag's inside, src[start, end). */
static bool lex_tag(Parser *p, size_t start, size_t end) {
    const char *s = p->src;
    p->lex_len = 0;
    p->li = 0;
    size_t i = start;
    while (i < end) {
        char c = s[i];
        if (space(c)) {
            i++;
            continue;
        }
        size_t from = i;
        bool after_dot = p->lex_len > 0 && p->lex[p->lex_len - 1].kind == L_OP &&
                         s[p->lex[p->lex_len - 1].at] == '.';
        if (name_start(c)) {
            while (i < end && name_char(s[i])) {
                i++;
            }
            lex_push(p, L_NAME, from, i);
        } else if (digit(c)) {
            while (i < end && digit(s[i])) {
                i++;
            }
            int kind = L_INT;
            if (!after_dot && i + 1 < end && s[i] == '.' && digit(s[i + 1])) {
                i++;
                while (i < end && digit(s[i])) {
                    i++;
                }
                kind = L_FLOAT;
            }
            lex_push(p, kind, from, i);
        } else if (c == '"' || c == '\'') {
            i++;
            while (i < end && s[i] != c && s[i] != '\n') {
                i += s[i] == '\\' && i + 1 < end ? 2 : 1;
            }
            if (i >= end || s[i] != c) {
                return fail_at(p, from, "this string isn't closed");
            }
            i++;
            lex_push(p, L_STR, from, i);
        } else if ((c == '=' || c == '!' || c == '<' || c == '>') && i + 1 < end &&
                   s[i + 1] == '=') {
            i += 2;
            lex_push(p, L_OP, from, i);
        } else if (strchr("<>|.,()[]-", c) != NULL) {
            i++;
            lex_push(p, L_OP, from, i);
        } else if (c == '=') {
            return fail_at(p, from, "'=' compares nothing; write '==' to compare");
        } else {
            return fail_at(p, from, "'%c' doesn't belong in a template expression", c);
        }
    }
    lex_push(p, L_END, end, end);
    return true;
}

static struct Lex *peek(Parser *p) {
    return &p->lex[p->li];
}

static bool lex_is(const Parser *p, const struct Lex *l, int kind, const char *text) {
    if (l->kind != kind) {
        return false;
    }
    size_t k = strlen(text);
    return l->end - l->at == k && memcmp(p->src + l->at, text, k) == 0;
}

static bool lex_accept(Parser *p, int kind, const char *text) {
    if (lex_is(p, peek(p), kind, text)) {
        p->li++;
        return true;
    }
    return false;
}

static bool unexpected(Parser *p, const char *wanted) {
    struct Lex *l = peek(p);
    if (l->kind == L_END) {
        return fail_at(p, l->at, "the tag ends where %s should be", wanted);
    }
    return fail_at(p, l->at, "expected %s, found '%.*s'", wanted, (int)(l->end - l->at),
                   p->src + l->at);
}

static Expr *new_expr(Parser *p, ExprKind kind, size_t at) {
    Expr *e = plum_alloc(sizeof *e);
    memset(e, 0, sizeof *e);
    e->kind = kind;
    e->at = at;
    e->end = at;
    e->value = plum_none();
    plum_array_push(&p->t->exprs, e);
    return e;
}

static bool is_keyword(const char *s, size_t len) {
    static const char *const words[] = {"and", "or",   "not",  "in",  "good", "bad",    "none",
                                        "if",  "elif", "else", "end", "for",  "include"};
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (strlen(words[i]) == len && memcmp(words[i], s, len) == 0) {
            return true;
        }
    }
    return false;
}

/* A string literal's value, its escapes read. */
static bool string_value(Parser *p, const struct Lex *l, PlumValue *out) {
    const char *s = p->src;
    Buf b = {0};
    for (size_t i = l->at + 1; i + 1 < l->end; i++) {
        char c = s[i];
        if (c == '\\') {
            i++;
            switch (s[i]) {
            case 'n':
                c = '\n';
                break;
            case 't':
                c = '\t';
                break;
            case 'r':
                c = '\r';
                break;
            case '\\':
            case '"':
            case '\'':
            case '{':
            case '}':
                c = s[i];
                break;
            default:
                plum_array_free(&b);
                return fail_at(p, i - 1,
                               "'\\%c' isn't an escape; the escapes are \\n \\t \\r \\\\ \\\" \\'",
                               s[i]);
            }
        }
        plum_array_push(&b, c);
    }
    *out = plum_str_value(b.items != NULL ? b.items : "", b.len);
    plum_array_free(&b);
    return true;
}

static bool parse_expr(Parser *p, Expr **out);

static bool parse_primary(Parser *p, Expr **out) {
    struct Lex *l = peek(p);
    const char *s = p->src;
    if (l->kind == L_OP && s[l->at] == '(') {
        p->li++;
        if (!parse_expr(p, out)) {
            return false;
        }
        if (!lex_accept(p, L_OP, ")")) {
            return unexpected(p, "')'");
        }
        return true;
    }
    bool minus = false;
    if (l->kind == L_OP && s[l->at] == '-' && (l[1].kind == L_INT || l[1].kind == L_FLOAT) &&
        l[1].at == l->end) {
        minus = true;
        p->li++;
        l = peek(p);
    }
    Expr *e = new_expr(p, E_LIT, minus ? l->at - 1 : l->at);
    e->end = l->end;
    if (l->kind == L_INT || l->kind == L_FLOAT) {
        char tmp[64];
        size_t k = l->end - l->at;
        if (k >= sizeof tmp - 1) {
            return fail_at(p, l->at, "this number is too long");
        }
        tmp[0] = '-';
        memcpy(tmp + 1, s + l->at, k);
        tmp[k + 1] = '\0';
        const char *text = minus ? tmp : tmp + 1;
        errno = 0;
        if (l->kind == L_INT) {
            long long v = strtoll(text, NULL, 10);
            if (errno == ERANGE) {
                return fail_at(p, l->at, "this number doesn't fit in an int");
            }
            e->value = plum_int(v);
        } else {
            e->value = plum_float(strtod(text, NULL));
        }
    } else if (l->kind == L_STR) {
        if (!string_value(p, l, &e->value)) {
            return false;
        }
    } else if (l->kind == L_NAME) {
        size_t k = l->end - l->at;
        if (lex_is(p, l, L_NAME, "good") || lex_is(p, l, L_NAME, "bad")) {
            e->value = plum_bool(s[l->at] == 'g');
        } else if (lex_is(p, l, L_NAME, "none")) {
            e->value = plum_none();
        } else if (is_keyword(s + l->at, k)) {
            return unexpected(p, "a value");
        } else {
            e->kind = E_NAME;
            e->value = plum_str_value(s + l->at, k);
            if (k == 4 && memcmp(s + l->at, "loop", 4) == 0 && p->fors.len > 0) {
                p->fors.items[p->fors.len - 1]->uses_loop = true;
            }
        }
    } else {
        return unexpected(p, "a value");
    }
    p->li++;
    *out = e;
    return true;
}

static bool parse_postfix(Parser *p, Expr **out) {
    Expr *e = NULL;
    if (!parse_primary(p, &e)) {
        return false;
    }
    for (;;) {
        struct Lex *l = peek(p);
        if (lex_is(p, l, L_OP, ".")) {
            p->li++;
            struct Lex *f = peek(p);
            Expr *a = new_expr(p, E_ATTR, e->at);
            a->a = e;
            a->end = f->end;
            if (f->kind == L_NAME) {
                a->value = plum_str_value(p->src + f->at, f->end - f->at);
            } else if (f->kind == L_INT) {
                errno = 0;
                long long v = strtoll(p->src + f->at, NULL, 10);
                if (errno == ERANGE) {
                    return fail_at(p, f->at, "this index doesn't fit in an int");
                }
                a->value = plum_int(v);
            } else {
                return unexpected(p, "a field name after '.'");
            }
            p->li++;
            e = a;
        } else if (lex_is(p, l, L_OP, "[")) {
            p->li++;
            Expr *a = new_expr(p, E_INDEX, e->at);
            a->a = e;
            if (!parse_expr(p, &a->b)) {
                return false;
            }
            struct Lex *close = peek(p);
            if (!lex_accept(p, L_OP, "]")) {
                return unexpected(p, "']'");
            }
            a->end = close->end;
            e = a;
        } else {
            break;
        }
    }
    *out = e;
    return true;
}

static bool parse_filtered(Parser *p, Expr **out) {
    Expr *e = NULL;
    if (!parse_postfix(p, &e)) {
        return false;
    }
    while (lex_accept(p, L_OP, "|")) {
        struct Lex *l = peek(p);
        if (l->kind != L_NAME) {
            return unexpected(p, "a filter name after '|'");
        }
        size_t k = l->end - l->at, f = 0;
        while (f < FILTER_COUNT &&
               !(strlen(filters[f].name) == k && memcmp(filters[f].name, p->src + l->at, k) == 0)) {
            f++;
        }
        if (f == FILTER_COUNT) {
            return fail_at(p, l->at,
                           "there is no filter '%.*s'; the filters are raw, upper, lower, trim, "
                           "length, join, default, json, url, first, last",
                           (int)k, p->src + l->at);
        }
        p->li++;
        Expr *fe = new_expr(p, E_FILTER, e->at);
        fe->op = (int)f;
        fe->a = e;
        fe->end = l->end;
        if (filters[f].args > 0) {
            if (!lex_accept(p, L_OP, "(")) {
                return fail_at(p, peek(p)->at, "'%s' takes an argument: %s(...)", filters[f].name,
                               filters[f].name);
            }
            if (!parse_expr(p, &fe->b)) {
                return false;
            }
            struct Lex *close = peek(p);
            if (!lex_accept(p, L_OP, ")")) {
                return unexpected(p, "')'");
            }
            fe->end = close->end;
        } else if (lex_is(p, peek(p), L_OP, "(")) {
            return fail_at(p, peek(p)->at, "'%s' takes no arguments", filters[f].name);
        }
        e = fe;
    }
    *out = e;
    return true;
}

static bool parse_compare(Parser *p, Expr **out) {
    Expr *e = NULL;
    if (!parse_filtered(p, &e)) {
        return false;
    }
    static const char *const ops[] = {"==", "!=", "<", "<=", ">", ">="};
    struct Lex *l = peek(p);
    for (int op = 0; op < 6; op++) {
        if (lex_is(p, l, L_OP, ops[op])) {
            p->li++;
            Expr *c = new_expr(p, E_CMP, e->at);
            c->op = op;
            c->a = e;
            if (!parse_filtered(p, &c->b)) {
                return false;
            }
            c->end = c->b->end;
            *out = c;
            return true;
        }
    }
    bool negated = false;
    if (lex_is(p, l, L_NAME, "not") && lex_is(p, l + 1, L_NAME, "in")) {
        negated = true;
        p->li++;
        l = peek(p);
    }
    if (lex_is(p, l, L_NAME, "in")) {
        p->li++;
        Expr *c = new_expr(p, E_IN, e->at);
        c->a = e;
        if (!parse_filtered(p, &c->b)) {
            return false;
        }
        c->end = c->b->end;
        if (negated) {
            Expr *no = new_expr(p, E_NOT, c->at);
            no->a = c;
            no->end = c->end;
            c = no;
        }
        e = c;
    }
    *out = e;
    return true;
}

static bool parse_not(Parser *p, Expr **out) {
    struct Lex *l = peek(p);
    if (lex_is(p, l, L_NAME, "not")) {
        p->li++;
        if (++p->depth > MAX_EXPR_DEPTH) {
            return fail_at(p, l->at, "this expression nests more than %d deep", MAX_EXPR_DEPTH);
        }
        Expr *e = new_expr(p, E_NOT, l->at);
        bool ok = parse_not(p, &e->a);
        p->depth--;
        if (ok) {
            e->end = e->a->end;
            *out = e;
        }
        return ok;
    }
    return parse_compare(p, out);
}

static bool parse_and(Parser *p, Expr **out) {
    Expr *e = NULL;
    if (!parse_not(p, &e)) {
        return false;
    }
    while (lex_accept(p, L_NAME, "and")) {
        Expr *c = new_expr(p, E_AND, e->at);
        c->a = e;
        if (!parse_not(p, &c->b)) {
            return false;
        }
        c->end = c->b->end;
        e = c;
    }
    *out = e;
    return true;
}

static bool parse_expr(Parser *p, Expr **out) {
    if (++p->depth > MAX_EXPR_DEPTH) {
        return fail_at(p, peek(p)->at, "this expression nests more than %d deep", MAX_EXPR_DEPTH);
    }
    Expr *e = NULL;
    bool ok = parse_and(p, &e);
    while (ok && lex_accept(p, L_NAME, "or")) {
        Expr *c = new_expr(p, E_OR, e->at);
        c->a = e;
        ok = parse_and(p, &c->b);
        if (ok) {
            c->end = c->b->end;
            e = c;
        }
    }
    p->depth--;
    if (ok) {
        *out = e;
    }
    return ok;
}

/* A whole expression, and nothing after it in the tag. */
static bool parse_full_expr(Parser *p, Expr **out) {
    if (!parse_expr(p, out)) {
        return false;
    }
    if (peek(p)->kind != L_END) {
        return unexpected(p, "the end of the tag");
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Blocks                                                              */
/* ------------------------------------------------------------------ */

typedef enum Stop { STOP_EOF, STOP_END, STOP_ELSE, STOP_ELIF } Stop;

static Node *new_node(Parser *p, NodeKind kind, size_t at) {
    Node *node = plum_alloc(sizeof *node);
    memset(node, 0, sizeof *node);
    node->kind = kind;
    node->at = at;
    node->var1 = plum_none();
    node->var2 = plum_none();
    node->name = plum_none();
    plum_array_push(&p->t->nodes, node);
    return node;
}

static bool parse_nodes(Parser *p, NodeList *out, int depth, Stop *stop, size_t *stop_at);

static bool loop_name(Parser *p, PlumValue *out) {
    struct Lex *l = peek(p);
    if (l->kind != L_NAME) {
        return unexpected(p, "a name");
    }
    size_t k = l->end - l->at;
    if (is_keyword(p->src + l->at, k) || (k == 4 && memcmp(p->src + l->at, "loop", 4) == 0)) {
        return fail_at(p, l->at, "'%.*s' can't be the name of a loop variable", (int)k,
                       p->src + l->at);
    }
    *out = plum_str_value(p->src + l->at, k);
    p->li++;
    return true;
}

/* An if, from its condition to its {% end %}; an elif is an if in the
 * else part of the one before. */
static bool parse_if(Parser *p, Node *node, int depth) {
    if (!parse_full_expr(p, &node->expr)) {
        return false;
    }
    Stop stop = STOP_EOF;
    size_t at = 0;
    if (!parse_nodes(p, &node->body, depth, &stop, &at)) {
        return false;
    }
    if (stop == STOP_ELIF) {
        Node *elif = new_node(p, N_IF, at);
        plum_array_push(&node->other, elif);
        return parse_if(p, elif, depth);
    }
    if (stop == STOP_ELSE) {
        if (!parse_nodes(p, &node->other, depth, &stop, &at)) {
            return false;
        }
        if (stop == STOP_ELSE || stop == STOP_ELIF) {
            return fail_at(p, at, "this if already has its {%% else %%}");
        }
    }
    if (stop == STOP_EOF) {
        return fail_at(p, node->at, "this {%% if %%} isn't closed with {%% end %%}");
    }
    return true;
}

static bool parse_for(Parser *p, Node *node, int depth) {
    if (!loop_name(p, &node->var1)) {
        return false;
    }
    if (lex_accept(p, L_OP, ",") && !loop_name(p, &node->var2)) {
        return false;
    }
    if (!lex_accept(p, L_NAME, "in")) {
        return unexpected(p, "'in'");
    }
    if (!parse_full_expr(p, &node->expr)) {
        return false;
    }
    Stop stop = STOP_EOF;
    size_t at = 0;
    plum_array_push(&p->fors, node);
    bool ok = parse_nodes(p, &node->body, depth, &stop, &at);
    p->fors.len--;
    if (!ok) {
        return false;
    }
    if (stop == STOP_ELIF) {
        return fail_at(p, at, "{%% elif %%} belongs in an if, not a for");
    }
    if (stop == STOP_ELSE) {
        if (!parse_nodes(p, &node->other, depth, &stop, &at)) {
            return false;
        }
        if (stop == STOP_ELSE || stop == STOP_ELIF) {
            return fail_at(p, at, "this for already has its {%% else %%}");
        }
    }
    if (stop == STOP_EOF) {
        return fail_at(p, node->at, "this {%% for %%} isn't closed with {%% end %%}");
    }
    return true;
}

static bool parse_tag(Parser *p, const Tok *tok, NodeList *out, int depth, Stop *stop,
                      bool *stopped) {
    if (!lex_tag(p, tok->start, tok->end)) {
        return false;
    }
    struct Lex *word = peek(p);
    const char *s = p->src;
    if (word->kind != L_NAME) {
        return fail_at(p, tok->tag_start, "a tag starts with if, elif, else, for, include or end");
    }
    p->li++;
    if (lex_is(p, word, L_NAME, "end") || lex_is(p, word, L_NAME, "else") ||
        lex_is(p, word, L_NAME, "elif")) {
        *stopped = true;
        *stop = s[word->at + 1] == 'n' ? STOP_END : s[word->at + 2] == 's' ? STOP_ELSE : STOP_ELIF;
        if (*stop != STOP_ELIF && peek(p)->kind != L_END) {
            return unexpected(p, "the end of the tag");
        }
        if (depth == 0) {
            return fail_at(p, tok->tag_start,
                           "this {%% %.*s %%} has no {%% if %%} or {%% for %%} to belong to",
                           (int)(word->end - word->at), s + word->at);
        }
        return true;
    }
    if (depth >= MAX_BLOCKS) {
        return fail_at(p, tok->tag_start, "blocks nest more than %d deep", MAX_BLOCKS);
    }
    if (lex_is(p, word, L_NAME, "if")) {
        Node *node = new_node(p, N_IF, tok->tag_start);
        plum_array_push(out, node);
        return parse_if(p, node, depth + 1);
    }
    if (lex_is(p, word, L_NAME, "for")) {
        Node *node = new_node(p, N_FOR, tok->tag_start);
        plum_array_push(out, node);
        return parse_for(p, node, depth + 1);
    }
    if (lex_is(p, word, L_NAME, "include")) {
        struct Lex *l = peek(p);
        if (l->kind != L_STR) {
            return unexpected(p, "the name of a template, in quotes");
        }
        Node *node = new_node(p, N_INCLUDE, tok->tag_start);
        if (!string_value(p, l, &node->name)) {
            return false;
        }
        p->li++;
        if (peek(p)->kind != L_END) {
            return unexpected(p, "the end of the tag");
        }
        plum_array_push(out, node);
        plum_array_push(&p->t->includes, node);
        return true;
    }
    size_t k = word->end - word->at;
    if ((k == 5 && memcmp(s + word->at, "endif", 5) == 0) ||
        (k == 6 && memcmp(s + word->at, "endfor", 6) == 0)) {
        return fail_at(p, word->at, "'%.*s' isn't a tag: every block ends with {%% end %%}", (int)k,
                       s + word->at);
    }
    return fail_at(p, word->at,
                   "'%.*s' isn't a tag; the tags are if, elif, else, for, include and end", (int)k,
                   s + word->at);
}

static bool parse_nodes(Parser *p, NodeList *out, int depth, Stop *stop, size_t *stop_at) {
    while (p->ti < p->toks.len) {
        const Tok *tok = &p->toks.items[p->ti++];
        switch (tok->kind) {
        case T_TEXT:
            if (tok->end > tok->start) {
                Node *node = new_node(p, N_TEXT, tok->start);
                node->start = tok->start;
                node->len = tok->end - tok->start;
                plum_array_push(out, node);
            }
            break;
        case T_COMMENT:
            break;
        case T_OUT: {
            Node *node = new_node(p, N_OUT, tok->tag_start);
            if (!lex_tag(p, tok->start, tok->end)) {
                return false;
            }
            if (peek(p)->kind == L_END) {
                return fail_at(p, tok->tag_start, "this {{ }} has nothing in it");
            }
            if (!parse_full_expr(p, &node->expr)) {
                return false;
            }
            plum_array_push(out, node);
            break;
        }
        case T_BLOCK: {
            bool stopped = false;
            if (!parse_tag(p, tok, out, depth, stop, &stopped)) {
                return false;
            }
            if (stopped) {
                *stop_at = tok->tag_start; /* an elif's condition is read next, by parse_if */
                return true;
            }
            break;
        }
        }
    }
    *stop = STOP_EOF;
    *stop_at = p->len;
    return true;
}

/* Parse a template; NULL after throwing a ParseError. `name` and `src`
 * must outlive it. */
static Template *parse_template(PlumNative *n, const char *name, const char *src, size_t len) {
    Template *t = plum_alloc(sizeof *t);
    memset(t, 0, sizeof *t);
    t->name = name;
    t->src = src;
    t->len = len;
    Parser p = {0};
    p.n = n;
    p.t = t;
    p.src = src;
    p.len = len;
    bool ok = false;
    if (memchr(src, '\0', len) != NULL) {
        ok = fail_at(&p, (size_t)((const char *)memchr(src, '\0', len) - src),
                     "the template holds a zero byte");
    } else if (!plum_utf8_valid(src, len)) {
        ok = plum_native_throw(n, PLUM_ERROR_PARSE, "%s: the template isn't valid UTF-8", name);
    } else {
        ok = tokenize(&p);
    }
    if (ok) {
        trim(&p);
        Stop stop = STOP_EOF;
        size_t at = 0;
        ok = parse_nodes(&p, &t->body, 0, &stop, &at);
    }
    plum_array_free(&p.toks);
    plum_array_free(&p.fors);
    plum_free(p.lex);
    if (!ok) {
        template_free(t);
        return NULL;
    }
    return t;
}

/* ------------------------------------------------------------------ */
/* Rendering                                                           */
/* ------------------------------------------------------------------ */

typedef struct Var {
    const PlumString *name;
    PlumValue value; /* borrowed */
} Var;

typedef struct Cached {
    const PlumString *name;
    Template *t;
} Cached;

typedef struct Render {
    PlumNative *n;
    PlumValue data;
    const PlumTable *set; /* the templates includes come from, or NULL */
    bool html;
    int includes;
    size_t steps;
    PLUM_ARRAY(Var) vars;
    PLUM_ARRAY(Cached) cache;
    Buf out;
} Render;

/* What an expression gives: a value of its own, or nothing (a name not in
 * the data). `safe` marks text that `| raw` let through. */
typedef struct Val {
    PlumValue v;
    bool undef, safe;
    const Expr *where; /* the expression that wasn't in the data */
} Val;

static Val val_of(PlumValue v) {
    Val r = {v, false, false, NULL};
    return r;
}

static Val val_undef(const Expr *where) {
    Val r = {plum_none(), true, false, where};
    return r;
}

PLUM_PRINTF(4, 5)
static bool fail_render(Render *r, const Template *t, size_t at, const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    size_t line = 0, col = 0;
    line_col(t->src, at, &line, &col);
    return plum_native_throw(r->n, PLUM_ERROR_VALUE, "%s:%zu: %s", t->name, line, msg);
}

static bool not_in_data(Render *r, const Template *t, const Expr *e) {
    return fail_render(r, t, e->at, "'%.*s' is not in the data", (int)(e->end - e->at),
                       t->src + e->at);
}

static const char *type_name(PlumValue v) {
    switch (plum_value_type(v)) {
    case PLUM_VAL_NONE:
        return "none";
    case PLUM_VAL_BOOL:
        return "bool";
    case PLUM_VAL_INT:
        return "int";
    case PLUM_VAL_FLOAT:
        return "float";
    case PLUM_VAL_OBJ:
        break;
    }
    if (plum_is_int(v)) {
        return "int";
    }
    return is_str(v)                        ? "str"
           : plum_is_obj(v, PLUM_OBJ_LIST)  ? "list"
           : plum_is_obj(v, PLUM_OBJ_TUPLE) ? "tuple"
           : is_map(v)                      ? "map"
           : plum_is_obj(v, PLUM_OBJ_MAP)   ? "set"
                                            : "value";
}

/* none, or a JSON null (#271): both are "nothing" to a template */
static bool is_nothing(PlumValue v) {
    return plum_is_none(v) || plum_is_json_null(v);
}

static bool truthy(Val v) {
    if (v.undef) {
        return false;
    }
    PlumValue x = v.v;
    if (plum_is_json_null(x)) {
        return false;
    }
    switch (plum_value_type(x)) {
    case PLUM_VAL_NONE:
        return false;
    case PLUM_VAL_BOOL:
        return plum_as_bool(x);
    case PLUM_VAL_INT:
        return plum_as_int(x) != 0;
    case PLUM_VAL_FLOAT:
        return plum_as_float(x) != 0.0;
    case PLUM_VAL_OBJ:
        break;
    }
    if (plum_is_int(x)) {
        return plum_as_int(x) != 0;
    }
    if (is_str(x)) {
        return plum_as_string(x)->len > 0;
    }
    if (plum_is_obj(x, PLUM_OBJ_LIST)) {
        return plum_as_list(x)->len > 0;
    }
    if (plum_is_obj(x, PLUM_OBJ_TUPLE)) {
        return plum_as_tuple(x)->len > 0;
    }
    if (plum_is_obj(x, PLUM_OBJ_MAP)) {
        return plum_as_table(x)->count > 0;
    }
    return true;
}

static bool same_name(const PlumString *a, const PlumString *b) {
    return a->len == b->len && memcmp(a->chars, b->chars, a->len) == 0;
}

static bool lookup(Render *r, const PlumString *name, PlumValue *out) {
    for (size_t i = r->vars.len; i-- > 0;) {
        if (same_name(r->vars.items[i].name, name)) {
            *out = r->vars.items[i].value;
            return true;
        }
    }
    if (is_map(r->data)) {
        PlumValue key = plum_obj((PlumObj *)&name->obj);
        PlumValue *v = plum_table_find(plum_as_table(r->data), key);
        if (v != NULL) {
            *out = *v;
            return true;
        }
    }
    return false;
}

/* v[key] for a map, list or tuple; false when there is none. */
static bool item(PlumValue v, PlumValue key, PlumValue *out) {
    if (is_map(v)) {
        PlumValue *found = plum_table_find(plum_as_table(v), key);
        if (found != NULL) {
            *out = *found;
            return true;
        }
        return false;
    }
    if (!plum_is_int(key) || plum_as_int(key) < 0) {
        return false;
    }
    size_t i = (size_t)plum_as_int(key);
    if (plum_is_obj(v, PLUM_OBJ_LIST) && i < plum_as_list(v)->len) {
        *out = plum_as_list(v)->items[i];
        return true;
    }
    if (plum_is_obj(v, PLUM_OBJ_TUPLE) && i < plum_as_tuple(v)->len) {
        *out = plum_as_tuple(v)->items[i];
        return true;
    }
    return false;
}

/* The text of a value as output shows it; NULL after throwing. */
static PlumString *text_of(Render *r, PlumValue v) {
    if (is_str(v)) {
        return (PlumString *)plum_as_obj(plum_retain(v));
    }
    if (is_nothing(v)) {
        return plum_string_new("", 0);
    }
    return plum_native_text(r->n, v);
}

static void release_text(PlumString *s) {
    plum_release(plum_obj(&s->obj));
}

/* A str method of the str module, on a str. */
static bool call_str(Render *r, const char *name, PlumValue v, PlumValue *out) {
    const PlumNativeFunction *f = plum_native_function(&plum_module_str, name);
    return f->fn(r->n, &v, 1, out);
}

static size_t char_count(const PlumString *s) {
    size_t count = 0;
    for (size_t i = 0; i < s->len; i++) {
        count += ((unsigned char)s->chars[i] & 0xC0) != 0x80;
    }
    return count;
}

static bool eval(Render *r, const Template *t, const Expr *e, Val *out);

static bool apply_filter(Render *r, const Template *t, const Expr *e, Val *v) {
    Filter f = (Filter)e->op;
    if (f == F_DEFAULT) {
        if (v->undef || is_nothing(v->v)) {
            plum_release(v->v);
            return eval(r, t, e->b, v);
        }
        return true;
    }
    if (v->undef) {
        return not_in_data(r, t, v->where);
    }
    PlumValue x = v->v, res = plum_none();
    bool ok = true;
    switch (f) {
    case F_RAW:
        v->safe = true;
        return true;
    case F_UPPER:
    case F_LOWER:
    case F_TRIM:
    case F_URL: {
        PlumString *s = text_of(r, x);
        if (s == NULL) {
            return false;
        }
        static const char *const names[] = {
            [F_UPPER] = "upper", [F_LOWER] = "lower", [F_TRIM] = "trim", [F_URL] = "url_encode"};
        PlumValue sv = plum_obj(&s->obj);
        ok = call_str(r, names[f], sv, &res);
        plum_release(sv);
        break;
    }
    case F_LENGTH:
        if (is_str(x)) {
            res = plum_int((int64_t)char_count(plum_as_string(x)));
        } else if (plum_is_obj(x, PLUM_OBJ_LIST)) {
            res = plum_int((int64_t)plum_as_list(x)->len);
        } else if (plum_is_obj(x, PLUM_OBJ_TUPLE)) {
            res = plum_int((int64_t)plum_as_tuple(x)->len);
        } else if (plum_is_obj(x, PLUM_OBJ_MAP)) {
            res = plum_int((int64_t)plum_as_table(x)->count);
        } else {
            return fail_render(r, t, e->at, "'length' needs a str, list or map, not %s",
                               type_name(x));
        }
        break;
    case F_FIRST:
    case F_LAST: {
        size_t len = plum_is_obj(x, PLUM_OBJ_LIST)    ? plum_as_list(x)->len
                     : plum_is_obj(x, PLUM_OBJ_TUPLE) ? plum_as_tuple(x)->len
                                                      : (size_t)-1;
        if (len == (size_t)-1) {
            return fail_render(r, t, e->at, "'%s' needs a list, not %s", filters[f].name,
                               type_name(x));
        }
        plum_release(v->v);
        if (len == 0) {
            *v = val_undef(e);
            return true;
        }
        PlumValue got = plum_none();
        item(x, plum_int(f == F_FIRST ? 0 : (int64_t)len - 1), &got);
        *v = val_of(plum_retain(got));
        return true;
    }
    case F_JOIN: {
        const PlumValue *items = NULL;
        size_t len = 0;
        if (plum_is_obj(x, PLUM_OBJ_LIST)) {
            items = plum_as_list(x)->items;
            len = plum_as_list(x)->len;
        } else if (plum_is_obj(x, PLUM_OBJ_TUPLE)) {
            items = plum_as_tuple(x)->items;
            len = plum_as_tuple(x)->len;
        } else {
            return fail_render(r, t, e->at, "'join' needs a list, not %s", type_name(x));
        }
        Val sep;
        if (!eval(r, t, e->b, &sep)) {
            return false;
        }
        if (sep.undef || !is_str(sep.v)) {
            plum_release(sep.v);
            return fail_render(r, t, e->b->at, "join's separator must be a str");
        }
        Buf b = {0};
        for (size_t i = 0; i < len && ok; i++) {
            PlumString *s = text_of(r, items[i]);
            if (s == NULL) {
                ok = false;
                break;
            }
            if (i > 0) {
                put(&b, plum_as_string(sep.v)->chars, plum_as_string(sep.v)->len);
            }
            put(&b, s->chars, s->len);
            release_text(s);
        }
        plum_release(sep.v);
        if (ok) {
            res = plum_str_value(b.items != NULL ? b.items : "", b.len);
        }
        plum_array_free(&b);
        break;
    }
    case F_JSON: {
        const PlumNativeFunction *fn = plum_native_function(&plum_module_json, "stringify");
        PlumValue a[2] = {x, plum_none()};
        ok = fn->fn(r->n, a, 2, &res);
        break;
    }
    case F_DEFAULT:
        break;
    }
    if (!ok) {
        return false;
    }
    plum_release(v->v);
    v->v = res;
    return true;
}

static bool compare(Render *r, const Template *t, const Expr *e, PlumValue a, PlumValue b,
                    bool *out) {
    CmpOp op = (CmpOp)e->op;
    if (op == OP_EQ || op == OP_NE) {
        bool eq = plum_values_equal(a, b);
        *out = op == OP_EQ ? eq : !eq;
        return true;
    }
    int c = 0;
    bool an = plum_is_int(a) || plum_is_float(a), bn = plum_is_int(b) || plum_is_float(b);
    if (an && bn) {
        if (plum_is_int(a) && plum_is_int(b)) {
            int64_t x = plum_as_int(a), y = plum_as_int(b);
            c = (x > y) - (x < y);
        } else {
            double x = plum_num(a), y = plum_num(b);
            if (x != x || y != y) {
                *out = false;
                return true;
            }
            c = (x > y) - (x < y);
        }
    } else if (is_str(a) && is_str(b)) {
        const PlumString *x = plum_as_string(a), *y = plum_as_string(b);
        size_t len = x->len < y->len ? x->len : y->len;
        c = memcmp(x->chars, y->chars, len);
        c = c != 0 ? (c > 0) - (c < 0) : (x->len > y->len) - (x->len < y->len);
    } else {
        return fail_render(r, t, e->at, "can't order %s and %s", type_name(a), type_name(b));
    }
    *out = op == OP_LT ? c < 0 : op == OP_LE ? c <= 0 : op == OP_GT ? c > 0 : c >= 0;
    return true;
}

static bool contains(Render *r, const Template *t, const Expr *e, PlumValue a, PlumValue b,
                     bool *out) {
    *out = false;
    if (is_str(b)) {
        if (!is_str(a)) {
            return fail_render(r, t, e->at, "'in' a str needs a str on its left, not %s",
                               type_name(a));
        }
        const PlumString *x = plum_as_string(a), *y = plum_as_string(b);
        if (x->len == 0) {
            *out = true;
        }
        for (size_t i = 0; !*out && x->len <= y->len && i <= y->len - x->len; i++) {
            *out = memcmp(y->chars + i, x->chars, x->len) == 0;
        }
        return true;
    }
    if (plum_is_obj(b, PLUM_OBJ_MAP)) {
        *out = plum_table_find(plum_as_table(b), a) != NULL;
        return true;
    }
    const PlumValue *items = NULL;
    size_t len = 0;
    if (plum_is_obj(b, PLUM_OBJ_LIST)) {
        items = plum_as_list(b)->items;
        len = plum_as_list(b)->len;
    } else if (plum_is_obj(b, PLUM_OBJ_TUPLE)) {
        items = plum_as_tuple(b)->items;
        len = plum_as_tuple(b)->len;
    } else if (!is_nothing(b)) {
        return fail_render(r, t, e->b->at, "'in' needs a str, list or map, not %s", type_name(b));
    }
    for (size_t i = 0; i < len && !*out; i++) {
        *out = plum_values_equal(a, items[i]);
    }
    return true;
}

static bool eval(Render *r, const Template *t, const Expr *e, Val *out) {
    switch (e->kind) {
    case E_LIT:
        *out = val_of(plum_retain(e->value));
        return true;
    case E_NAME: {
        PlumValue v;
        *out = lookup(r, plum_as_string(e->value), &v) ? val_of(plum_retain(v)) : val_undef(e);
        return true;
    }
    case E_ATTR:
    case E_INDEX: {
        Val a;
        if (!eval(r, t, e->a, &a)) {
            return false;
        }
        Val key = val_of(plum_retain(e->value));
        if (e->kind == E_INDEX) {
            plum_release(key.v);
            if (!eval(r, t, e->b, &key)) {
                plum_release(a.v);
                return false;
            }
        }
        PlumValue v;
        if (!a.undef && !key.undef && item(a.v, key.v, &v)) {
            *out = val_of(plum_retain(v));
        } else {
            *out = val_undef(e);
        }
        plum_release(a.v);
        plum_release(key.v);
        return true;
    }
    case E_NOT: {
        Val a;
        if (!eval(r, t, e->a, &a)) {
            return false;
        }
        bool b = truthy(a);
        plum_release(a.v);
        *out = val_of(plum_bool(!b));
        return true;
    }
    case E_AND:
    case E_OR: {
        Val a;
        if (!eval(r, t, e->a, &a)) {
            return false;
        }
        if (truthy(a) == (e->kind == E_OR)) {
            *out = a;
            return true;
        }
        plum_release(a.v);
        return eval(r, t, e->b, out);
    }
    case E_CMP:
    case E_IN: {
        Val a, b;
        if (!eval(r, t, e->a, &a)) {
            return false;
        }
        if (!eval(r, t, e->b, &b)) {
            plum_release(a.v);
            return false;
        }
        bool res = false, ok;
        if (e->kind == E_IN && b.undef) {
            ok = not_in_data(r, t, b.where);
        } else {
            /* a name not in the data compares as none */
            ok = e->kind == E_CMP ? compare(r, t, e, a.v, b.v, &res)
                                  : contains(r, t, e, a.v, b.v, &res);
        }
        plum_release(a.v);
        plum_release(b.v);
        if (ok) {
            *out = val_of(plum_bool(res));
        }
        return ok;
    }
    case E_FILTER:
        if (!eval(r, t, e->a, out)) {
            return false;
        }
        if (!apply_filter(r, t, e, out)) {
            plum_release(out->v);
            return false;
        }
        return true;
    }
    return false;
}

static bool render_nodes(Render *r, const Template *t, const NodeList *nodes);

static Template *included(Render *r, const Template *t, const Node *node) {
    const PlumString *name = plum_as_string(node->name);
    for (size_t i = 0; i < r->cache.len; i++) {
        if (same_name(r->cache.items[i].name, name)) {
            return r->cache.items[i].t;
        }
    }
    PlumValue *src = r->set != NULL ? plum_table_find(r->set, node->name) : NULL;
    if (src == NULL || !is_str(*src)) {
        fail_render(r, t, node->at, "there is no template '%s' to include", name->chars);
        return NULL;
    }
    const PlumString *s = plum_as_string(*src);
    Template *inc = parse_template(r->n, name->chars, s->chars, s->len);
    if (inc != NULL) {
        Cached c = {name, inc};
        plum_array_push(&r->cache, c);
    }
    return inc;
}

static bool render_for(Render *r, const Template *t, const Node *node) {
    Val seq;
    if (!eval(r, t, node->expr, &seq)) {
        return false;
    }
    if (seq.undef) {
        return not_in_data(r, t, seq.where);
    }
    PlumValue v = seq.v;
    bool pairs = !plum_is_none(node->var2);
    const PlumValue *items = NULL;
    size_t len = 0;
    const PlumTable *table = NULL;
    if (plum_is_obj(v, PLUM_OBJ_LIST)) {
        items = plum_as_list(v)->items;
        len = plum_as_list(v)->len;
    } else if (plum_is_obj(v, PLUM_OBJ_TUPLE)) {
        items = plum_as_tuple(v)->items;
        len = plum_as_tuple(v)->len;
    } else if (plum_is_obj(v, PLUM_OBJ_MAP)) {
        table = plum_as_table(v);
        len = table->count;
    } else if (!is_nothing(v)) {
        bool ok =
            fail_render(r, t, node->expr->at, "a for needs a list or a map, not %s", type_name(v));
        plum_release(v);
        return ok;
    }
    if (pairs && (table == NULL || table->is_set) && len > 0) {
        plum_release(v);
        return fail_render(r, t, node->expr->at, "two names (for key, value) need a map");
    }
    bool ok = true;
    if (len == 0) {
        ok = render_nodes(r, t, &node->other);
        plum_release(v);
        return ok;
    }
    size_t base = r->vars.len;
    Var first = {plum_as_string(node->var1), plum_none()};
    plum_array_push(&r->vars, first);
    if (pairs) {
        Var second = {plum_as_string(node->var2), plum_none()};
        plum_array_push(&r->vars, second);
    }
    PlumValue loop_key = plum_none();
    if (node->uses_loop) {
        loop_key = plum_str_value("loop", 4);
        Var lv = {plum_as_string(loop_key), plum_none()};
        plum_array_push(&r->vars, lv);
    }
    int64_t pos = 0;
    for (size_t i = 0; i < len && ok; i++) {
        if (table != NULL) {
            const PlumTableEntry *entry = plum_table_next(table, &pos);
            r->vars.items[base].value = entry->key;
            if (pairs) {
                r->vars.items[base + 1].value = entry->value;
            }
        } else {
            r->vars.items[base].value = items[i];
        }
        PlumValue loop = plum_none();
        if (node->uses_loop) {
            PlumTable *m = plum_native_new_map(r->n);
            plum_table_put(m, plum_str_value("index", 5), plum_int((int64_t)i + 1));
            plum_table_put(m, plum_str_value("index0", 6), plum_int((int64_t)i));
            plum_table_put(m, plum_str_value("first", 5), plum_bool(i == 0));
            plum_table_put(m, plum_str_value("last", 4), plum_bool(i + 1 == len));
            plum_table_put(m, plum_str_value("length", 6), plum_int((int64_t)len));
            loop = plum_obj(&m->obj);
            r->vars.items[r->vars.len - 1].value = loop;
        }
        ok = render_nodes(r, t, &node->body);
        plum_release(loop);
    }
    r->vars.len = base;
    plum_release(loop_key);
    plum_release(v);
    return ok;
}

static bool render_nodes(Render *r, const Template *t, const NodeList *nodes) {
    for (size_t i = 0; i < nodes->len; i++) {
        const Node *node = nodes->items[i];
        if (++r->steps > MAX_STEPS || r->out.len > MAX_OUTPUT) {
            return fail_render(r, t, node->at, "%s",
                               r->steps > MAX_STEPS ? "rendering takes more than 10,000,000 steps"
                                                    : "the output is larger than 256 MB");
        }
        switch (node->kind) {
        case N_TEXT:
            put(&r->out, t->src + node->start, node->len);
            break;
        case N_OUT: {
            Val v;
            if (!eval(r, t, node->expr, &v)) {
                return false;
            }
            if (v.undef) {
                return not_in_data(r, t, v.where);
            }
            PlumString *s = text_of(r, v.v);
            plum_release(v.v);
            if (s == NULL) {
                return false;
            }
            if (r->html && !v.safe) {
                put_escaped(&r->out, s->chars, s->len);
            } else {
                put(&r->out, s->chars, s->len);
            }
            release_text(s);
            break;
        }
        case N_IF: {
            Val v;
            if (!eval(r, t, node->expr, &v)) {
                return false;
            }
            bool yes = truthy(v);
            plum_release(v.v);
            if (!render_nodes(r, t, yes ? &node->body : &node->other)) {
                return false;
            }
            break;
        }
        case N_FOR:
            if (!render_for(r, t, node)) {
                return false;
            }
            break;
        case N_INCLUDE: {
            if (r->includes >= MAX_INCLUDES) {
                return fail_render(r, t, node->at, "includes nest more than %d deep", MAX_INCLUDES);
            }
            Template *inc = included(r, t, node);
            if (inc == NULL) {
                return false;
            }
            r->includes++;
            bool ok = render_nodes(r, inc, &inc->body);
            r->includes--;
            if (!ok) {
                return false;
            }
            break;
        }
        }
    }
    return true;
}

static bool render(PlumNative *n, const Template *t, PlumValue data, const PlumTable *set,
                   PlumValue html, PlumValue *result) {
    Render r = {0};
    r.n = n;
    r.data = data;
    r.set = set;
    r.html = plum_is_none(html) || plum_as_bool(html);
    bool ok = render_nodes(&r, t, &t->body);
    if (ok) {
        *result = plum_str_value(r.out.items != NULL ? r.out.items : "", r.out.len);
    }
    for (size_t i = 0; i < r.cache.len; i++) {
        template_free(r.cache.items[i].t);
    }
    plum_array_free(&r.cache);
    plum_array_free(&r.vars);
    plum_array_free(&r.out);
    return ok;
}

/* ------------------------------------------------------------------ */
/* The module                                                          */
/* ------------------------------------------------------------------ */

/* Check every template of a set, and that what each includes is in it. */
static bool check_set(PlumNative *n, const PlumTable *set) {
    int64_t pos = 0;
    const PlumTableEntry *e;
    while ((e = plum_table_next(set, &pos)) != NULL) {
        const PlumString *name = plum_as_string(e->key), *src = plum_as_string(e->value);
        Template *t = parse_template(n, name->chars, src->chars, src->len);
        if (t == NULL) {
            return false;
        }
        for (size_t i = 0; i < t->includes.len; i++) {
            const Node *node = t->includes.items[i];
            if (plum_table_find(set, node->name) == NULL) {
                size_t line = 0, col = 0;
                line_col(t->src, node->at, &line, &col);
                plum_native_throw(n, PLUM_ERROR_PARSE,
                                  "%s:%zu:%zu: there is no template '%s' to include", name->chars,
                                  line, col, plum_as_string(node->name)->chars);
                template_free(t);
                return false;
            }
        }
        template_free(t);
    }
    return true;
}

static bool t_check(ARGS) {
    (void)argc;
    if (!check_set(n, plum_as_table(args[0]))) {
        return false;
    }
    *result = plum_none();
    return true;
}

static bool t_render(ARGS) {
    (void)argc;
    const PlumTable *set = plum_as_table(args[0]);
    PlumValue *src = plum_table_find(set, args[1]);
    if (src == NULL) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "render: there is no template '%s'",
                                 plum_as_string(args[1])->chars);
    }
    const PlumString *s = plum_as_string(*src);
    Template *t = parse_template(n, plum_as_string(args[1])->chars, s->chars, s->len);
    if (t == NULL) {
        return false;
    }
    bool ok = render(n, t, args[2], set, args[3], result);
    template_free(t);
    return ok;
}

static bool t_render_text(ARGS) {
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    Template *t = parse_template(n, "template", s->chars, s->len);
    if (t == NULL) {
        return false;
    }
    if (t->includes.len > 0) {
        size_t line = 0, col = 0;
        line_col(t->src, t->includes.items[0]->at, &line, &col);
        template_free(t);
        return plum_native_throw(n, PLUM_ERROR_PARSE,
                                 "template:%zu:%zu: render_text has no templates to include; use "
                                 "load (or a map) and render",
                                 line, col);
    }
    bool ok = render(n, t, args[1], NULL, args[2], result);
    template_free(t);
    return ok;
}

/* Reading a directory of templates. */

typedef PLUM_ARRAY(char *) Names;

static void add_name(void *ctx, const char *name) {
    Names *names = ctx;
    if (name[0] == '.') {
        return; /* .git, .DS_Store, editors' files */
    }
    size_t len = strlen(name);
    char *copy = plum_alloc(len + 1);
    memcpy(copy, name, len + 1);
    plum_array_push(names, copy);
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

typedef struct Loader {
    PlumNative *n;
    PlumTable *set;
    size_t files;
} Loader;

static bool read_file(Loader *l, const char *path, const char *name) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return plum_native_throw(l->n, PLUM_ERROR_IO, "load(\"%s\"): %s", path, strerror(errno));
    }
    Buf text = {0};
    char chunk[8192];
    size_t got;
    bool big = false;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) {
        if (text.len + got > MAX_FILE_BYTES) {
            big = true;
            break;
        }
        put(&text, chunk, got);
    }
    bool failed = ferror(f) != 0;
    fclose(f);
    if (failed || big) {
        plum_array_free(&text);
        return big ? plum_native_throw(l->n, PLUM_ERROR_VALUE, "load: %s is larger than 16 MB",
                                       path)
                   : plum_native_throw(l->n, PLUM_ERROR_IO,
                                       "load(\"%s\"): the file couldn't be read", path);
    }
    plum_table_put(l->set, plum_str_value(name, strlen(name)),
                   plum_str_value(text.items != NULL ? text.items : "", text.len));
    plum_array_free(&text);
    return true;
}

static bool load_dir(Loader *l, Buf *path, Buf *name, int depth) {
    if (depth > MAX_DIR_DEPTH) {
        return plum_native_throw(l->n, PLUM_ERROR_VALUE,
                                 "load: %s nests more than %d directories deep", path->items,
                                 MAX_DIR_DEPTH);
    }
    Names names = {0};
    int err = plum_os_list_dir(path->items, add_name, &names);
    if (err != 0) {
        plum_array_free(&names);
        return plum_native_throw(l->n, PLUM_ERROR_IO, "load(\"%s\"): %s", path->items,
                                 strerror(err));
    }
    if (names.len > 1) {
        qsort(names.items, names.len, sizeof(char *), by_name);
    }
    bool ok = true;
    size_t path_len = path->len, name_len = name->len;
    for (size_t i = 0; i < names.len && ok; i++) {
        path->len = path_len;
        name->len = name_len;
        plum_array_push(path, '/');
        put(path, names.items[i], strlen(names.items[i]));
        plum_array_push(path, '\0');
        path->len--;
        if (name->len > 0) {
            plum_array_push(name, '/');
        }
        put(name, names.items[i], strlen(names.items[i]));
        plum_array_push(name, '\0');
        name->len--;
        if (plum_os_is_dir(path->items)) {
            ok = load_dir(l, path, name, depth + 1);
        } else if (++l->files > MAX_FILES) {
            ok = plum_native_throw(l->n, PLUM_ERROR_VALUE, "load: more than %d files", MAX_FILES);
        } else {
            ok = read_file(l, path->items, name->items);
        }
    }
    path->len = path_len;
    name->len = name_len;
    for (size_t i = 0; i < names.len; i++) {
        plum_free(names.items[i]);
    }
    plum_array_free(&names);
    return ok;
}

static bool t_load(ARGS) {
    (void)argc;
    const PlumString *dir = plum_as_string(args[0]);
    if (dir->len == 0 || memchr(dir->chars, '\0', dir->len) != NULL) {
        return plum_native_throw(n, PLUM_ERROR_IO, "load: the path is empty or holds a zero byte");
    }
    if (!plum_os_is_dir(dir->chars)) {
        return plum_native_throw(n, PLUM_ERROR_IO, "load(\"%s\"): not a directory", dir->chars);
    }
    Loader l = {n, plum_native_new_map(n), 0};
    Buf path = {0}, name = {0};
    put(&path, dir->chars, dir->len);
    while (path.len > 1 && (path.items[path.len - 1] == '/' || path.items[path.len - 1] == '\\')) {
        path.len--;
    }
    plum_array_push(&path, '\0');
    path.len--;
    plum_array_push(&name, '\0');
    name.len--;
    bool ok = load_dir(&l, &path, &name, 0) && check_set(n, l.set);
    plum_array_free(&path);
    plum_array_free(&name);
    PlumValue set = plum_obj(&l.set->obj);
    if (!ok) {
        plum_release(set);
        return false;
    }
    *result = set;
    return true;
}

static const PlumNativeFunction functions[] = {
    {"load", "(dir: str) -> map[str, str]", t_load,
     "every file under dir as a template, by its path in dir; each is checked, and a ParseError "
     "gives the file and line"},
    {"check", "(templates: map[str, str])", t_check,
     "check templates by name, and that what each includes is there; a ParseError gives the line"},
    {"render", "(templates: map[str, str], name: str, data: Json, html: bool = good) -> str",
     t_render, "the template called name with the data; output is HTML-escaped unless html is bad"},
    {"render_text", "(text: str, data: Json, html: bool = good) -> str", t_render_text,
     "one template from text with the data; output is HTML-escaped unless html is bad"},
};

const PlumNativeModule plum_module_template = {
    "template", "text and HTML from templates: variables, loops, conditionals and includes",
    functions,  sizeof functions / sizeof functions[0],
    NULL,       0,
};
