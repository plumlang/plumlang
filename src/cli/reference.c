/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "cli/reference.h"

#include "diag/diag.h"
#include "lexer/lexer.h"
#include "parser/parser.h"
#include "util/arena.h"
#include "util/array.h"
#include "util/intern.h"

#include <stdio.h>
#include <string.h>

typedef PLUM_ARRAY(char) Text;

typedef struct Entry {
    char *name;
    char *sig;
    char *doc;
} Entry;

typedef PLUM_ARRAY(Entry) Entries;

typedef struct Reader {
    const PlumSource *source;
    const PlumCommentList *comments;
    Entries entries;
} Reader;

static void text_put(Text *t, const char *s, size_t n) {
    plum_array_reserve(t, n + 1);
    memcpy(t->items + t->len, s, n);
    t->len += n;
    t->items[t->len] = '\0';
}

static char *text_take(Text *t) {
    if (t->items == NULL) {
        text_put(t, "", 0);
    }
    return t->items;
}

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/*
 * Source text as one line: comments left out, each run of whitespace one
 * space, none just inside brackets or before a comma, and no comma before
 * a closing bracket (a parameter list written one parameter to a line).
 */
static void put_clean(Text *t, const char *s, size_t n) {
    bool quoted = false, space = false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!quoted && c == '#') {
            while (i < n && s[i] != '\n') {
                i++;
            }
            space = true;
            continue;
        }
        if (!quoted && is_space(c)) {
            space = true;
            continue;
        }
        if (!quoted && (c == ')' || c == ']') && t->len > 0 && t->items[t->len - 1] == ',') {
            t->len--;
        }
        if (space && t->len > 0 && !quoted && c != ')' && c != ']' && c != ',') {
            char last = t->items[t->len - 1];
            if (last != '(' && last != '[') {
                text_put(t, " ", 1);
            }
        }
        space = false;
        if (c == '"' && (i == 0 || s[i - 1] != '\\')) {
            quoted = !quoted;
        }
        text_put(t, &c, 1);
    }
}

static char *clean(const char *s, size_t n) {
    Text t = {0};
    put_clean(&t, s, n);
    return text_take(&t);
}

/* Is source[from, to) whitespace with exactly one line break? */
static bool next_line(const PlumSource *source, uint32_t from, uint32_t to) {
    if (from > to || to > source->length) {
        return false;
    }
    int breaks = 0;
    for (uint32_t i = from; i < to; i++) {
        char c = source->text[i];
        if (c == '\n') {
            breaks++;
        } else if (c != ' ' && c != '\t' && c != '\r') {
            return false;
        }
    }
    return breaks == 1;
}

static bool line_comment(const PlumComment *c) {
    return c->own_line && (c->kind == PLUM_COMMENT_LINE || c->kind == PLUM_COMMENT_DOC);
}

/* The first sentence of the comment lines directly above `at`, or "". */
static char *doc_before(const Reader *r, PlumSpan at) {
    const PlumCommentList *cs = r->comments;
    size_t n = 0;
    while (n < cs->len && cs->items[n].span.offset < at.offset) {
        n++;
    }
    if (n == 0 || !line_comment(&cs->items[n - 1]) ||
        !next_line(r->source, cs->items[n - 1].span.offset + cs->items[n - 1].span.length,
                   at.offset)) {
        return clean("", 0);
    }
    size_t first = n - 1;
    while (first > 0 && line_comment(&cs->items[first - 1]) &&
           cs->items[first - 1].span.line + 1 == cs->items[first].span.line) {
        first--;
    }
    /* The first paragraph, as one line. */
    Text para = {0};
    for (size_t i = first; i < n; i++) {
        const char *s = r->source->text + cs->items[i].span.offset;
        size_t len = cs->items[i].span.length;
        while (len > 0 && *s == '#') {
            s++, len--;
        }
        while (len > 0 && is_space(*s)) {
            s++, len--;
        }
        while (len > 0 && is_space(s[len - 1])) {
            len--;
        }
        if (len == 0) {
            if (para.len > 0) {
                break;
            }
            continue;
        }
        if (para.len > 0) {
            text_put(&para, " ", 1);
        }
        text_put(&para, s, len);
    }
    char *p = text_take(&para);
    /* Its first sentence, without the full stop, starting as the native
     * modules' lines do ("Run f" as "run f", but "SHA-256" as it is). */
    if (p[0] >= 'A' && p[0] <= 'Z' && p[1] >= 'a' && p[1] <= 'z') {
        p[0] = (char)(p[0] - 'A' + 'a');
    }
    for (size_t i = 0; p[i] != '\0'; i++) {
        if (p[i] == '.' && (p[i + 1] == '\0' || p[i + 1] == ' ')) {
            p[i] = '\0';
            break;
        }
    }
    return p;
}

static void add(Reader *r, char *name, char *sig, char *doc) {
    plum_array_push(&r->entries, ((Entry){name, sig, doc}));
}

static char *join(const char *a, const char *b, const char *c) {
    Text t = {0};
    text_put(&t, a, strlen(a));
    text_put(&t, b, strlen(b));
    text_put(&t, c, strlen(c));
    return text_take(&t);
}

/* `(params) -> result` of a function or method, as written. */
static char *branch_sig(const Reader *r, const PlumBranch *b) {
    const char *text = r->source->text;
    uint32_t start = b->span.offset, end = b->span.offset + b->span.length;
    if (b->body != NULL) {
        end = b->body->span.offset;
    } else if (b->arrow != NULL) {
        end = b->arrow->span.offset;
        /* `=> (a or b) and c`: the expression's span starts inside the bracket */
        while (end > start && (is_space(text[end - 1]) || text[end - 1] == '(')) {
            end--;
        }
    }
    while (start < end && text[start] != '(') {
        start++;
    }
    while (end > start && is_space(text[end - 1])) {
        end--;
    }
    if (end >= start + 2 && text[end - 2] == '=' && text[end - 1] == '>') {
        end -= 2;
    }
    return clean(text + start, end - start);
}

static char *span_text(const Reader *r, PlumSpan s) {
    return clean(r->source->text + s.offset, s.length);
}

static void read_tree(Reader *r, const PlumStmt *s) {
    const char *tree = s->as.tree.name;
    add(r, plum_strdup(tree), join(s->kind == PLUM_STMT_TRAIT ? "trait " : "tree ", tree, ""),
        doc_before(r, s->span));
    for (size_t i = 0; i < s->as.tree.field_count; i++) {
        const PlumField *f = &s->as.tree.fields[i];
        if (f->name[0] == '_') {
            continue;
        }
        char *type = f->type != NULL ? span_text(r, f->type->span) : plum_strdup("");
        char *name = join(tree, ".", f->name);
        add(r, name, join(name, ": ", type), doc_before(r, f->span));
        plum_free(type);
    }
    for (size_t i = 0; i < s->as.tree.method_count; i++) {
        const PlumBranch *m = &s->as.tree.methods[i];
        if (m->name[0] == '_') {
            continue;
        }
        bool init = strcmp(m->name, "init") == 0;
        char *name = init ? plum_strdup(tree) : join(tree, ".", m->name);
        char *params = branch_sig(r, m);
        add(r, name, join(name, params, ""), doc_before(r, m->span));
        plum_free(params);
    }
}

static void read_kind(Reader *r, const PlumStmt *s) {
    Text t = {0};
    text_put(&t, "kind ", 5);
    text_put(&t, s->as.kind.name, strlen(s->as.kind.name));
    text_put(&t, " { ", 3);
    for (size_t i = 0; i < s->as.kind.case_count; i++) {
        if (i > 0) {
            text_put(&t, ", ", 2);
        }
        const PlumCase *c = &s->as.kind.cases[i];
        put_clean(&t, r->source->text + c->span.offset, c->span.length);
    }
    text_put(&t, " }", 2);
    add(r, plum_strdup(s->as.kind.name), text_take(&t), doc_before(r, s->span));
}

static void read_constant(Reader *r, const PlumStmt *s) {
    const char *name = s->as.decl.name;
    char *type = NULL;
    if (s->as.decl.type != NULL) {
        type = span_text(r, s->as.decl.type->span);
    } else if (s->as.decl.value != NULL) {
        PlumExprKind k = s->as.decl.value->kind;
        const PlumExpr *v = s->as.decl.value;
        if (k == PLUM_EXPR_UNARY) {
            k = v->as.unary.operand->kind;
        }
        type = plum_strdup(k == PLUM_EXPR_INT      ? "int"
                           : k == PLUM_EXPR_FLOAT  ? "float"
                           : k == PLUM_EXPR_STRING ? "str"
                           : k == PLUM_EXPR_BOOL   ? "bool"
                                                   : "");
    }
    add(r, plum_strdup(name),
        type != NULL && type[0] != '\0' ? join(name, ": ", type) : plum_strdup(name),
        doc_before(r, s->span));
    plum_free(type);
}

/* The module's line: "# module: NAME, what it is." at the top of its file. */
static char *module_doc(const PlumEmbeddedModule *m) {
    const char *s = m->text;
    const char *end = strchr(s, '\n');
    size_t n = end != NULL ? (size_t)(end - s) : strlen(s);
    const char *tag = "# module: ";
    size_t taglen = strlen(tag);
    if (n < taglen || strncmp(s, tag, taglen) != 0) {
        return plum_strdup("");
    }
    s += taglen, n -= taglen;
    const char *comma = memchr(s, ',', n);
    if (comma != NULL) {
        n -= (size_t)(comma + 1 - s);
        s = comma + 1;
    }
    while (n > 0 && *s == ' ') {
        s++, n--;
    }
    while (n > 0 && (is_space(s[n - 1]) || s[n - 1] == '.')) {
        n--;
    }
    return clean(s, n);
}

bool plum_reference_listed(const PlumEmbeddedModule *m) {
    return strncmp(m->name, "plum.", 5) != 0;
}

void plum_reference_print(const PlumEmbeddedModule *m, bool markdown) {
    PlumSource source = {m->name, m->text, m->len};
    PlumArena arena;
    PlumInterner names;
    PlumDiagList diags;
    PlumTokenList tokens = {0};
    PlumCommentList comments = {0};
    plum_arena_init(&arena);
    plum_interner_init(&names);
    plum_diag_init(&diags, &source);
    plum_lex_comments(&source, &arena, &names, &diags, &tokens, &comments);
    PlumParser parser;
    plum_parser_init(&parser, &tokens, &arena, &names, &diags);
    PlumProgram program = plum_parse_program(&parser);

    Reader r = {&source, &comments, {0}};
    for (size_t i = 0; i < program.count; i++) {
        const PlumStmt *s = program.stmts[i];
        switch (s->kind) {
        case PLUM_STMT_BRANCH:
            if (s->as.branch.name[0] != '_') {
                char *params = branch_sig(&r, &s->as.branch);
                add(&r, plum_strdup(s->as.branch.name), join(s->as.branch.name, params, ""),
                    doc_before(&r, s->span));
                plum_free(params);
            }
            break;
        case PLUM_STMT_TREE:
        case PLUM_STMT_TRAIT:
            if (s->as.tree.name[0] != '_') {
                read_tree(&r, s);
            }
            break;
        case PLUM_STMT_KIND:
            if (s->as.kind.name[0] != '_') {
                read_kind(&r, s);
            }
            break;
        case PLUM_STMT_DECL:
            if (s->as.decl.constant && s->as.decl.name != NULL && s->as.decl.name[0] != '_') {
                read_constant(&r, s);
            }
            break;
        default:
            break;
        }
    }

    char *doc = module_doc(m);
    if (markdown) {
        printf("| Name | Signature | What it does |\n|---|---|---|\n");
    } else {
        printf("%s: %s\n", m->name, doc);
    }
    for (size_t i = 0; i < r.entries.len; i++) {
        const Entry *e = &r.entries.items[i];
        if (markdown) {
            printf("| `%s` | `%s` | ", e->name, e->sig);
            for (const char *p = e->doc; *p != '\0'; p++) {
                if (*p == '|') {
                    putchar('\\');
                }
                putchar(*p);
            }
            printf(" |\n");
        } else {
            if (e->doc[0] != '\0') {
                printf("  %-48s %s\n", e->sig, e->doc);
            } else {
                printf("  %s\n", e->sig);
            }
        }
        plum_free(e->name);
        plum_free(e->sig);
        plum_free(e->doc);
    }
    plum_free(doc);
    plum_array_free(&r.entries);
    plum_array_free(&comments);
    plum_array_free(&tokens);
    plum_diag_free(&diags);
    plum_interner_free(&names);
    plum_arena_free(&arena);
}
