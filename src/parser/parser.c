/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "parser/parser.h"

#include "util/alloc.h"
#include "util/array.h"
#include "util/fmt.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Binding power of each precedence level (spec 4.8), lowest first. */
enum {
    PREC_NONE = 0,
    PREC_COALESCE, /* ?? */
    PREC_OR,       /* or */
    PREC_AND,      /* and */
    PREC_NOT,      /* not (prefix) */
    PREC_COMPARE,  /* == != < <= > >= is in */
    PREC_RANGE,    /* .. ..= */
    PREC_BIT_OR,   /* | */
    PREC_BIT_XOR,  /* ^ */
    PREC_BIT_AND,  /* & */
    PREC_SHIFT,    /* << >> */
    PREC_TERM,     /* + - */
    PREC_FACTOR,   /* * / // % */
    PREC_UNARY,    /* - ~ (prefix) */
    PREC_POWER,    /* ** (right to left) */
    PREC_AS,       /* as */
    PREC_POSTFIX,  /* calls, indexing, fields */
};

/* ------------------------------------------------------------------ */
/* Tokens                                                              */
/* ------------------------------------------------------------------ */

void plum_parser_init(PlumParser *p, const PlumTokenList *tokens, PlumArena *arena,
                      PlumInterner *names, PlumDiagList *diags) {
    p->tokens = tokens->items;
    p->count = tokens->len;
    p->pos = 0;
    p->arena = arena;
    p->names = names;
    p->diags = diags;
    p->panic = false;
    p->depth = 0;
    p->arm = false;
    p->pattern = false;
}

PLUM_PRINTF(4, 5)
static void error_at(PlumParser *p, PlumSpan span, const char *code, const char *fmt, ...);

/*
 * One level deeper into the tree. Past PLUM_MAX_NESTING the file is
 * reported once and the rest of it skipped: every parsing function stops
 * at EOF, so the recursion unwinds at once.
 */
static bool deeper(PlumParser *p) {
    if (++p->depth <= PLUM_MAX_NESTING) {
        return true;
    }
    if (p->pos + 1 < p->count) {
        error_at(p, p->tokens[p->pos].span, "E0218",
                 "this is nested more than %d deep (brackets, blocks and operators inside "
                 "each other); split it into smaller pieces with variables or functions",
                 PLUM_MAX_NESTING);
        p->pos = p->count - 1; /* the EOF token */
    }
    return false;
}

static const PlumToken *peek(const PlumParser *p) {
    return &p->tokens[p->pos];
}

static const PlumToken *peek_at(const PlumParser *p, size_t ahead) {
    size_t i = p->pos + ahead;
    return &p->tokens[i < p->count ? i : p->count - 1];
}

static bool check(const PlumParser *p, PlumTokenKind kind) {
    return peek(p)->kind == kind;
}

static const PlumToken *advance(PlumParser *p) {
    const PlumToken *tok = peek(p);
    if (tok->kind != PLUM_TOK_EOF) {
        p->pos++;
    }
    return tok;
}

static bool match(PlumParser *p, PlumTokenKind kind) {
    if (check(p, kind)) {
        advance(p);
        return true;
    }
    return false;
}

static const PlumToken *previous(const PlumParser *p) {
    return &p->tokens[p->pos > 0 ? p->pos - 1 : 0];
}

/* ------------------------------------------------------------------ */
/* Errors                                                              */
/* ------------------------------------------------------------------ */

/* How a token reads in a message: "'+'", "the name 'x'", "end of line". */
static void describe(const PlumToken *tok, char *buf, size_t size) {
    switch (tok->kind) {
    case PLUM_TOK_IDENT:
        snprintf(buf, size, "the name '%s'", tok->as.name);
        break;
    case PLUM_TOK_INT:
    case PLUM_TOK_FLOAT:
        snprintf(buf, size, "a number");
        break;
    case PLUM_TOK_STRING:
    case PLUM_TOK_STRING_HEAD:
        snprintf(buf, size, "a string");
        break;
    case PLUM_TOK_NEWLINE:
    case PLUM_TOK_EOF:
        snprintf(buf, size, "%s", plum_token_kind_text(tok->kind));
        break;
    default:
        snprintf(buf, size, "'%s'", plum_token_kind_text(tok->kind));
        break;
    }
}

/*
 * Did the lexer report a bracket before `offset` that is never closed
 * (E0130)? Then what the parser finds wrong after it follows from that
 * one mistake, and isn't reported again (#202).
 */
static bool unclosed_before(const PlumParser *p, uint32_t offset) {
    for (size_t i = 0; i < p->diags->items.len; i++) {
        const PlumDiag *d = &p->diags->items.items[i];
        if (d->span.offset <= offset && strcmp(d->code, "E0130") == 0) {
            return true;
        }
    }
    return false;
}

PLUM_PRINTF(4, 5)
static void error_at(PlumParser *p, PlumSpan span, const char *code, const char *fmt, ...) {
    if (p->panic) {
        return;
    }
    p->panic = true;
    if (unclosed_before(p, span.offset)) {
        return;
    }
    char message[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof message, fmt, args);
    va_end(args);
    plum_diag_error(p->diags, span, code, "%s", message);
}

/* "expected X, found Y" at the current token. */
static void error_expected(PlumParser *p, const char *what) {
    const PlumToken *tok = peek(p);
    if (tok->kind == PLUM_TOK_ERROR) {
        p->panic = true; /* the lexer already reported it */
        return;
    }
    char found[96];
    PlumSpan at = tok->span;
    if ((tok->kind == PLUM_TOK_NEWLINE && peek_at(p, 1)->kind == PLUM_TOK_EOF) ||
        tok->kind == PLUM_TOK_EOF) {
        /* Point just after the last real token, not at the end of the file. */
        snprintf(found, sizeof found, "end of file");
        if (p->pos > 0) {
            const PlumSpan prev = previous(p)->span;
            at.offset = prev.offset + prev.length;
            at.line = prev.line;
            at.column = prev.column + prev.length; /* tokens before EOF end a line */
            at.length = 0;
        }
    } else {
        describe(tok, found, sizeof found);
    }
    error_at(p, at, "E0201", "expected %s, found %s", what, found);
}

static bool expect(PlumParser *p, PlumTokenKind kind, const char *what) {
    if (match(p, kind)) {
        return true;
    }
    error_expected(p, what);
    return false;
}

/* Newlines are allowed (and skipped) inside map literals and blocks. */
static void skip_newlines(PlumParser *p) {
    while (match(p, PLUM_TOK_NEWLINE)) {
    }
}

/* ------------------------------------------------------------------ */
/* Nodes                                                               */
/* ------------------------------------------------------------------ */

static PlumSpan join(PlumSpan a, PlumSpan b) {
    PlumSpan s = a;
    uint32_t end = b.offset + b.length;
    s.length = end > a.offset ? end - a.offset : a.length;
    return s;
}

static PlumExpr *new_expr(PlumParser *p, PlumExprKind kind, PlumSpan span) {
    PlumExpr *e = plum_arena_alloc_zeroed(p->arena, sizeof *e);
    e->kind = kind;
    e->span = span;
    return e;
}

static PlumType *new_type(PlumParser *p, PlumTypeKind kind, PlumSpan span) {
    PlumType *t = plum_arena_alloc_zeroed(p->arena, sizeof *t);
    t->kind = kind;
    t->span = span;
    return t;
}

/* Copy a temporary array into the arena at its exact size. */
static void *to_arena(PlumParser *p, const void *items, size_t count, size_t size) {
    if (count == 0) {
        return NULL;
    }
    void *copy = plum_arena_alloc(p->arena, plum_mul_size(count, size));
    memcpy(copy, items, count * size);
    return copy;
}

/* E0219 when a parameter list ending at `at` has more than PLUM_MAX_PARAMS. */
static void too_many_params(PlumParser *p, size_t count, PlumSpan at) {
    if (count > PLUM_MAX_PARAMS) {
        error_at(p, at, "E0219",
                 "%zu parameters are more than the %d a function can have; pass a list, a map "
                 "or a tree instead",
                 count, PLUM_MAX_PARAMS);
    }
}

static PlumExpr *error_expr(PlumParser *p) {
    return new_expr(p, PLUM_EXPR_ERROR, peek(p)->span);
}

/* ------------------------------------------------------------------ */
/* Types                                                               */
/* ------------------------------------------------------------------ */

static PlumType *parse_type(PlumParser *p);

PlumType *plum_parse_type(PlumParser *p) {
    int depth = p->depth;
    PlumType *type = deeper(p) ? parse_type(p) : new_type(p, PLUM_TYPE_ERROR, peek(p)->span);
    p->depth = depth;
    return type;
}

static PlumType *parse_type(PlumParser *p) {
    const PlumToken *start = peek(p);
    PlumType *type;

    if (match(p, PLUM_TOK_LPAREN)) {
        /* (A, B) -> R, a function; (A, B), a tuple; (T), T itself */
        PLUM_ARRAY(PlumType *) params = {0};
        bool trailing = false;
        if (!check(p, PLUM_TOK_RPAREN)) {
            do {
                if (check(p, PLUM_TOK_RPAREN)) {
                    trailing = true;
                    break;
                }
                plum_array_push(&params, plum_parse_type(p));
            } while (match(p, PLUM_TOK_COMMA));
        }
        expect(p, PLUM_TOK_RPAREN, "')' after the types");
        PlumSpan close = previous(p)->span;
        if (check(p, PLUM_TOK_ARROW) || p->panic) {
            too_many_params(p, params.len, close);
            expect(p, PLUM_TOK_ARROW, "'->' and a result type");
            PlumType *result = plum_parse_type(p);
            type = new_type(p, PLUM_TYPE_FUNC, join(start->span, previous(p)->span));
            type->as.func.params = to_arena(p, params.items, params.len, sizeof(PlumType *));
            type->as.func.param_count = params.len;
            type->as.func.result = result;
        } else if (params.len == 1 && !trailing) {
            type = params.items[0]; /* brackets around a type: ((int) -> int)? */
        } else if (params.len < 2) {
            error_at(p, join(start->span, close), "E0221",
                     params.len == 0
                         ? "'()' is not a type: a function that returns nothing leaves out "
                           "'->', and the type of none is 'none'"
                         : "a tuple type has two or more items; for one, leave out the ','");
            type = new_type(p, PLUM_TYPE_ERROR, join(start->span, close));
        } else {
            if (params.len > PLUM_MAX_TUPLE) {
                error_at(p, join(start->span, close), "E0221",
                         "a tuple can have at most %d items; use a tree with named fields",
                         PLUM_MAX_TUPLE);
            }
            type = new_type(p, PLUM_TYPE_TUPLE, join(start->span, close));
            type->as.tuple.items = to_arena(p, params.items, params.len, sizeof(PlumType *));
            type->as.tuple.count = params.len;
        }
        plum_array_free(&params);
    } else if (check(p, PLUM_TOK_IDENT) || check(p, PLUM_TOK_NONE)) {
        const PlumToken *name = advance(p);
        type = new_type(p, PLUM_TYPE_NAME, name->span);
        type->as.name.name =
            name->kind == PLUM_TOK_NONE ? plum_intern_cstr(p->names, "none") : name->as.name;
        if (name->kind == PLUM_TOK_IDENT && check(p, PLUM_TOK_DOT) &&
            peek_at(p, 1)->kind == PLUM_TOK_IDENT) {
            /* shapes.Circle: a type from an imported module */
            advance(p);
            const PlumToken *member = advance(p);
            type->as.name.module = type->as.name.name;
            type->as.name.name = member->as.name;
            type->span = join(name->span, member->span);
        }
        if (match(p, PLUM_TOK_LBRACKET)) {
            PLUM_ARRAY(PlumType *) args = {0};
            do {
                if (check(p, PLUM_TOK_RBRACKET)) {
                    break;
                }
                plum_array_push(&args, plum_parse_type(p));
            } while (match(p, PLUM_TOK_COMMA));
            expect(p, PLUM_TOK_RBRACKET, "']' after the type arguments");
            type->as.name.args = to_arena(p, args.items, args.len, sizeof(PlumType *));
            type->as.name.arg_count = args.len;
            type->span = join(name->span, previous(p)->span);
            plum_array_free(&args);
        }
    } else {
        error_expected(p, "a type");
        return new_type(p, PLUM_TYPE_ERROR, peek(p)->span);
    }

    if (check(p, PLUM_TOK_QUESTION_QUESTION)) {
        /* `T??` lexes as the ?? operator; it is a doubled optional. */
        error_at(p, peek(p)->span, "E0208", "a type can be optional only once: write 'T?'");
        advance(p);
    }
    if (match(p, PLUM_TOK_QUESTION)) {
        PlumType *opt = new_type(p, PLUM_TYPE_OPTIONAL, join(type->span, previous(p)->span));
        opt->as.optional = type;
        type = opt;
        if (check(p, PLUM_TOK_QUESTION) || check(p, PLUM_TOK_QUESTION_QUESTION)) {
            error_at(p, peek(p)->span, "E0208", "a type can be optional only once: write 'T?'");
        }
    }
    return type;
}

/* ------------------------------------------------------------------ */
/* Expressions                                                         */
/* ------------------------------------------------------------------ */

static PlumExpr *parse_prec(PlumParser *p, int min_prec);
static PlumStmt *parse_block(PlumParser *p);
static PlumStmt *parse_stmt(PlumParser *p);

/* The precedence of a token used as an infix operator, or PREC_NONE. */
static int infix_prec(PlumTokenKind kind) {
    switch (kind) {
    case PLUM_TOK_QUESTION_QUESTION:
        return PREC_COALESCE;
    case PLUM_TOK_OR:
        return PREC_OR;
    case PLUM_TOK_AND:
        return PREC_AND;
    case PLUM_TOK_EQ_EQ:
    case PLUM_TOK_BANG_EQ:
    case PLUM_TOK_LESS:
    case PLUM_TOK_LESS_EQ:
    case PLUM_TOK_GREATER:
    case PLUM_TOK_GREATER_EQ:
    case PLUM_TOK_IS:
    case PLUM_TOK_IN:
        return PREC_COMPARE;
    case PLUM_TOK_DOT_DOT:
    case PLUM_TOK_DOT_DOT_EQ:
        return PREC_RANGE;
    case PLUM_TOK_PIPE:
        return PREC_BIT_OR;
    case PLUM_TOK_CARET:
        return PREC_BIT_XOR;
    case PLUM_TOK_AMP:
        return PREC_BIT_AND;
    case PLUM_TOK_LESS_LESS:
    case PLUM_TOK_GREATER_GREATER:
        return PREC_SHIFT;
    case PLUM_TOK_PLUS:
    case PLUM_TOK_MINUS:
        return PREC_TERM;
    case PLUM_TOK_STAR:
    case PLUM_TOK_SLASH:
    case PLUM_TOK_SLASH_SLASH:
    case PLUM_TOK_PERCENT:
        return PREC_FACTOR;
    case PLUM_TOK_STAR_STAR:
        return PREC_POWER;
    case PLUM_TOK_AS:
        return PREC_AS;
    case PLUM_TOK_LPAREN:
    case PLUM_TOK_LBRACKET:
    case PLUM_TOK_DOT:
    case PLUM_TOK_QUESTION_DOT:
        return PREC_POSTFIX;
    default:
        return PREC_NONE;
    }
}

/*
 * Where a "{}" (a nested expression) may stand in a format: as the width
 * or the precision. Returns its index in `slots` ([0]: width, [1]:
 * precision) for each "{}" in order, or -1 for one anywhere else.
 */
static void nested_slots(const char *f, int *slots, size_t count) {
    size_t n = strlen(f), i = 0, k = 0;
    /* [fill] align: the fill is one character, possibly multi-byte */
    size_t first = 1;
    while (first < n && ((unsigned char)f[first] & 0xC0) == 0x80) {
        first++;
    }
    if (strncmp(f, "{}", 2) == 0 && n > 2 && strchr("<>^", f[2]) != NULL) {
        slots[k++] = -1; /* a fill from an expression: "{x:{c}<5}" */
        i = 3;
    } else if (first < n && strchr("<>^", f[first]) != NULL) {
        i = first + 1;
    } else if (n > 0 && strchr("<>^", f[0]) != NULL) {
        i = 1;
    }
    for (int slot = 0; slot < 2; slot++) {
        if (slot == 0 && i < n && f[i] == '0') {
            i++; /* zeros: "{x:0{w}}" */
        }
        if (slot == 1) {
            if (i < n && f[i] == ',') {
                i++; /* thousands: "{x:{w},.{p}}" */
            }
            if (i >= n || f[i] != '.') {
                break;
            }
            i++;
        }
        if (strncmp(f + i, "{}", 2) == 0) {
            if (k < count) {
                slots[k++] = slot;
            }
            i += 2;
        } else {
            while (i < n && f[i] >= '0' && f[i] <= '9') {
                i++;
            }
        }
    }
    while (k < count) {
        slots[k++] = -1;
    }
}

/*
 * A format with nested expressions, from its first FORMAT_HEAD: "{x:<{w}}"
 * has the format "<{}" and the width w.
 */
static void parse_nested_format(PlumParser *p, PlumInterpPart *part) {
    PLUM_ARRAY(char) text = {0};
    PlumExpr *nested[8];
    size_t count = 0;
    for (;;) {
        const PlumToken *tok = advance(p);
        plum_array_reserve(&text, tok->as.str.len + 3);
        memcpy(text.items + text.len, tok->as.str.chars, tok->as.str.len);
        text.len += tok->as.str.len;
        if (tok->kind == PLUM_TOK_FORMAT) {
            break;
        }
        memcpy(text.items + text.len, "{}", 2);
        text.len += 2;
        PlumExpr *e = plum_parse_expr(p);
        if (count < sizeof nested / sizeof nested[0]) {
            nested[count++] = e;
        }
        if (!check(p, PLUM_TOK_FORMAT) && !check(p, PLUM_TOK_FORMAT_HEAD)) {
            error_expected(p, "'}' to end the width or precision");
            break;
        }
    }
    plum_array_push(&text, '\0');
    part->format = plum_arena_strndup(p->arena, text.items, text.len - 1);
    plum_array_free(&text);
    int slots[8];
    nested_slots(part->format, slots, count);
    for (size_t i = 0; i < count; i++) {
        if (slots[i] == 0) {
            part->width = nested[i];
        } else if (slots[i] == 1) {
            part->precision = nested[i];
        } else {
            error_at(p, nested[i]->span, "E0220",
                     "a '{...}' in a format can only give the width or the precision, as in "
                     "\"{x:>{width}.{digits}}\"");
            break;
        }
    }
}

/*
 * A format the runtime couldn't read is E0129, here rather than when the
 * string is made. A nested "{}" stands for a number: "<{}.{}" reads as
 * "<1.1".
 */
static void check_format(PlumParser *p, const char *format, PlumSpan span) {
    char text[256];
    size_t len = 0;
    for (size_t i = 0; format[i] != '\0' && len + 2 < sizeof text; i++) {
        if (format[i] == '{' && format[i + 1] == '}') {
            text[len++] = '1';
            i++;
        } else {
            text[len++] = format[i];
        }
    }
    text[len] = '\0';
    PlumFormat spec;
    char error[256];
    if (!plum_format_parse(text, &spec, error, sizeof error)) {
        if (strcmp(text, format) != 0) {
            /* say it about the format as written */
            plum_format_parse(format, &spec, error, sizeof error);
        }
        error_at(p, span, "E0129", "%s", error);
    }
}

static PlumExpr *parse_interp(PlumParser *p) {
    const PlumToken *head = advance(p);
    PLUM_ARRAY(PlumInterpPart) parts = {0};
    if (head->as.str.len > 0) {
        PlumInterpPart text = {head->as.str.chars, head->as.str.len, NULL, NULL, NULL, NULL};
        plum_array_push(&parts, text);
    }
    for (;;) {
        PlumInterpPart part = {NULL, 0, plum_parse_expr(p), NULL, NULL, NULL};
        if (check(p, PLUM_TOK_FORMAT)) {
            const PlumToken *tok = advance(p);
            part.format = tok->as.str.chars;
            if (tok->as.str.len > 0) {
                check_format(p, part.format, tok->span);
            }
        } else if (check(p, PLUM_TOK_FORMAT_HEAD)) {
            PlumSpan from = peek(p)->span;
            parse_nested_format(p, &part);
            check_format(p, part.format, join(from, previous(p)->span));
        }
        plum_array_push(&parts, part);

        if (check(p, PLUM_TOK_STRING_MID) || check(p, PLUM_TOK_STRING_TAIL)) {
            const PlumToken *tok = advance(p);
            if (tok->as.str.len > 0) {
                PlumInterpPart text = {tok->as.str.chars, tok->as.str.len, NULL, NULL, NULL, NULL};
                plum_array_push(&parts, text);
            }
            if (tok->kind == PLUM_TOK_STRING_TAIL) {
                break;
            }
        } else {
            error_expected(p, "'}' to end the interpolation");
            /* Skip to the end of the string, which the lexer always gives. */
            while (!check(p, PLUM_TOK_STRING_TAIL) && !check(p, PLUM_TOK_EOF)) {
                advance(p);
            }
            match(p, PLUM_TOK_STRING_TAIL);
            break;
        }
    }
    PlumExpr *e = new_expr(p, PLUM_EXPR_INTERP, join(head->span, previous(p)->span));
    e->as.interp.parts = to_arena(p, parts.items, parts.len, sizeof(PlumInterpPart));
    e->as.interp.count = parts.len;
    plum_array_free(&parts);
    return e;
}

static PlumExpr *parse_list(PlumParser *p) {
    const PlumToken *open = advance(p);
    PLUM_ARRAY(PlumExpr *) items = {0};
    while (!check(p, PLUM_TOK_RBRACKET) && !check(p, PLUM_TOK_EOF)) {
        plum_array_push(&items, plum_parse_expr(p));
        if (!match(p, PLUM_TOK_COMMA)) {
            break;
        }
    }
    expect(p, PLUM_TOK_RBRACKET, "',' or ']' in the list");
    PlumExpr *e = new_expr(p, PLUM_EXPR_LIST, join(open->span, previous(p)->span));
    e->as.list.items = to_arena(p, items.items, items.len, sizeof(PlumExpr *));
    e->as.list.count = items.len;
    plum_array_free(&items);
    return e;
}

static PlumExpr *parse_map(PlumParser *p) {
    const PlumToken *open = advance(p);
    PLUM_ARRAY(PlumMapEntryExpr) entries = {0};
    skip_newlines(p);
    if (match(p, PLUM_TOK_COLON)) {
        /* {:} is the empty map */
        skip_newlines(p);
    } else {
        while (!check(p, PLUM_TOK_RBRACE) && !check(p, PLUM_TOK_EOF)) {
            PlumMapEntryExpr entry;
            entry.key = plum_parse_expr(p);
            if (!expect(p, PLUM_TOK_COLON, "':' between a map key and its value")) {
                break;
            }
            entry.value = plum_parse_expr(p);
            plum_array_push(&entries, entry);
            skip_newlines(p);
            if (!match(p, PLUM_TOK_COMMA)) {
                break;
            }
            skip_newlines(p);
        }
        if (entries.len == 0 && check(p, PLUM_TOK_RBRACE)) {
            error_at(p, join(open->span, peek(p)->span), "E0204",
                     "'{}' is ambiguous here; write '{:}' for an empty map");
        }
    }
    skip_newlines(p);
    expect(p, PLUM_TOK_RBRACE, "',' or '}' in the map");
    PlumExpr *e = new_expr(p, PLUM_EXPR_MAP, join(open->span, previous(p)->span));
    e->as.map.entries = to_arena(p, entries.items, entries.len, sizeof(PlumMapEntryExpr));
    e->as.map.count = entries.len;
    plum_array_free(&entries);
    return e;
}

/* At '(': is this the parameter list of a lambda, `(...) =>`? */
static bool at_lambda(const PlumParser *p) {
    int depth = 0;
    for (size_t i = p->pos; i < p->count; i++) {
        PlumTokenKind k = p->tokens[i].kind;
        if (k == PLUM_TOK_LPAREN || k == PLUM_TOK_LBRACKET || k == PLUM_TOK_LBRACE) {
            depth++;
        } else if (k == PLUM_TOK_RPAREN || k == PLUM_TOK_RBRACKET || k == PLUM_TOK_RBRACE) {
            if (--depth == 0) {
                return i + 1 < p->count && p->tokens[i + 1].kind == PLUM_TOK_FAT_ARROW;
            }
        } else if (k == PLUM_TOK_EOF) {
            return false;
        }
    }
    return false;
}

static PlumExpr *parse_lambda(PlumParser *p) {
    const PlumToken *open = advance(p); /* ( */
    PLUM_ARRAY(PlumParam) params = {0};
    while (!check(p, PLUM_TOK_RPAREN) && !check(p, PLUM_TOK_EOF)) {
        if (!check(p, PLUM_TOK_IDENT)) {
            error_expected(p, "a parameter name");
            break;
        }
        const PlumToken *name = advance(p);
        PlumParam param = {name->as.name, NULL, NULL, name->span, NULL};
        if (match(p, PLUM_TOK_COLON)) {
            param.type = plum_parse_type(p);
        }
        plum_array_push(&params, param);
        if (!match(p, PLUM_TOK_COMMA)) {
            break;
        }
    }
    expect(p, PLUM_TOK_RPAREN, "',' or ')' after the parameters");
    too_many_params(p, params.len, previous(p)->span);
    expect(p, PLUM_TOK_FAT_ARROW, "'=>'");

    PlumExpr *body = NULL;
    PlumStmt *block = NULL;
    if (check(p, PLUM_TOK_LBRACE)) {
        block = parse_block(p);
    } else {
        body = plum_parse_expr(p);
    }
    PlumExpr *e = new_expr(p, PLUM_EXPR_LAMBDA, join(open->span, previous(p)->span));
    e->as.lambda.params = to_arena(p, params.items, params.len, sizeof(PlumParam));
    e->as.lambda.param_count = params.len;
    e->as.lambda.body = body;
    e->as.lambda.block = block;
    plum_array_free(&params);
    return e;
}

/*
 * `( expression )`, or a tuple `(a, b, ...)`. A comma makes a tuple, which
 * has two or more items: `(x)` is x in brackets, and `(x,)` and `()` are
 * mistakes.
 */
static PlumExpr *parse_paren(PlumParser *p) {
    const PlumToken *open = advance(p);
    if (match(p, PLUM_TOK_RPAREN)) {
        error_at(p, join(open->span, previous(p)->span), "E0221",
                 "'()' is not a value; for no value write 'none'");
        return new_expr(p, PLUM_EXPR_ERROR, join(open->span, previous(p)->span));
    }
    PlumExpr *first = plum_parse_expr(p);
    if (!match(p, PLUM_TOK_COMMA)) {
        expect(p, PLUM_TOK_RPAREN, "')'");
        return first;
    }
    PLUM_ARRAY(PlumExpr *) items = {0};
    plum_array_push(&items, first);
    while (!check(p, PLUM_TOK_RPAREN) && !check(p, PLUM_TOK_EOF)) {
        plum_array_push(&items, plum_parse_expr(p));
        if (!match(p, PLUM_TOK_COMMA)) {
            break;
        }
    }
    expect(p, PLUM_TOK_RPAREN, "',' or ')' in the tuple");
    PlumExpr *e = new_expr(p, PLUM_EXPR_TUPLE, join(open->span, previous(p)->span));
    if (items.len < 2 && !p->panic) {
        error_at(p, e->span, "E0221",
                 "a tuple has two or more items; without the ',' this is the value in brackets");
    } else if (items.len > PLUM_MAX_TUPLE) {
        error_at(p, e->span, "E0221",
                 "a tuple can have at most %d items; use a tree with named fields", PLUM_MAX_TUPLE);
    }
    e->as.list.items = to_arena(p, items.items, items.len, sizeof(PlumExpr *));
    e->as.list.count = items.len;
    plum_array_free(&items);
    return e;
}

/*
 * The names a declaration or a for loop takes a tuple apart into:
 * `(a, b)`, `(name, _)`, `((x, y), z)`.
 */
static PlumExpr *parse_binding(PlumParser *p) {
    int depth = p->depth;
    const PlumToken *open = advance(p); /* ( */
    PLUM_ARRAY(PlumExpr *) items = {0};
    while (!check(p, PLUM_TOK_RPAREN) && !check(p, PLUM_TOK_EOF) && deeper(p)) {
        const PlumToken *tok = peek(p);
        if (tok->kind == PLUM_TOK_IDENT) {
            advance(p);
            PlumExpr *name = new_expr(p, PLUM_EXPR_NAME, tok->span);
            name->as.name = tok->as.name;
            plum_array_push(&items, name);
        } else if (tok->kind == PLUM_TOK_UNDERSCORE) {
            advance(p);
            plum_array_push(&items, new_expr(p, PLUM_EXPR_WILDCARD, tok->span));
        } else if (tok->kind == PLUM_TOK_LPAREN) {
            plum_array_push(&items, parse_binding(p));
        } else {
            if (!p->panic) {
                error_at(p, tok->span, "E0221",
                         "taking a tuple apart needs names, '_' or brackets of them, like "
                         "'(name, _)'");
            }
            p->panic = true;
            break;
        }
        if (!match(p, PLUM_TOK_COMMA)) {
            break;
        }
    }
    p->depth = depth;
    expect(p, PLUM_TOK_RPAREN, "',' or ')' after the names");
    PlumExpr *e = new_expr(p, PLUM_EXPR_TUPLE, join(open->span, previous(p)->span));
    if (items.len < 2 && !p->panic) {
        error_at(p, e->span, "E0221",
                 "taking a tuple apart needs two or more names, like '(a, b)'");
    }
    e->as.list.items = to_arena(p, items.items, items.len, sizeof(PlumExpr *));
    e->as.list.count = items.len;
    plum_array_free(&items);
    return e;
}

/* `{ expression }`: a branch of an if expression. */
static PlumExpr *parse_expr_block(PlumParser *p) {
    if (!expect(p, PLUM_TOK_LBRACE, "'{'")) {
        return error_expr(p);
    }
    skip_newlines(p);
    PlumExpr *e = plum_parse_expr(p);
    skip_newlines(p);
    expect(p, PLUM_TOK_RBRACE, "'}' after the expression");
    return e;
}

static PlumExpr *parse_if(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumExpr *cond = plum_parse_expr(p);
    PlumExpr *then = parse_expr_block(p);
    PlumExpr *otherwise = NULL;
    if (check(p, PLUM_TOK_NEWLINE) && peek_at(p, 1)->kind == PLUM_TOK_ELSE) {
        advance(p); /* else may start the next line */
    }
    if (match(p, PLUM_TOK_ELSE)) {
        otherwise = check(p, PLUM_TOK_IF) ? parse_if(p) : parse_expr_block(p);
    } else {
        error_at(p, peek(p)->span, "E0205", "an if expression needs an 'else' branch");
    }
    PlumExpr *e = new_expr(p, PLUM_EXPR_IF, join(kw->span, previous(p)->span));
    e->as.if_.cond = cond;
    e->as.if_.then = then;
    e->as.if_.otherwise = otherwise;
    return e;
}

static void synchronize_arm(PlumParser *p);

/*
 * match subject {
 *     pattern, pattern => expression-or-block
 *     else => ...
 * }
 *
 * or on one line, the arms separated by commas: match x { 1 => a, else => b }.
 * A trailing comma is allowed. After an error in an arm, parsing picks up
 * at the next arm, so one mistake is one error (#202).
 */
static PlumExpr *parse_match(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumExpr *subject = plum_parse_expr(p);
    PLUM_ARRAY(PlumMatchArm) arms = {0};
    if (expect(p, PLUM_TOK_LBRACE, "'{' to start the match arms")) {
        skip_newlines(p);
        while (!check(p, PLUM_TOK_RBRACE) && !check(p, PLUM_TOK_EOF)) {
            size_t start = p->pos;
            PlumMatchArm arm = {NULL, 0, NULL, peek(p)->span};
            PLUM_ARRAY(PlumExpr *) patterns = {0};
            if (!match(p, PLUM_TOK_ELSE)) {
                bool pattern_before = p->pattern;
                p->pattern = true;
                do {
                    plum_array_push(&patterns, plum_parse_expr(p));
                } while (match(p, PLUM_TOK_COMMA));
                p->pattern = pattern_before;
            }
            arm.patterns = to_arena(p, patterns.items, patterns.len, sizeof(PlumExpr *));
            arm.pattern_count = patterns.len;
            plum_array_free(&patterns);
            expect(p, PLUM_TOK_FAT_ARROW, "'=>' after the pattern");
            bool arm_before = p->arm, pattern_before = p->pattern;
            p->pattern = false; /* a lambda in an arm's body is fine */
            if (check(p, PLUM_TOK_LBRACE)) {
                arm.body = parse_block(p);
            } else {
                p->arm = true;
                arm.body = parse_stmt(p);
            }
            p->arm = arm_before;
            p->pattern = pattern_before;
            arm.span = join(arm.span, previous(p)->span);
            plum_array_push(&arms, arm);
            if (p->panic) {
                synchronize_arm(p);
            }
            match(p, PLUM_TOK_COMMA);
            skip_newlines(p);
            if (p->pos == start) {
                advance(p); /* recovery stopped where it began: move on */
            }
        }
        expect(p, PLUM_TOK_RBRACE, "'}' to end the match");
    }
    PlumExpr *e = new_expr(p, PLUM_EXPR_MATCH, join(kw->span, previous(p)->span));
    e->as.match.subject = subject;
    e->as.match.arms = to_arena(p, arms.items, arms.len, sizeof(PlumMatchArm));
    e->as.match.arm_count = arms.len;
    plum_array_free(&arms);
    return e;
}

static PlumExpr *parse_primary(PlumParser *p) {
    const PlumToken *tok = peek(p);
    PlumExpr *e;
    switch (tok->kind) {
    case PLUM_TOK_INT:
        advance(p);
        e = new_expr(p, PLUM_EXPR_INT, tok->span);
        e->as.i = tok->as.i;
        return e;
    case PLUM_TOK_FLOAT:
        advance(p);
        e = new_expr(p, PLUM_EXPR_FLOAT, tok->span);
        e->as.f = tok->as.f;
        return e;
    case PLUM_TOK_STRING:
        advance(p);
        e = new_expr(p, PLUM_EXPR_STRING, tok->span);
        e->as.str.chars = tok->as.str.chars;
        e->as.str.len = tok->as.str.len;
        return e;
    case PLUM_TOK_STRING_HEAD:
        return parse_interp(p);
    case PLUM_TOK_GOOD:
    case PLUM_TOK_BAD:
        advance(p);
        e = new_expr(p, PLUM_EXPR_BOOL, tok->span);
        e->as.b = tok->kind == PLUM_TOK_GOOD;
        return e;
    case PLUM_TOK_NONE:
        advance(p);
        return new_expr(p, PLUM_EXPR_NONE, tok->span);
    case PLUM_TOK_IDENT:
        advance(p);
        e = new_expr(p, PLUM_EXPR_NAME, tok->span);
        e->as.name = tok->as.name;
        return e;
    case PLUM_TOK_SELF:
        advance(p);
        return new_expr(p, PLUM_EXPR_SELF, tok->span);
    case PLUM_TOK_SUPER:
        advance(p);
        return new_expr(p, PLUM_EXPR_SUPER, tok->span);
    case PLUM_TOK_LPAREN:
        if (!p->pattern && at_lambda(p)) {
            return parse_lambda(p);
        }
        return parse_paren(p);
    case PLUM_TOK_LBRACKET:
        return parse_list(p);
    case PLUM_TOK_LBRACE:
        return parse_map(p);
    case PLUM_TOK_IF:
        return parse_if(p);
    case PLUM_TOK_MATCH:
        return parse_match(p);
    case PLUM_TOK_UNDERSCORE:
        advance(p);
        return new_expr(p, PLUM_EXPR_WILDCARD, tok->span);
    case PLUM_TOK_ERROR:
        advance(p);
        p->panic = true; /* the lexer reported it */
        return new_expr(p, PLUM_EXPR_ERROR, tok->span);
    default:
        error_expected(p, "an expression");
        return error_expr(p);
    }
}

static PlumExpr *parse_prefix(PlumParser *p) {
    const PlumToken *tok = peek(p);
    switch (tok->kind) {
    case PLUM_TOK_MINUS:
    case PLUM_TOK_TILDE:
    case PLUM_TOK_NOT: {
        advance(p);
        PlumExpr *operand = parse_prec(p, tok->kind == PLUM_TOK_NOT ? PREC_NOT : PREC_UNARY);
        PlumExpr *e = new_expr(p, PLUM_EXPR_UNARY, join(tok->span, operand->span));
        e->as.unary.op = tok->kind;
        e->as.unary.operand = operand;
        return e;
    }
    case PLUM_TOK_TRY: {
        /* try binds tighter than ??: `try int(s) ?? 0` */
        advance(p);
        PlumExpr *inner = parse_prec(p, PREC_OR);
        PlumExpr *e = new_expr(p, PLUM_EXPR_TRY, join(tok->span, inner->span));
        e->as.inner = inner;
        return e;
    }
    case PLUM_TOK_THROW: {
        /* throw as a value: `x ?? throw E()`, `else => throw E()`. It takes
         * the whole expression after it, as a statement throw does. */
        advance(p);
        PlumExpr *inner = plum_parse_expr(p);
        PlumExpr *e = new_expr(p, PLUM_EXPR_THROW, join(tok->span, inner->span));
        e->as.inner = inner;
        return e;
    }
    case PLUM_TOK_SPAWN: {
        advance(p);
        PlumExpr *inner = parse_prec(p, PREC_POSTFIX);
        if (inner->kind != PLUM_EXPR_CALL && inner->kind != PLUM_EXPR_ERROR) {
            error_at(p, inner->span, "E0206", "spawn needs a function call, like 'spawn work()'");
        }
        PlumExpr *e = new_expr(p, PLUM_EXPR_SPAWN, join(tok->span, inner->span));
        e->as.inner = inner;
        return e;
    }
    default:
        return parse_primary(p);
    }
}

static PlumExpr *parse_call(PlumParser *p, PlumExpr *callee) {
    PLUM_ARRAY(PlumArg) args = {0};
    bool named_seen = false;
    while (!check(p, PLUM_TOK_RPAREN) && !check(p, PLUM_TOK_EOF)) {
        PlumArg arg = {NULL, NULL, peek(p)->span};
        if (check(p, PLUM_TOK_IDENT) && peek_at(p, 1)->kind == PLUM_TOK_COLON) {
            arg.name = advance(p)->as.name;
            advance(p); /* : */
            named_seen = true;
        } else if (named_seen) {
            error_at(p, peek(p)->span, "E0207", "positional arguments must come before named ones");
        }
        arg.value = plum_parse_expr(p);
        arg.span = join(arg.span, arg.value->span);
        plum_array_push(&args, arg);
        if (!match(p, PLUM_TOK_COMMA)) {
            break;
        }
    }
    expect(p, PLUM_TOK_RPAREN, "',' or ')' in the call");
    PlumExpr *e = new_expr(p, PLUM_EXPR_CALL, join(callee->span, previous(p)->span));
    e->as.call.callee = callee;
    e->as.call.args = to_arena(p, args.items, args.len, sizeof(PlumArg));
    e->as.call.arg_count = args.len;
    plum_array_free(&args);
    return e;
}

static bool is_comparison(PlumTokenKind k) {
    return infix_prec(k) == PREC_COMPARE;
}

static PlumExpr *parse_prec_in(PlumParser *p, int min_prec);

/*
 * Just after `Channel[`: is this `Channel[T](...)`, the brackets closed
 * and a call following? Then T is read as a type, so it can be any type
 * (`list[int]`, `(int, str)`, `int?`), not only what reads as a value.
 */
static bool channel_type_ahead(const PlumParser *p, const PlumExpr *left) {
    if (left->kind != PLUM_EXPR_NAME || strcmp(left->as.name, "Channel") != 0) {
        return false;
    }
    int depth = 0;
    for (size_t i = p->pos; i < p->count; i++) {
        switch (p->tokens[i].kind) {
        case PLUM_TOK_LBRACKET:
        case PLUM_TOK_LPAREN:
            depth++;
            break;
        case PLUM_TOK_RPAREN:
            depth--;
            break;
        case PLUM_TOK_RBRACKET:
            if (depth-- == 0) {
                return i + 1 < p->count && p->tokens[i + 1].kind == PLUM_TOK_LPAREN;
            }
            break;
        case PLUM_TOK_EOF:
        case PLUM_TOK_NEWLINE:
        case PLUM_TOK_LBRACE:
        case PLUM_TOK_RBRACE:
            return false;
        default:
            break;
        }
        if (depth < 0) {
            return false;
        }
    }
    return false;
}

/* Each call nests one deeper, and so does each operator applied to the
 * left side (parse_prec_in), since that makes the tree one level taller. */
static PlumExpr *parse_prec(PlumParser *p, int min_prec) {
    int depth = p->depth;
    PlumExpr *e = deeper(p) ? parse_prec_in(p, min_prec) : error_expr(p);
    p->depth = depth;
    return e;
}

static PlumExpr *parse_prec_in(PlumParser *p, int min_prec) {
    PlumExpr *left = parse_prefix(p);

    for (;;) {
        const PlumToken *op = peek(p);
        int prec = infix_prec(op->kind);
        if (prec == PREC_NONE || prec < min_prec) {
            return left;
        }
        if (!deeper(p)) {
            return left;
        }
        advance(p);

        switch (op->kind) {
        case PLUM_TOK_LPAREN:
            left = parse_call(p, left);
            continue;
        case PLUM_TOK_LBRACKET: {
            if (channel_type_ahead(p, left)) {
                /* Channel[T](...): T is any type, like list[int] or (int, str) */
                PlumType *type = plum_parse_type(p);
                expect(p, PLUM_TOK_RBRACKET, "']' after the channel's type");
                PlumExpr *e = new_expr(p, PLUM_EXPR_INDEX, join(left->span, previous(p)->span));
                e->as.index.object = left;
                e->as.index.type = type;
                left = e;
                continue;
            }
            PlumExpr *index;
            if (check(p, PLUM_TOK_DOT_DOT) || check(p, PLUM_TOK_DOT_DOT_EQ)) {
                /* xs[..3]: a slice from the start */
                const PlumToken *dots = advance(p);
                PlumExpr *high = parse_prec(p, PREC_RANGE + 1);
                index = new_expr(p, PLUM_EXPR_RANGE, join(dots->span, high->span));
                index->as.range.high = high;
                index->as.range.inclusive = dots->kind == PLUM_TOK_DOT_DOT_EQ;
            } else {
                index = plum_parse_expr(p);
            }
            expect(p, PLUM_TOK_RBRACKET, "']'");
            PlumExpr *e = new_expr(p, PLUM_EXPR_INDEX, join(left->span, previous(p)->span));
            e->as.index.object = left;
            e->as.index.index = index;
            left = e;
            continue;
        }
        case PLUM_TOK_DOT:
        case PLUM_TOK_QUESTION_DOT: {
            if (!check(p, PLUM_TOK_IDENT) && !check(p, PLUM_TOK_INT)) {
                error_expected(p, "a field or method name after '.'");
                return left;
            }
            const PlumToken *name = advance(p);
            PlumExpr *e = new_expr(p, PLUM_EXPR_FIELD, join(left->span, name->span));
            e->as.field.object = left;
            if (name->kind == PLUM_TOK_INT) {
                char number[24]; /* t.0: a tuple's item */
                snprintf(number, sizeof number, "%lld", (long long)name->as.i);
                e->as.field.name = plum_intern_cstr(p->names, number);
            } else {
                e->as.field.name = name->as.name;
            }
            e->as.field.optional = op->kind == PLUM_TOK_QUESTION_DOT;
            left = e;
            continue;
        }
        case PLUM_TOK_AS:
        case PLUM_TOK_IS: {
            PlumType *type = plum_parse_type(p);
            PlumExpr *e = new_expr(p, op->kind == PLUM_TOK_AS ? PLUM_EXPR_AS : PLUM_EXPR_IS,
                                   join(left->span, type->span));
            e->as.cast.value = left;
            e->as.cast.type = type;
            left = e;
            break;
        }
        case PLUM_TOK_DOT_DOT:
        case PLUM_TOK_DOT_DOT_EQ: {
            if (op->kind == PLUM_TOK_DOT_DOT && check(p, PLUM_TOK_RBRACKET)) {
                /* xs[1..]: a slice to the end; the checker allows it only
                 * as a slice */
                PlumExpr *e = new_expr(p, PLUM_EXPR_RANGE, join(left->span, op->span));
                e->as.range.low = left;
                left = e;
                continue;
            }
            PlumExpr *high = parse_prec(p, prec + 1);
            PlumExpr *e = new_expr(p, PLUM_EXPR_RANGE, join(left->span, high->span));
            e->as.range.low = left;
            e->as.range.high = high;
            e->as.range.inclusive = op->kind == PLUM_TOK_DOT_DOT_EQ;
            /* `step` is a keyword only here, right after a range, so it
             * stays free as a name everywhere else. */
            if (check(p, PLUM_TOK_IDENT) && strcmp(peek(p)->as.name, "step") == 0) {
                advance(p);
                e->as.range.step = parse_prec(p, prec + 1);
                e->span = join(e->span, e->as.range.step->span);
            }
            left = e;
            if (check(p, PLUM_TOK_DOT_DOT) || check(p, PLUM_TOK_DOT_DOT_EQ)) {
                error_at(p, peek(p)->span, "E0203", "ranges can't be chained");
            }
            continue;
        }
        default: {
            /* ** groups right to left; everything else left to right. */
            int next = op->kind == PLUM_TOK_STAR_STAR ? PREC_UNARY : prec + 1;
            PlumExpr *right = parse_prec(p, next);
            PlumExpr *e = new_expr(p, PLUM_EXPR_BINARY, join(left->span, right->span));
            e->as.binary.op = op->kind;
            e->as.binary.left = left;
            e->as.binary.right = right;
            left = e;
            break;
        }
        }

        if (prec == PREC_COMPARE && is_comparison(peek(p)->kind)) {
            error_at(p, peek(p)->span, "E0202",
                     "comparisons can't be chained; write 'a < b and b < c' instead");
        }
    }
}

PlumExpr *plum_parse_expr(PlumParser *p) {
    return parse_prec(p, PREC_COALESCE);
}

/* ------------------------------------------------------------------ */
/* Statements                                                          */
/* ------------------------------------------------------------------ */

static PlumStmt *new_stmt(PlumParser *p, PlumStmtKind kind, PlumSpan span) {
    PlumStmt *s = plum_arena_alloc_zeroed(p->arena, sizeof *s);
    s->kind = kind;
    s->span = span;
    return s;
}

/* Finish a statement's span at the last token it used. */
static PlumStmt *finish(PlumParser *p, PlumStmt *s) {
    s->span = join(s->span, previous(p)->span);
    return s;
}

/*
 * After an error, skip to the end of the statement: the next newline or
 * '}' outside any brackets opened while skipping. Braces stay balanced, so
 * the enclosing block still ends where it should.
 */
static void synchronize(PlumParser *p) {
    if (previous(p)->kind == PLUM_TOK_NEWLINE) {
        /* The statement with the error still ended at its newline; the
         * next statement is fine to parse. */
        p->panic = false;
        return;
    }
    int depth = 0;
    while (!check(p, PLUM_TOK_EOF)) {
        PlumTokenKind k = peek(p)->kind;
        if (depth == 0 && (k == PLUM_TOK_NEWLINE || k == PLUM_TOK_RBRACE)) {
            break;
        }
        if (k == PLUM_TOK_LBRACE || k == PLUM_TOK_LPAREN || k == PLUM_TOK_LBRACKET) {
            depth++;
        } else if ((k == PLUM_TOK_RBRACE || k == PLUM_TOK_RPAREN || k == PLUM_TOK_RBRACKET) &&
                   depth > 0) {
            depth--;
        }
        advance(p);
    }
    p->panic = false;
}

/*
 * After an error in a match arm, skip to the next arm: past the next ','
 * or newline, or to the '}' that ends the match, outside any brackets
 * opened while skipping.
 */
static void synchronize_arm(PlumParser *p) {
    PlumTokenKind before = previous(p)->kind;
    if (before != PLUM_TOK_NEWLINE && before != PLUM_TOK_COMMA) {
        int depth = 0;
        while (!check(p, PLUM_TOK_EOF)) {
            PlumTokenKind k = peek(p)->kind;
            if (depth == 0 &&
                (k == PLUM_TOK_NEWLINE || k == PLUM_TOK_COMMA || k == PLUM_TOK_RBRACE)) {
                break;
            }
            if (k == PLUM_TOK_LBRACE || k == PLUM_TOK_LPAREN || k == PLUM_TOK_LBRACKET) {
                depth++;
            } else if ((k == PLUM_TOK_RBRACE || k == PLUM_TOK_RPAREN || k == PLUM_TOK_RBRACKET) &&
                       depth > 0) {
                depth--;
            }
            advance(p);
        }
    }
    p->panic = false;
}

/*
 * A statement ends at a newline, or just before '}' or the end of the
 * file; the statement of a match arm also just before the ',' that
 * separates it from the next arm.
 */
static void end_statement(PlumParser *p) {
    if (match(p, PLUM_TOK_NEWLINE) || check(p, PLUM_TOK_RBRACE) || check(p, PLUM_TOK_EOF) ||
        (p->arm && check(p, PLUM_TOK_COMMA))) {
        return;
    }
    error_expected(p, "the end of the statement");
}

static const char *expect_name(PlumParser *p, const char *what) {
    if (check(p, PLUM_TOK_IDENT)) {
        return advance(p)->as.name;
    }
    error_expected(p, what);
    return plum_intern_cstr(p->names, "<error>");
}

/*
 * After a block's '{' was found missing: if the lexer reported a '}' with
 * no matching '{' later on, it is that '{''s partner. Take its report back
 * (the missing '{' is the one mistake) and return true.
 */
static bool take_unmatched_brace(PlumParser *p) {
    uint32_t at = peek(p)->span.offset;
    PlumDiagList *diags = p->diags;
    for (size_t i = 0; i < diags->items.len; i++) {
        PlumDiag *d = &diags->items.items[i];
        if (d->span.offset > at && strcmp(d->code, "E0132") == 0 && d->message[1] == '}') {
            plum_free(d->message);
            memmove(d, d + 1, (diags->items.len - i - 1) * sizeof *d);
            diags->items.len--;
            diags->errors--;
            return true;
        }
    }
    return false;
}

/* `{ statements }` */
static PlumStmt *parse_block(PlumParser *p) {
    const PlumToken *open = peek(p);
    PlumStmt *block = new_stmt(p, PLUM_STMT_BLOCK, open->span);
    if (!expect(p, PLUM_TOK_LBRACE, "'{'")) {
        /* `if x > 1` with the '{' forgotten at the end of the line: the
         * block still ends at the '}' the lexer found unmatched. */
        if (!check(p, PLUM_TOK_NEWLINE) || !take_unmatched_brace(p)) {
            return block;
        }
        p->panic = false;
    }
    PLUM_ARRAY(PlumStmt *) stmts = {0};
    bool arm = p->arm;
    p->arm = false; /* the statements of a block end at newlines */
    skip_newlines(p);
    while (!check(p, PLUM_TOK_RBRACE) && !check(p, PLUM_TOK_EOF)) {
        size_t start = p->pos;
        PlumStmt *s = parse_stmt(p);
        plum_array_push(&stmts, s);
        if (p->panic) {
            synchronize(p);
        }
        if (p->pos == start) {
            advance(p); /* recovery stopped where it began: move on */
        }
        skip_newlines(p);
    }
    expect(p, PLUM_TOK_RBRACE, "'}' to close the block");
    p->arm = arm;
    block->as.block.stmts = to_arena(p, stmts.items, stmts.len, sizeof(PlumStmt *));
    block->as.block.count = stmts.len;
    plum_array_free(&stmts);
    return finish(p, block);
}

/* `else` may follow '}' on the same line or on the next one. */
static bool match_else(PlumParser *p) {
    if (check(p, PLUM_TOK_NEWLINE) && peek_at(p, 1)->kind == PLUM_TOK_ELSE) {
        advance(p);
    }
    return match(p, PLUM_TOK_ELSE);
}

static PlumStmt *parse_if_stmt(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumStmt *s;
    if (match(p, PLUM_TOK_PLANT)) {
        /* if plant name = optional { } */
        s = new_stmt(p, PLUM_STMT_IF_PLANT, kw->span);
        s->as.if_.name = expect_name(p, "a name after 'if plant'");
        expect(p, PLUM_TOK_EQ, "'=' and the optional value to unwrap");
        s->as.if_.value = plum_parse_expr(p);
    } else {
        s = new_stmt(p, PLUM_STMT_IF, kw->span);
        s->as.if_.cond = plum_parse_expr(p);
    }
    s->as.if_.then = parse_block(p);
    if (match_else(p)) {
        s->as.if_.otherwise = check(p, PLUM_TOK_IF) ? parse_if_stmt(p) : parse_block(p);
    }
    return finish(p, s);
}

static PlumStmt *parse_for(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumStmt *s = new_stmt(p, PLUM_STMT_FOR, kw->span);
    const char *wildcard = plum_intern_cstr(p->names, "_");
    if (check(p, PLUM_TOK_LPAREN)) {
        s->as.for_.first_pattern = parse_binding(p); /* for (k, v) in pairs */
    } else {
        s->as.for_.first = match(p, PLUM_TOK_UNDERSCORE) ? wildcard : expect_name(p, "a loop name");
    }
    if (match(p, PLUM_TOK_COMMA)) {
        if (check(p, PLUM_TOK_LPAREN)) {
            s->as.for_.second_pattern = parse_binding(p); /* for i, (a, b) in */
        } else {
            s->as.for_.second =
                match(p, PLUM_TOK_UNDERSCORE) ? wildcard : expect_name(p, "a second loop name");
        }
    }
    expect(p, PLUM_TOK_IN, "'in'");
    s->as.for_.iterable = plum_parse_expr(p);
    s->as.for_.body = parse_block(p);
    return finish(p, s);
}

static PlumStmt *parse_try_stmt(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumStmt *s = new_stmt(p, PLUM_STMT_TRY, kw->span);
    s->as.try_.body = parse_block(p);
    PLUM_ARRAY(PlumCatch) catches = {0};
    for (;;) {
        if (check(p, PLUM_TOK_NEWLINE) && peek_at(p, 1)->kind == PLUM_TOK_CATCH) {
            advance(p);
        }
        if (!check(p, PLUM_TOK_CATCH)) {
            break;
        }
        const PlumToken *c = advance(p);
        PlumCatch handler = {NULL, NULL, NULL, c->span, NULL, NULL};
        handler.name = expect_name(p, "a name for the error, like 'catch e'");
        if (match(p, PLUM_TOK_COLON)) {
            handler.type = plum_parse_type(p);
        }
        handler.body = parse_block(p);
        handler.span = join(c->span, previous(p)->span);
        plum_array_push(&catches, handler);
    }
    if (check(p, PLUM_TOK_NEWLINE) && peek_at(p, 1)->kind == PLUM_TOK_FINALLY) {
        advance(p);
    }
    if (match(p, PLUM_TOK_FINALLY)) {
        s->as.try_.finally = parse_block(p);
    }
    if (catches.len == 0 && s->as.try_.finally == NULL) {
        error_at(p, kw->span, "E0212", "a try block needs at least one 'catch' or a 'finally'");
    }
    s->as.try_.catches = to_arena(p, catches.items, catches.len, sizeof(PlumCatch));
    s->as.try_.catch_count = catches.len;
    plum_array_free(&catches);
    return finish(p, s);
}

/* `(name: type = default, ...)` for functions and methods. */
static void parse_params(PlumParser *p, PlumParam **out, size_t *count) {
    PLUM_ARRAY(PlumParam) params = {0};
    expect(p, PLUM_TOK_LPAREN, "'(' and the parameters");
    bool defaults_seen = false;
    while (!check(p, PLUM_TOK_RPAREN) && !check(p, PLUM_TOK_EOF)) {
        const PlumToken *name = peek(p);
        PlumParam param = {expect_name(p, "a parameter name"), NULL, NULL, name->span, NULL};
        if (expect(p, PLUM_TOK_COLON, "':' and the parameter's type")) {
            param.type = plum_parse_type(p);
        }
        if (match(p, PLUM_TOK_EQ)) {
            param.fallback = plum_parse_expr(p);
            defaults_seen = true;
        } else if (defaults_seen && !p->panic) {
            error_at(p, name->span, "E0211", "parameters with defaults must come last");
        }
        param.span = join(name->span, previous(p)->span);
        plum_array_push(&params, param);
        if (!match(p, PLUM_TOK_COMMA) || p->panic) {
            break;
        }
    }
    expect(p, PLUM_TOK_RPAREN, "',' or ')' after the parameters");
    too_many_params(p, params.len, previous(p)->span);
    *out = to_arena(p, params.items, params.len, sizeof(PlumParam));
    *count = params.len;
    plum_array_free(&params);
}

/*
 * branch name(params) -> Result { body }
 * branch name(params) -> Result => expression
 * branch name(params) -> Result          (trait methods only: no body)
 */
static PlumBranch parse_branch_decl(PlumParser *p, bool body_optional) {
    PlumBranch b;
    memset(&b, 0, sizeof b);
    PlumSpan start = previous(p)->span; /* `branch` */
    b.name = expect_name(p, "the function's name");
    parse_params(p, &b.params, &b.param_count);
    if (match(p, PLUM_TOK_ARROW)) {
        b.result = plum_parse_type(p);
    }
    if (match(p, PLUM_TOK_FAT_ARROW)) {
        b.arrow = plum_parse_expr(p);
    } else if (check(p, PLUM_TOK_LBRACE)) {
        b.body = parse_block(p);
    } else if (!body_optional) {
        error_expected(p, "'{' or '=>' and the function's body");
    }
    b.span = join(start, previous(p)->span);
    return b;
}

static PlumStmt *parse_branch(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumStmt *s = new_stmt(p, PLUM_STMT_BRANCH, kw->span);
    s->as.branch = parse_branch_decl(p, false);
    return finish(p, s);
}

/*
 * foreign "libname", "other-name" {
 *     branch name(params) -> Result
 * }
 * C functions (spec 15, docs/ffi.md). `foreign` is a keyword only here,
 * at the start of a top-level statement and before a string; everywhere
 * else it is an ordinary name.
 */
static bool at_foreign(const PlumParser *p) {
    const PlumToken *t = peek(p);
    PlumTokenKind next = peek_at(p, 1)->kind;
    return t->kind == PLUM_TOK_IDENT && strcmp(t->as.name, "foreign") == 0 &&
           (next == PLUM_TOK_STRING || next == PLUM_TOK_STRING_HEAD);
}

/* The block's functions, each a top-level BRANCH statement, into *out;
 * returns how many. */
static size_t parse_foreign(PlumParser *p, PlumStmt ***out) {
    const PlumToken *kw = advance(p);
    PlumForeign *block = plum_arena_alloc_zeroed(p->arena, sizeof *block);
    PLUM_ARRAY(const char *) libs = {0};
    PLUM_ARRAY(PlumSpan) spans = {0};
    do {
        const PlumToken *t = peek(p);
        if (t->kind != PLUM_TOK_STRING) {
            if (t->kind == PLUM_TOK_STRING_HEAD) {
                error_at(p, t->span, "E0802",
                         "a library's name is plain text, without {...} in it");
            } else {
                error_expected(p, "the library's name, as a string");
            }
            break;
        }
        advance(p);
        bool control = false;
        for (size_t i = 0; i < t->as.str.len; i++) {
            control = control || (unsigned char)t->as.str.chars[i] < 0x20;
        }
        if (t->as.str.len == 0 || control) {
            error_at(p, t->span, "E0802",
                     "a library's name can't be empty, or hold a line break or another control "
                     "character");
        }
        plum_array_push(&libs, plum_arena_strndup(p->arena, t->as.str.chars, t->as.str.len));
        plum_array_push(&spans, t->span);
    } while (match(p, PLUM_TOK_COMMA));
    block->libraries = to_arena(p, libs.items, libs.len, sizeof(const char *));
    block->library_spans = to_arena(p, spans.items, spans.len, sizeof(PlumSpan));
    block->library_count = libs.len;
    plum_array_free(&libs);
    plum_array_free(&spans);

    PLUM_ARRAY(PlumStmt *) fns = {0};
    if (!p->panic && expect(p, PLUM_TOK_LBRACE, "'{' and the foreign functions")) {
        skip_newlines(p);
        while (!check(p, PLUM_TOK_RBRACE) && !check(p, PLUM_TOK_EOF)) {
            size_t start = p->pos;
            if (check(p, PLUM_TOK_BRANCH)) {
                const PlumToken *b = advance(p);
                PlumStmt *s = new_stmt(p, PLUM_STMT_BRANCH, b->span);
                s->as.branch = parse_branch_decl(p, true);
                s->as.branch.foreign = block;
                finish(p, s);
                if (s->as.branch.body != NULL || s->as.branch.arrow != NULL) {
                    PlumSpan at = s->as.branch.body != NULL ? s->as.branch.body->span
                                                            : s->as.branch.arrow->span;
                    error_at(p, at, "E0802",
                             "a foreign function has no body: it is the C function '%s'",
                             s->as.branch.name);
                }
                plum_array_push(&fns, s);
                end_statement(p);
            } else {
                error_at(p, peek(p)->span, "E0802",
                         "a foreign block holds only functions without a body, like "
                         "'branch name(x: int) -> int'");
                /* the rest of the line, brackets and all */
                int depth = 0;
                while (!check(p, PLUM_TOK_EOF) &&
                       (depth > 0 || (!check(p, PLUM_TOK_NEWLINE) && !check(p, PLUM_TOK_RBRACE)))) {
                    PlumTokenKind k = advance(p)->kind;
                    depth += k == PLUM_TOK_LBRACE || k == PLUM_TOK_LPAREN || k == PLUM_TOK_LBRACKET;
                    depth -= depth > 0 && (k == PLUM_TOK_RBRACE || k == PLUM_TOK_RPAREN ||
                                           k == PLUM_TOK_RBRACKET);
                }
                p->panic = false;
            }
            if (p->panic) {
                synchronize(p);
            }
            if (p->pos == start) {
                advance(p); /* recovery stopped where it began: move on */
            }
            skip_newlines(p);
        }
        expect(p, PLUM_TOK_RBRACE, "'}' to end the foreign block");
    }
    block->span = join(kw->span, previous(p)->span);
    if (fns.len == 0) {
        error_at(p, block->span, "E0802",
                 "this foreign block declares no functions; add one, like "
                 "'branch name(x: int) -> int'");
    }
    *out = to_arena(p, fns.items, fns.len, sizeof(PlumStmt *));
    size_t count = fns.len;
    plum_array_free(&fns);
    return count;
}

/* tree Name : Parent, Trait { fields and methods } -- and trait, without fields. */
static PlumStmt *parse_tree(PlumParser *p, bool is_trait) {
    const PlumToken *kw = advance(p);
    PlumStmt *s = new_stmt(p, is_trait ? PLUM_STMT_TRAIT : PLUM_STMT_TREE, kw->span);
    s->as.tree.name = expect_name(p, is_trait ? "the trait's name" : "the tree's name");

    PLUM_ARRAY(PlumType *) supers = {0};
    if (match(p, PLUM_TOK_COLON)) {
        do {
            plum_array_push(&supers, plum_parse_type(p));
        } while (match(p, PLUM_TOK_COMMA));
    }

    PLUM_ARRAY(PlumField) fields = {0};
    PLUM_ARRAY(PlumBranch) methods = {0};
    if (expect(p, PLUM_TOK_LBRACE, "'{' to start the body")) {
        skip_newlines(p);
        while (!check(p, PLUM_TOK_RBRACE) && !check(p, PLUM_TOK_EOF)) {
            size_t start = p->pos;
            if (!check(p, PLUM_TOK_IDENT) && peek_at(p, 1)->kind == PLUM_TOK_COLON && !is_trait &&
                plum_token_kind_text(peek(p)->kind)[0] != '\'') {
                /* kind: Kind -- a keyword can't name a field */
                error_at(p, peek(p)->span, "E0217",
                         "'%s' is a keyword, so it can't be a field's name; try '%s_' or "
                         "another name",
                         plum_token_kind_text(peek(p)->kind), plum_token_kind_text(peek(p)->kind));
                while (!check(p, PLUM_TOK_NEWLINE) && !check(p, PLUM_TOK_RBRACE) &&
                       !check(p, PLUM_TOK_EOF)) {
                    advance(p); /* the rest of this field */
                }
                p->panic = false;
            } else if (match(p, PLUM_TOK_BRANCH)) {
                plum_array_push(&methods, parse_branch_decl(p, is_trait));
                end_statement(p);
            } else if (check(p, PLUM_TOK_IDENT) && !is_trait) {
                const PlumToken *name = advance(p);
                PlumField field = {name->as.name, NULL, NULL, false, name->span};
                if (expect(p, PLUM_TOK_COLON, "':' and the field's type")) {
                    field.weak = match(p, PLUM_TOK_WEAK);
                    field.type = plum_parse_type(p);
                    if (match(p, PLUM_TOK_EQ)) {
                        field.fallback = plum_parse_expr(p);
                    }
                } else {
                    /* the tree still has the field, of no type yet */
                    field.type = new_type(p, PLUM_TYPE_ERROR, name->span);
                }
                field.span = join(name->span, previous(p)->span);
                plum_array_push(&fields, field);
                end_statement(p);
            } else if ((check(p, PLUM_TOK_PLANT) || check(p, PLUM_TOK_ROOT)) && !is_trait) {
                error_at(p, peek(p)->span, "E0213",
                         "fields are written without '%s': 'name: type = value'",
                         plum_token_kind_text(peek(p)->kind));
            } else {
                error_expected(p, is_trait ? "a method ('branch ...')"
                                           : "a field ('name: type') or a method ('branch ...')");
            }
            if (p->panic) {
                synchronize(p);
            }
            if (p->pos == start) {
                advance(p); /* recovery stopped where it began (at a keyword): move on */
            }
            skip_newlines(p);
        }
        expect(p, PLUM_TOK_RBRACE, "'}' to end the body");
    }

    s->as.tree.supers = to_arena(p, supers.items, supers.len, sizeof(PlumType *));
    s->as.tree.super_count = supers.len;
    s->as.tree.fields = to_arena(p, fields.items, fields.len, sizeof(PlumField));
    s->as.tree.field_count = fields.len;
    s->as.tree.methods = to_arena(p, methods.items, methods.len, sizeof(PlumBranch));
    s->as.tree.method_count = methods.len;
    plum_array_free(&supers);
    plum_array_free(&fields);
    plum_array_free(&methods);
    return finish(p, s);
}

/* kind Name { Case, Case(name: type), ... } -- cases split by ',' or newlines. */
static PlumStmt *parse_kind(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumStmt *s = new_stmt(p, PLUM_STMT_KIND, kw->span);
    s->as.kind.name = expect_name(p, "the kind's name");
    PLUM_ARRAY(PlumCase) cases = {0};
    if (expect(p, PLUM_TOK_LBRACE, "'{' and the cases")) {
        skip_newlines(p);
        while (!check(p, PLUM_TOK_RBRACE) && !check(p, PLUM_TOK_EOF)) {
            const PlumToken *name = peek(p);
            PlumCase c = {expect_name(p, "a case name"), NULL, 0, name->span};
            if (check(p, PLUM_TOK_LPAREN)) {
                parse_params(p, &c.params, &c.param_count);
            }
            c.span = join(name->span, previous(p)->span);
            plum_array_push(&cases, c);
            if (p->panic) {
                synchronize(p);
            }
            if (!match(p, PLUM_TOK_COMMA) && !check(p, PLUM_TOK_NEWLINE)) {
                break;
            }
            skip_newlines(p);
        }
        skip_newlines(p);
        expect(p, PLUM_TOK_RBRACE, "',' or '}' after the case");
    }
    if (cases.len == 0 && !p->panic) {
        error_at(p, kw->span, "E0214", "a kind needs at least one case");
    }
    s->as.kind.cases = to_arena(p, cases.items, cases.len, sizeof(PlumCase));
    s->as.kind.case_count = cases.len;
    plum_array_free(&cases);
    return finish(p, s);
}

/*
 * seed math | seed net.http as web | seed ./models/user | seed ../lib/x
 * seed math { sqrt, PI }
 */
/* Is `tok` a keyword (a word, unlike punctuation)? */
static bool keyword_word(const PlumToken *tok) {
    if (tok->kind == PLUM_TOK_IDENT) {
        return false;
    }
    const char *text = plum_token_kind_text(tok->kind);
    for (const char *c = text; *c != '\0'; c++) {
        if (*c < 'a' || *c > 'z') {
            return false;
        }
    }
    return text[0] != '\0';
}

static PlumStmt *parse_seed(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumStmt *s = new_stmt(p, PLUM_STMT_SEED, kw->span);
    PLUM_ARRAY(char) path = {0};

    if (check(p, PLUM_TOK_DOT) || check(p, PLUM_TOK_DOT_DOT)) {
        /* A relative path: ./a/b or ../a/b, segments joined by '/'. */
        while (check(p, PLUM_TOK_DOT) || check(p, PLUM_TOK_DOT_DOT)) {
            const char *dots = advance(p)->kind == PLUM_TOK_DOT ? "./" : "../";
            if (!expect(p, PLUM_TOK_SLASH, "'/' in the path")) {
                break;
            }
            for (const char *c = dots; *c; c++) {
                plum_array_push(&path, *c);
            }
        }
        do {
            /* a file may be named like a keyword: ./models/plant */
            const char *seg =
                keyword_word(peek(p))
                    ? plum_intern_cstr(p->names, plum_token_kind_text(advance(p)->kind))
                    : expect_name(p, "a file name in the path");
            for (const char *c = seg; *c; c++) {
                plum_array_push(&path, *c);
            }
            if (!check(p, PLUM_TOK_SLASH)) {
                break;
            }
            advance(p);
            plum_array_push(&path, '/');
        } while (!p->panic);
    } else {
        do {
            const char *seg = expect_name(p, "a module name");
            if (path.len > 0) {
                plum_array_push(&path, '.');
            }
            for (const char *c = seg; *c; c++) {
                plum_array_push(&path, *c);
            }
        } while (match(p, PLUM_TOK_DOT) && !p->panic);
    }
    s->as.seed.path = plum_intern(p->names, path.items ? path.items : "", path.len);
    plum_array_free(&path);

    if (match(p, PLUM_TOK_AS)) {
        s->as.seed.alias = expect_name(p, "a name after 'as'");
    }
    if (match(p, PLUM_TOK_LBRACE)) {
        PLUM_ARRAY(const char *) names = {0};
        while (!check(p, PLUM_TOK_RBRACE) && !check(p, PLUM_TOK_EOF)) {
            plum_array_push(&names, expect_name(p, "a name to import"));
            if (!match(p, PLUM_TOK_COMMA) || p->panic) {
                break;
            }
        }
        expect(p, PLUM_TOK_RBRACE, "',' or '}' after the names");
        s->as.seed.names = to_arena(p, names.items, names.len, sizeof(const char *));
        s->as.seed.name_count = names.len;
        plum_array_free(&names);
    }
    return finish(p, s);
}

static bool is_assign_op(PlumTokenKind k) {
    switch (k) {
    case PLUM_TOK_EQ:
    case PLUM_TOK_PLUS_EQ:
    case PLUM_TOK_MINUS_EQ:
    case PLUM_TOK_STAR_EQ:
    case PLUM_TOK_SLASH_EQ:
    case PLUM_TOK_SLASH_SLASH_EQ:
    case PLUM_TOK_PERCENT_EQ:
    case PLUM_TOK_STAR_STAR_EQ:
    case PLUM_TOK_AMP_EQ:
    case PLUM_TOK_PIPE_EQ:
    case PLUM_TOK_CARET_EQ:
    case PLUM_TOK_LESS_LESS_EQ:
    case PLUM_TOK_GREATER_GREATER_EQ:
        return true;
    default:
        return false;
    }
}

/* Is a tuple made only of names, `_` and tuples of them? */
static bool names_only(const PlumExpr *e) {
    for (size_t i = 0; i < e->as.list.count; i++) {
        const PlumExpr *item = e->as.list.items[i];
        if (item->kind != PLUM_EXPR_NAME && item->kind != PLUM_EXPR_WILDCARD &&
            !(item->kind == PLUM_EXPR_TUPLE && names_only(item))) {
            return false;
        }
    }
    return true;
}

/* An expression statement, or an assignment if '=' or `op=` follows. */
static PlumStmt *parse_expr_or_assign(PlumParser *p) {
    PlumExpr *target = plum_parse_expr(p);
    if (!is_assign_op(peek(p)->kind)) {
        PlumStmt *s = new_stmt(p, PLUM_STMT_EXPR, target->span);
        s->as.expr = target;
        return s;
    }
    const PlumToken *op = advance(p);
    bool assignable = target->kind == PLUM_EXPR_NAME || target->kind == PLUM_EXPR_INDEX ||
                      (target->kind == PLUM_EXPR_FIELD && !target->as.field.optional &&
                       !isdigit((unsigned char)target->as.field.name[0])) ||
                      target->kind == PLUM_EXPR_ERROR;
    if (target->kind == PLUM_EXPR_TUPLE) {
        /* (a, b) = (b, a): names, `_` and brackets of them */
        if (op->kind != PLUM_TOK_EQ) {
            error_at(p, op->span, "E0209", "'%s' can't be used on a tuple; write '='",
                     plum_token_kind_text(op->kind));
        } else if (!names_only(target)) {
            error_at(p, target->span, "E0209",
                     "to take a tuple apart into variables, write their names, or '_', like "
                     "'(a, b) = pair'");
        }
    } else if (target->kind == PLUM_EXPR_FIELD &&
               isdigit((unsigned char)target->as.field.name[0])) {
        error_at(p, target->span, "E0209",
                 "a tuple's items can't be changed one at a time; make a new tuple");
    } else if (!assignable) {
        error_at(p, target->span, "E0209",
                 "can't assign to this; the left of '%s' must be a name, a field or an index",
                 plum_token_kind_text(op->kind));
    }
    PlumStmt *s = new_stmt(p, PLUM_STMT_ASSIGN, target->span);
    s->as.assign.op = op->kind;
    s->as.assign.target = target;
    s->as.assign.value = plum_parse_expr(p);
    return finish(p, s);
}

static PlumStmt *parse_decl(PlumParser *p) {
    const PlumToken *kw = advance(p);
    PlumStmt *s = new_stmt(p, PLUM_STMT_DECL, kw->span);
    s->as.decl.constant = kw->kind == PLUM_TOK_ROOT;
    if (check(p, PLUM_TOK_LPAREN)) {
        s->as.decl.pattern = parse_binding(p); /* plant (a, b) = pair */
    } else {
        s->as.decl.name = expect_name(p, "a name");
    }
    if (match(p, PLUM_TOK_COLON)) {
        s->as.decl.type = plum_parse_type(p);
    }
    if (match(p, PLUM_TOK_EQ)) {
        s->as.decl.value = plum_parse_expr(p);
    } else if (!p->panic) {
        const char *word = plum_token_kind_text(kw->kind);
        const char *name = s->as.decl.name != NULL ? s->as.decl.name : "(a, b)";
        error_at(p, peek(p)->span, "E0210", "'%s %s' needs a value: %s %s = ...", word, name, word,
                 name);
    }
    return finish(p, s);
}

static PlumStmt *parse_stmt_in(PlumParser *p);

/* A statement nests one deeper: blocks inside blocks. */
static PlumStmt *parse_stmt(PlumParser *p) {
    int depth = p->depth;
    PlumStmt *s;
    if (deeper(p)) {
        s = parse_stmt_in(p);
    } else {
        s = new_stmt(p, PLUM_STMT_EXPR, peek(p)->span);
        s->as.expr = error_expr(p);
    }
    p->depth = depth;
    return s;
}

static PlumStmt *parse_stmt_in(PlumParser *p) {
    const PlumToken *tok = peek(p);
    PlumStmt *s;
    switch (tok->kind) {
    case PLUM_TOK_PLANT:
    case PLUM_TOK_ROOT:
        s = parse_decl(p);
        break;
    case PLUM_TOK_IF:
        return parse_if_stmt(p);
    case PLUM_TOK_WHILE: {
        advance(p);
        s = new_stmt(p, PLUM_STMT_WHILE, tok->span);
        if (match(p, PLUM_TOK_PLANT)) {
            /* while plant name = optional { }: until it is none */
            s->as.while_.name = expect_name(p, "a name after 'while plant'");
            expect(p, PLUM_TOK_EQ, "'=' and the optional value to unwrap");
            s->as.while_.value = plum_parse_expr(p);
        } else {
            s->as.while_.cond = plum_parse_expr(p);
        }
        s->as.while_.body = parse_block(p);
        return finish(p, s);
    }
    case PLUM_TOK_FOR:
        return parse_for(p);
    case PLUM_TOK_BREAK:
    case PLUM_TOK_CONTINUE:
        advance(p);
        s = new_stmt(p, tok->kind == PLUM_TOK_BREAK ? PLUM_STMT_BREAK : PLUM_STMT_CONTINUE,
                     tok->span);
        break;
    case PLUM_TOK_RETURN:
        advance(p);
        s = new_stmt(p, PLUM_STMT_RETURN, tok->span);
        if (!check(p, PLUM_TOK_NEWLINE) && !check(p, PLUM_TOK_RBRACE) && !check(p, PLUM_TOK_EOF)) {
            s->as.expr = plum_parse_expr(p);
        }
        finish(p, s);
        break;
    case PLUM_TOK_THROW:
        advance(p);
        s = new_stmt(p, PLUM_STMT_THROW, tok->span);
        s->as.expr = plum_parse_expr(p);
        finish(p, s);
        break;
    case PLUM_TOK_TRY:
        if (peek_at(p, 1)->kind == PLUM_TOK_LBRACE) {
            return parse_try_stmt(p);
        }
        s = parse_expr_or_assign(p); /* `try risky()` */
        break;
    case PLUM_TOK_BRANCH:
        return parse_branch(p);
    case PLUM_TOK_TREE:
        return parse_tree(p, false);
    case PLUM_TOK_TRAIT:
        return parse_tree(p, true);
    case PLUM_TOK_KIND:
        return parse_kind(p);
    case PLUM_TOK_SEED:
        s = parse_seed(p);
        break;
    case PLUM_TOK_LBRACE:
        error_at(p, tok->span, "E0216",
                 "a block can't stand on its own; for an empty map write 'plant m = {:}'");
        s = new_stmt(p, PLUM_STMT_ERROR, tok->span);
        break;
    default:
        if (at_foreign(p)) {
            error_at(p, tok->span, "E0801",
                     "a foreign block goes at the top level of a file, not inside a function "
                     "or a block");
            PlumStmt **ignored = NULL;
            p->panic = false; /* parse the block, to report what else is wrong in it */
            parse_foreign(p, &ignored);
            p->panic = false;
            s = new_stmt(p, PLUM_STMT_ERROR, tok->span);
            break;
        }
        s = parse_expr_or_assign(p);
        break;
    }
    end_statement(p);
    return s;
}

PlumProgram plum_parse_program(PlumParser *p) {
    PLUM_ARRAY(PlumStmt *) stmts = {0};
    bool other_seen = false;
    skip_newlines(p);
    while (!check(p, PLUM_TOK_EOF)) {
        if (check(p, PLUM_TOK_RBRACE)) {
            /* The lexer reported the unmatched '}'; skip it. */
            advance(p);
            skip_newlines(p);
            continue;
        }
        size_t start = p->pos;
        if (at_foreign(p)) {
            PlumStmt **fns = NULL;
            size_t n = parse_foreign(p, &fns);
            for (size_t i = 0; i < n; i++) {
                plum_array_push(&stmts, fns[i]);
            }
            other_seen = true;
            end_statement(p);
            if (p->panic) {
                synchronize(p);
            }
            if (p->pos == start) {
                advance(p);
            }
            skip_newlines(p);
            continue;
        }
        PlumStmt *s = parse_stmt(p);
        if (s->kind == PLUM_STMT_SEED && other_seen) {
            plum_diag_error(p->diags, s->span, "E0215",
                            "'seed' must come before other statements; move it to the top");
        } else if (s->kind != PLUM_STMT_SEED) {
            other_seen = true;
        }
        plum_array_push(&stmts, s);
        if (p->panic) {
            synchronize(p);
        }
        if (p->pos == start) {
            advance(p); /* recovery stopped where it began: move on */
        }
        skip_newlines(p);
    }
    PlumProgram program = {to_arena(p, stmts.items, stmts.len, sizeof(PlumStmt *)), stmts.len};
    plum_array_free(&stmts);
    return program;
}
