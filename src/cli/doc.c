/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * `plum doc` (docs/doc.md):
 *
 *   plum doc [path] [--out DIR] [--format html|md|json]
 *   plum doc [path] --test
 *
 * `path` is a package's directory (with a plum.toml; the current one by
 * default) or one .plum file. Each module is lexed with its comments and
 * parsed, never checked, so documentation can be made of code that doesn't
 * compile yet. Its public declarations (names not starting with `_`, spec
 * 9.4) become PlumDocItems: the signature as written in the source, on one
 * line, and the `##` comment above it (parser/doc.h). `##` lines that
 * document nothing are warned about (W0201), as is a code block left open
 * in a doc comment (W0202).
 *
 * With --test, the ```plum blocks of the doc comments are run instead,
 * each as a program of its own (cli/test.h), and one followed by an
 * ```output block must print exactly that.
 */
#include "cli/doc.h"

#include "cli/pipeline.h"
#include "cli/test.h"
#include "diag/diag.h"
#include "lexer/lexer.h"
#include "module/loader.h"
#include "orchard/manifest.h"
#include "parser/doc.h"
#include "parser/parser.h"
#include "plum/version.h"
#include "stdlib/embedded.h"
#include "stdlib/native.h"
#include "stdlib/platform.h"
#include "util/alloc.h"
#include "util/arena.h"
#include "util/array.h"
#include "util/intern.h"
#include "vm/methods.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    EXIT_OK = 0,
    EXIT_FAILED = 1,
    EXIT_USAGE = 2,
    EXIT_NOINPUT = 3,
};

/* Directories nested deeper than this are left alone (a symlink loop). */
#define MAX_DEPTH 32

typedef PLUM_ARRAY(char) Text;
typedef PLUM_ARRAY(char *) Strings;
typedef PLUM_ARRAY(PlumDocItem) Items;

static void text_put(Text *t, const char *s, size_t n) {
    plum_array_reserve(t, n + 1);
    memcpy(t->items + t->len, s, n);
    t->len += n;
    t->items[t->len] = '\0';
}

static void text_puts(Text *t, const char *s) {
    text_put(t, s, strlen(s));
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

static bool ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s);
    size_t m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

static char *join3(const char *a, const char *b, const char *c) {
    Text t = {0};
    text_puts(&t, a);
    text_puts(&t, b);
    text_puts(&t, c);
    return text_take(&t);
}

const char *plum_doc_keyword(PlumDocKind kind) {
    switch (kind) {
    case PLUM_DOC_FUNCTION:
    case PLUM_DOC_METHOD:
        return "branch";
    case PLUM_DOC_TREE:
        return "tree";
    case PLUM_DOC_TRAIT:
        return "trait";
    case PLUM_DOC_KIND:
        return "kind";
    case PLUM_DOC_CONSTANT:
        return "root";
    case PLUM_DOC_FIELD:
    case PLUM_DOC_CASE:
        break;
    }
    return "";
}

const char *plum_doc_kind_name(PlumDocKind kind) {
    switch (kind) {
    case PLUM_DOC_FUNCTION:
        return "function";
    case PLUM_DOC_TREE:
        return "tree";
    case PLUM_DOC_TRAIT:
        return "trait";
    case PLUM_DOC_KIND:
        return "kind";
    case PLUM_DOC_CONSTANT:
        return "constant";
    case PLUM_DOC_FIELD:
        return "field";
    case PLUM_DOC_METHOD:
        return "method";
    case PLUM_DOC_CASE:
        return "case";
    }
    return "";
}

/* ------------------------------------------------------------------ */
/* Signatures, from the source text                                    */
/* ------------------------------------------------------------------ */

/*
 * Source text as one line: comments left out, each run of whitespace one
 * space, none just inside brackets or before a comma, and no comma before
 * a closing bracket (a parameter list written one parameter to a line).
 * (The same rules as `plum stdlib`'s reference of the modules written in
 * Plumlang, #318.)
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

typedef struct Reader {
    const PlumSource *source;
    const PlumCommentList *comments;
    PlumDiagList *diags;
    bool *used;                  /* per comment: part of a doc comment that documents something */
    PLUM_ARRAY(PlumSpan) bodies; /* function bodies: `##` in them is an ordinary comment */
} Reader;

static char *span_text(const Reader *r, PlumSpan s) {
    Text t = {0};
    put_clean(&t, r->source->text + s.offset, s.length);
    return text_take(&t);
}

/*
 * The source text of a type or an expression, cleaned like put_clean. A
 * bracketed one's span can start inside its first bracket (the span of
 * `((int) -> int)?` starts at `(int)`), so for each `)` without its `(`
 * the start moves back over the `(` before it.
 */
static void put_node(Text *t, const Reader *r, PlumSpan span) {
    const char *text = r->source->text;
    uint32_t start = span.offset, end = span.offset + span.length;
    int open = 0;
    bool quoted = false;
    for (uint32_t i = start; i < end; i++) {
        if (text[i] == '"' && (i == start || text[i - 1] != '\\')) {
            quoted = !quoted;
        } else if (!quoted && (text[i] == '(' || text[i] == '[')) {
            open++;
        } else if (!quoted && (text[i] == ')' || text[i] == ']')) {
            open--;
        }
    }
    while (open < 0 && start > 0) {
        char c = text[start - 1];
        if (c == '(' || c == '[') {
            open++;
        } else if (!is_space(c)) {
            break;
        }
        start--;
    }
    put_clean(t, text + start, end - start);
}

/* `name(params) -> result` of a function or method, as written. */
static char *branch_sig(const Reader *r, const char *name, const PlumBranch *b) {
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
    Text t = {0};
    text_puts(&t, name);
    put_clean(&t, text + start, end - start);
    return text_take(&t);
}

/* ------------------------------------------------------------------ */
/* Doc comments                                                        */
/* ------------------------------------------------------------------ */

static bool is_doc_line(const PlumComment *c) {
    return c->kind == PLUM_COMMENT_DOC && c->own_line;
}

/* W0202 for a ``` block the doc comment comments[first..last] opens and
 * never closes. */
static void check_fences(Reader *r, size_t first, size_t last) {
    size_t open = 0;
    bool in_code = false;
    for (size_t i = first; i <= last; i++) {
        const PlumComment *c = &r->comments->items[i];
        const char *s = r->source->text + c->span.offset + 2;
        size_t n = c->span.length - 2;
        while (n > 0 && *s == ' ') {
            s++, n--;
        }
        if (n >= 3 && memcmp(s, "```", 3) == 0) {
            in_code = !in_code;
            open = i;
        }
    }
    if (in_code) {
        plum_diag_warning(r->diags, r->comments->items[open].span, "W0202",
                          "this code block in a doc comment is never closed: end it with a "
                          "`##` line of three backticks");
    }
}

/* The doc comment of the declaration that starts at `at` (NULL if none),
 * marked as used; *line gets its first line. */
static char *take_doc(Reader *r, PlumSpan at, unsigned *line) {
    size_t first = 0, last = 0;
    *line = 0;
    if (!plum_doc_run_before(r->source, r->comments, at, &first, &last)) {
        return NULL;
    }
    for (size_t i = first; i <= last; i++) {
        r->used[i] = true;
    }
    check_fences(r, first, last);
    *line = r->comments->items[first].span.line;
    return plum_doc_text(r->source, r->comments, first, last);
}

/* W0201 for every run of `##` lines outside function bodies that
 * documents nothing. */
static void check_unused(Reader *r) {
    const PlumCommentList *cs = r->comments;
    for (size_t i = 0; i < cs->len; i++) {
        const PlumComment *c = &cs->items[i];
        if (!is_doc_line(c) || r->used[i]) {
            continue;
        }
        bool in_body = false;
        for (size_t b = 0; b < r->bodies.len && !in_body; b++) {
            PlumSpan s = r->bodies.items[b];
            in_body = c->span.offset >= s.offset && c->span.offset < s.offset + s.length;
        }
        size_t end = i;
        while (end + 1 < cs->len && is_doc_line(&cs->items[end + 1]) && !r->used[end + 1] &&
               cs->items[end + 1].span.line == cs->items[end].span.line + 1) {
            end++;
        }
        if (!in_body) {
            plum_diag_warning(r->diags, c->span, "W0201",
                              "this doc comment documents nothing: put it on the lines right "
                              "above a declaration, or use `#` for an ordinary comment");
        }
        i = end;
    }
}

/* ------------------------------------------------------------------ */
/* Declarations                                                        */
/* ------------------------------------------------------------------ */

static void item_free(PlumDocItem *it) {
    plum_free(it->name);
    plum_free(it->id);
    plum_free(it->sig);
    plum_free(it->doc);
    for (size_t i = 0; i < it->member_count; i++) {
        item_free(&it->members[i]);
    }
    plum_free(it->members);
}

static bool is_private(const char *name) {
    return name == NULL || name[0] == '_';
}

static PlumDocItem make_item(Reader *r, PlumDocKind kind, const char *name, const char *owner,
                             char *sig, PlumSpan at) {
    PlumDocItem it = {0};
    it.kind = kind;
    it.name = plum_strdup(name);
    it.id = owner != NULL ? join3(owner, ".", name) : plum_strdup(name);
    it.sig = sig;
    it.line = at.line;
    it.doc = take_doc(r, at, &it.doc_line);
    return it;
}

/* Push `it` if it's public; forget it otherwise (its doc comment still
 * counts as used). */
static void keep(Items *items, PlumDocItem it, bool private) {
    if (private) {
        item_free(&it);
    } else {
        plum_array_push(items, it);
    }
}

static void set_members(PlumDocItem *it, Items *members) {
    it->members = members->items;
    it->member_count = members->len;
}

static PlumDocItem read_tree(Reader *r, const PlumStmt *s) {
    const char *tree = s->as.tree.name;
    Text sig = {0};
    text_puts(&sig, tree);
    for (size_t i = 0; i < s->as.tree.super_count; i++) {
        char *super = span_text(r, s->as.tree.supers[i]->span);
        text_puts(&sig, i == 0 ? " : " : ", ");
        text_puts(&sig, super);
        plum_free(super);
    }
    PlumDocItem it = make_item(r, s->kind == PLUM_STMT_TRAIT ? PLUM_DOC_TRAIT : PLUM_DOC_TREE, tree,
                               NULL, text_take(&sig), s->span);
    Items members = {0};
    for (size_t i = 0; i < s->as.tree.field_count; i++) {
        const PlumField *f = &s->as.tree.fields[i];
        Text t = {0};
        if (f->weak) {
            text_puts(&t, "weak ");
        }
        text_puts(&t, f->name);
        if (f->type != NULL) {
            text_puts(&t, ": ");
            put_node(&t, r, f->type->span);
        }
        if (f->fallback != NULL) {
            text_puts(&t, " = ");
            put_node(&t, r, f->fallback->span);
        }
        keep(&members, make_item(r, PLUM_DOC_FIELD, f->name, tree, text_take(&t), f->span),
             is_private(f->name));
    }
    for (size_t i = 0; i < s->as.tree.method_count; i++) {
        const PlumBranch *m = &s->as.tree.methods[i];
        if (m->body != NULL) {
            plum_array_push(&r->bodies, m->body->span);
        }
        bool init = strcmp(m->name, "init") == 0;
        char *sig_text = branch_sig(r, init ? tree : m->name, m);
        keep(&members, make_item(r, PLUM_DOC_METHOD, m->name, tree, sig_text, m->span),
             is_private(m->name));
    }
    set_members(&it, &members);
    return it;
}

static PlumDocItem read_kind(Reader *r, const PlumStmt *s) {
    const char *kind = s->as.kind.name;
    PlumDocItem it = make_item(r, PLUM_DOC_KIND, kind, NULL, plum_strdup(kind), s->span);
    Items members = {0};
    for (size_t i = 0; i < s->as.kind.case_count; i++) {
        const PlumCase *c = &s->as.kind.cases[i];
        keep(&members, make_item(r, PLUM_DOC_CASE, c->name, kind, span_text(r, c->span), c->span),
             false);
    }
    set_members(&it, &members);
    return it;
}

static bool is_literal(const PlumExpr *v) {
    if (v->kind == PLUM_EXPR_UNARY) {
        v = v->as.unary.operand;
    }
    return v->kind == PLUM_EXPR_INT || v->kind == PLUM_EXPR_FLOAT || v->kind == PLUM_EXPR_STRING ||
           v->kind == PLUM_EXPR_BOOL;
}

static PlumDocItem read_constant(Reader *r, const PlumStmt *s) {
    const char *name = s->as.decl.name;
    const PlumExpr *v = s->as.decl.value;
    Text t = {0};
    text_puts(&t, name);
    if (s->as.decl.type != NULL) {
        text_puts(&t, ": ");
        put_node(&t, r, s->as.decl.type->span);
    } else if (v != NULL) {
        PlumExprKind k = v->kind == PLUM_EXPR_UNARY ? v->as.unary.operand->kind : v->kind;
        const char *type = k == PLUM_EXPR_INT      ? "int"
                           : k == PLUM_EXPR_FLOAT  ? "float"
                           : k == PLUM_EXPR_STRING ? "str"
                           : k == PLUM_EXPR_BOOL   ? "bool"
                                                   : NULL;
        if (type != NULL) {
            text_puts(&t, ": ");
            text_puts(&t, type);
        }
    }
    /* A literal's value is part of the API; a computed one isn't shown. */
    if (v != NULL && is_literal(v) && v->span.length <= 60) {
        text_puts(&t, " = ");
        put_node(&t, r, v->span);
    }
    return make_item(r, PLUM_DOC_CONSTANT, name, NULL, text_take(&t), s->span);
}

/* The public declarations of `program`, in source order. */
static void read_items(Reader *r, const PlumProgram *program, Items *items) {
    for (size_t i = 0; i < program->count; i++) {
        const PlumStmt *s = program->stmts[i];
        switch (s->kind) {
        case PLUM_STMT_BRANCH: {
            const PlumBranch *b = &s->as.branch;
            if (b->body != NULL) {
                plum_array_push(&r->bodies, b->body->span);
            }
            keep(items,
                 make_item(r, PLUM_DOC_FUNCTION, b->name, NULL, branch_sig(r, b->name, b), s->span),
                 is_private(b->name));
            break;
        }
        case PLUM_STMT_TREE:
        case PLUM_STMT_TRAIT:
            keep(items, read_tree(r, s), is_private(s->as.tree.name));
            break;
        case PLUM_STMT_KIND:
            keep(items, read_kind(r, s), is_private(s->as.kind.name));
            break;
        case PLUM_STMT_DECL:
            if (s->as.decl.constant && s->as.decl.name != NULL) {
                keep(items, read_constant(r, s), is_private(s->as.decl.name));
            }
            break;
        default:
            break;
        }
    }
}

/*
 * Read the module in `path` (`file` from the package's directory) into
 * `out`. Diagnostics go to standard error. False when the file can't be
 * read or has syntax errors.
 */
static bool read_text(const char *path, const char *text, size_t len, const char *file,
                      const char *name, PlumDocModule *out, int *status) {
    memset(out, 0, sizeof *out);
    PlumSource source = {path, text, len};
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

    bool ok = diags.errors == 0;
    if (ok) {
        Reader r = {&source, &comments, &diags, NULL, {0}};
        r.used = plum_alloc_zeroed(comments.len + 1, sizeof(bool));
        out->name = plum_strdup(name);
        out->file = plum_strdup(file);
        size_t first = 0, last = 0;
        if (plum_doc_module_run(&source, &comments, &program, &first, &last)) {
            for (size_t i = first; i <= last; i++) {
                r.used[i] = true;
            }
            check_fences(&r, first, last);
            out->doc = plum_doc_text(&source, &comments, first, last);
            out->doc_line = comments.items[first].span.line;
        }
        Items items = {0};
        read_items(&r, &program, &items);
        out->items = items.items;
        out->item_count = items.len;
        check_unused(&r);
        plum_free(r.used);
        plum_array_free(&r.bodies);
    } else {
        *status = EXIT_FAILED;
    }
    plum_diag_print(&diags, stderr, plum_diag_use_color(stderr));
    plum_array_free(&comments);
    plum_array_free(&tokens);
    plum_diag_free(&diags);
    plum_interner_free(&names);
    plum_arena_free(&arena);
    return ok;
}

static bool read_module(const char *path, const char *file, const char *name, PlumDocModule *out,
                        int *status) {
    size_t len = 0;
    int err = 0;
    char *text = plum_read_file(path, &len, &err);
    if (text == NULL) {
        memset(out, 0, sizeof *out);
        fprintf(stderr, "plum: error: cannot read '%s': %s\n", path, strerror(err));
        *status = EXIT_NOINPUT;
        return false;
    }
    bool ok = read_text(path, text, len, file, name, out, status);
    free(text);
    return ok;
}

static void module_free(PlumDocModule *m) {
    plum_free(m->name);
    plum_free(m->file);
    plum_free(m->doc);
    for (size_t i = 0; i < m->item_count; i++) {
        item_free(&m->items[i]);
    }
    plum_free(m->items);
}

static void set_free(PlumDocSet *set) {
    plum_free(set->name);
    plum_free(set->version);
    plum_free(set->description);
    plum_free(set->license);
    plum_free(set->repository);
    for (size_t i = 0; i < set->module_count; i++) {
        module_free(&set->modules[i]);
    }
    plum_free(set->modules);
}

/* ------------------------------------------------------------------ */
/* A package's modules                                                 */
/* ------------------------------------------------------------------ */

static void add_name(void *ctx, const char *name) {
    plum_array_push((Strings *)ctx, plum_strdup(name));
}

static int compare_names(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/*
 * The package's modules under `dir` (`rel` from its top, "" there), in
 * name order: every .plum file but tests (NAME_test.plum), and none in
 * hidden or `_` entries or in tests/ and examples/ at the top.
 */
static void find_modules(const char *dir, const char *rel, int depth, Strings *files) {
    if (depth > MAX_DEPTH) {
        return;
    }
    Strings names = {0};
    if (plum_os_list_dir(dir, add_name, &names) != 0) {
        return;
    }
    if (names.len > 1) {
        qsort(names.items, names.len, sizeof(char *), compare_names);
    }
    for (size_t i = 0; i < names.len; i++) {
        char *name = names.items[i];
        char *path = join3(dir, "/", name);
        char *sub = rel[0] != '\0' ? join3(rel, "/", name) : plum_strdup(name);
        bool skip = name[0] == '.' || name[0] == '_';
        if (!skip && plum_os_is_dir(path)) {
            bool top_only =
                depth == 0 && (strcmp(name, "tests") == 0 || strcmp(name, "examples") == 0);
            if (!top_only) {
                find_modules(path, sub, depth + 1, files);
            }
        } else if (!skip && ends_with(name, ".plum") && !ends_with(name, "_test.plum")) {
            plum_array_push(files, sub);
            sub = NULL;
        }
        plum_free(sub);
        plum_free(path);
        plum_free(name);
    }
    plum_array_free(&names);
}

/* "palette/dark.plum" in package `seed` -> "seed.palette.dark". */
static char *module_name(const char *seed, const char *file) {
    Text t = {0};
    text_puts(&t, seed);
    text_put(&t, ".", 1);
    size_t n = strlen(file) - 5; /* without ".plum" */
    for (size_t i = 0; i < n; i++) {
        text_put(&t, file[i] == '/' ? "." : &file[i], 1);
    }
    return text_take(&t);
}

static char *dup_or_null(const char *s) {
    return s != NULL ? plum_strdup(s) : NULL;
}

/* The seed name of a package: '-' written '_'. */
static char *seed_name(const char *package) {
    char *s = plum_strdup(package);
    for (char *p = s; *p != '\0'; p++) {
        if (*p == '-') {
            *p = '_';
        }
    }
    return s;
}

typedef struct Source {
    char *root; /* the package's directory, or the file's */
    char *lib;  /* the lib file, from root ("money.plum"); NULL for a file */
    char *seed; /* the package's seed name; NULL for a file */
} Source;

static int read_package(const char *dir, PlumDocSet *set, Source *src) {
    PlumManifest m;
    int status = plum_manifest_load(&m, dir);
    if (status > 0) {
        fprintf(stderr,
                "plum: error: '%s' is a directory without a plum.toml\n"
                "  hint: plum doc a package's directory, or one .plum file\n",
                dir);
        plum_manifest_free(&m);
        return EXIT_NOINPUT;
    }
    if (status < 0) {
        plum_diag_print(&m.diags, stderr, plum_diag_use_color(stderr));
        plum_manifest_free(&m);
        return EXIT_FAILED;
    }
    set->name = plum_strdup(m.name);
    set->version = dup_or_null(m.version);
    set->description = dup_or_null(m.description);
    set->license = dup_or_null(m.license);
    set->repository = dup_or_null(m.repository);
    src->root = plum_strdup(dir);
    src->lib = plum_strdup(m.lib);
    src->seed = seed_name(m.name);
    /* The entry, when it isn't the lib, is the program, not an API. */
    char *entry = strcmp(m.entry, m.lib) != 0 ? plum_strdup(m.entry) : NULL;
    plum_manifest_free(&m);

    Strings files = {0};
    find_modules(dir, "", 0, &files);
    PLUM_ARRAY(PlumDocModule) modules = {0};
    int result = EXIT_OK;
    /* The lib first, as the package's name; then the rest by path. */
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < files.len; i++) {
            const char *file = files.items[i];
            bool is_lib = strcmp(file, src->lib) == 0;
            if (is_lib != (pass == 0) || (entry != NULL && strcmp(file, entry) == 0)) {
                continue;
            }
            char *path = join3(dir, "/", file);
            char *name = is_lib ? plum_strdup(src->seed) : module_name(src->seed, file);
            PlumDocModule mod;
            if (read_module(path, file, name, &mod, &result)) {
                plum_array_push(&modules, mod);
            }
            plum_free(name);
            plum_free(path);
        }
    }
    for (size_t i = 0; i < files.len; i++) {
        plum_free(files.items[i]);
    }
    plum_array_free(&files);
    plum_free(entry);
    set->modules = modules.items;
    set->module_count = modules.len;
    if (result == EXIT_OK && modules.len == 0) {
        fprintf(stderr, "plum: error: the package in '%s' has no .plum files to document\n", dir);
        result = EXIT_NOINPUT;
    }
    return result;
}

static int read_file(const char *path, PlumDocSet *set, Source *src) {
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    char *name = plum_strdup(base);
    if (ends_with(name, ".plum")) {
        name[strlen(name) - 5] = '\0';
    }
    src->root = plum_strndup(path, (size_t)(base - path));
    if (src->root[0] == '\0') {
        plum_free(src->root);
        src->root = plum_strdup(".");
    } else {
        src->root[strlen(src->root) - 1] = '\0'; /* the separator */
        if (src->root[0] == '\0') {
            plum_free(src->root);
            src->root = plum_strdup("/");
        }
    }
    int status = EXIT_OK;
    PlumDocModule mod;
    set->name = plum_strdup(name);
    if (read_module(path, base, name, &mod, &status)) {
        set->modules = plum_alloc(sizeof mod);
        set->modules[0] = mod;
        set->module_count = 1;
    }
    plum_free(name);
    return status;
}

/* ------------------------------------------------------------------ */
/* plum doc --stdlib: the standard library                             */
/* ------------------------------------------------------------------ */

/* A module written in C: its functions and constants, each with its
 * signature and its line of `plum stdlib`. */
static PlumDocModule native_module(const PlumNativeModule *n) {
    PlumDocModule m = {0};
    m.name = plum_strdup(n->name);
    m.file = plum_strdup("");
    m.doc = n->doc != NULL && n->doc[0] != '\0' ? plum_strdup(n->doc) : NULL;
    Items items = {0};
    for (size_t i = 0; i < n->function_count; i++) {
        const PlumNativeFunction *f = &n->functions[i];
        PlumDocItem it = {0};
        it.kind = PLUM_DOC_FUNCTION;
        it.name = plum_strdup(f->name);
        it.id = plum_strdup(f->name);
        it.sig = join3(f->name, f->signature, "");
        it.doc = f->doc != NULL && f->doc[0] != '\0' ? plum_strdup(f->doc) : NULL;
        plum_array_push(&items, it);
    }
    for (size_t i = 0; i < n->constant_count; i++) {
        const PlumNativeConstant *k = &n->constants[i];
        PlumDocItem it = {0};
        it.kind = PLUM_DOC_CONSTANT;
        it.name = plum_strdup(k->name);
        it.id = plum_strdup(k->name);
        it.sig = join3(k->name, ": ", plum_native_constant_type(k));
        it.doc = k->doc != NULL && k->doc[0] != '\0' ? plum_strdup(k->doc) : NULL;
        plum_array_push(&items, it);
    }
    m.items = items.items;
    m.item_count = items.len;
    return m;
}

/* Every standard module, as `plum stdlib` lists them: those written in C,
 * the methods of the collections beside str's, then those written in
 * Plumlang (but not plum's own tools, plum.*). */
static int read_stdlib(PlumDocSet *set, Source *src) {
    PLUM_ARRAY(PlumDocModule) modules = {0};
    int status = EXIT_OK;
    set->name = plum_strdup("stdlib");
    set->version = plum_strdup(PLUM_VERSION);
    set->description = plum_strdup("The Plumlang standard library");
    src->root = plum_strdup(".");
    for (size_t i = 0; plum_native_module_at(i) != NULL; i++) {
        plum_array_push(&modules, native_module(plum_native_module_at(i)));
        if (plum_native_module_at(i) == &plum_module_str) {
            for (int r = PLUM_RECEIVER_LIST; r < PLUM_RECEIVER_COUNT; r++) {
                plum_array_push(&modules,
                                native_module(plum_method_reference_of((PlumMethodReceiver)r)));
            }
        }
    }
    for (size_t i = 0; plum_embedded_module_at(i) != NULL; i++) {
        const PlumEmbeddedModule *e = plum_embedded_module_at(i);
        if (strncmp(e->name, "plum.", 5) == 0) {
            continue;
        }
        char *path = join3("<stdlib ", e->name, ">");
        PlumDocModule mod;
        if (read_text(path, e->text, e->len, "", e->name, &mod, &status)) {
            plum_array_push(&modules, mod);
        }
        plum_free(path);
    }
    set->modules = modules.items;
    set->module_count = modules.len;
    return status;
}

/* ------------------------------------------------------------------ */
/* plum doc --test: the examples                                       */
/* ------------------------------------------------------------------ */

typedef struct Example {
    unsigned line;  /* of its first line of code */
    char *code;     /* the lines inside the fence */
    char *expected; /* the ```output block after it, or NULL */
    bool run;       /* false for ```plum no_run: checked, not run */
} Example;

typedef PLUM_ARRAY(Example) Examples;

/* A doc line's text from `s`, up to the end of the line: *next after it. */
static size_t line_len(const char *s, const char **next) {
    const char *nl = strchr(s, '\n');
    size_t n = nl != NULL ? (size_t)(nl - s) : strlen(s);
    *next = nl != NULL ? nl + 1 : s + n;
    return n;
}

static bool fence(const char *s, size_t n, const char **info, size_t *info_len) {
    while (n > 0 && *s == ' ') {
        s++, n--;
    }
    if (n < 3 || memcmp(s, "```", 3) != 0) {
        return false;
    }
    s += 3, n -= 3;
    while (n > 0 && *s == '`') {
        s++, n--;
    }
    while (n > 0 && *s == ' ') {
        s++, n--;
    }
    while (n > 0 && is_space(s[n - 1])) {
        n--;
    }
    *info = s;
    *info_len = n;
    return true;
}

static bool info_word(const char *info, size_t n, const char *word) {
    size_t w = strlen(word);
    for (size_t i = 0; i + w <= n; i++) {
        bool start = i == 0 || info[i - 1] == ' ' || info[i - 1] == ',';
        bool end = i + w == n || info[i + w] == ' ' || info[i + w] == ',';
        if (start && end && memcmp(info + i, word, w) == 0) {
            return true;
        }
    }
    return false;
}

/* The ```plum blocks of `doc`, whose first line is line `line` of the file. */
static void find_examples(const char *doc, unsigned line, Examples *out) {
    if (doc == NULL) {
        return;
    }
    const char *s = doc;
    unsigned at = line;
    /* An ```output block belongs to the example right before it, with only
     * blank lines between. */
    bool attach = false;
    while (*s != '\0') {
        const char *next = NULL;
        size_t n = line_len(s, &next);
        const char *info = NULL;
        size_t info_len = 0;
        if (!fence(s, n, &info, &info_len)) {
            size_t k = 0;
            while (k < n && is_space(s[k])) {
                k++;
            }
            if (k < n) {
                attach = false;
            }
            s = next, at++;
            continue;
        }
        bool plum = info_len >= 4 && memcmp(info, "plum", 4) == 0 &&
                    (info_len == 4 || info[4] == ' ' || info[4] == ',');
        bool output = info_len == 6 && memcmp(info, "output", 6) == 0;
        Example ex = {0};
        ex.line = at + 1;
        ex.run = !info_word(info, info_len, "no_run");
        bool wanted = plum && !info_word(info, info_len, "ignore");
        Text code = {0};
        s = next, at++;
        while (*s != '\0') {
            n = line_len(s, &next);
            const char *i2 = NULL;
            size_t l2 = 0;
            if (fence(s, n, &i2, &l2) && l2 == 0) {
                s = next, at++;
                break;
            }
            text_put(&code, s, n);
            text_put(&code, "\n", 1);
            s = next, at++;
        }
        if (output && attach) {
            plum_array_last(out).expected = text_take(&code);
        } else if (wanted) {
            ex.code = text_take(&code);
            plum_array_push(out, ex);
        } else {
            plum_array_free(&code);
        }
        attach = wanted && !output;
    }
}

/*
 * The example's program: blank lines first, so its lines have their
 * numbers in the file; then its code, with `seed PACKAGE` and `seed
 * PACKAGE.sub` turned into seeds of the package's own files, since a
 * package can't seed itself by name.
 */
static char *example_program(const Example *ex, const Source *src, const char *module_file) {
    Text t = {0};
    for (unsigned i = 1; i < ex->line; i++) {
        text_put(&t, "\n", 1);
    }
    /* from the module's directory back to the package's */
    Text up = {0};
    for (const char *p = module_file; *p != '\0'; p++) {
        if (*p == '/') {
            text_puts(&up, "../");
        }
    }
    if (up.len == 0) {
        text_puts(&up, "./");
    }
    const char *s = ex->code;
    while (*s != '\0') {
        const char *next = NULL;
        size_t n = line_len(s, &next);
        size_t k = 0;
        while (k < n && (s[k] == ' ' || s[k] == '\t')) {
            k++;
        }
        size_t seed_len = src->seed != NULL ? strlen(src->seed) : 0;
        bool rewrite = false;
        size_t name_end = 0;
        if (src->seed != NULL && n - k > 5 && memcmp(s + k, "seed ", 5) == 0) {
            size_t a = k + 5;
            while (a < n && s[a] == ' ') {
                a++;
            }
            name_end = a;
            while (name_end < n && (s[name_end] == '_' || s[name_end] == '.' ||
                                    (s[name_end] >= 'a' && s[name_end] <= 'z') ||
                                    (s[name_end] >= 'A' && s[name_end] <= 'Z') ||
                                    (s[name_end] >= '0' && s[name_end] <= '9'))) {
                name_end++;
            }
            size_t name_len = name_end - a;
            if ((name_len == seed_len || (name_len > seed_len && s[a + seed_len] == '.')) &&
                memcmp(s + a, src->seed, seed_len) == 0) {
                rewrite = true;
                text_put(&t, s, k);
                text_puts(&t, "seed ");
                text_put(&t, up.items, up.len);
                const char *last = s + a;
                if (name_len == seed_len) {
                    text_put(&t, src->lib,
                             strlen(src->lib) - (ends_with(src->lib, ".plum") ? 5 : 0));
                } else {
                    for (size_t i = a + seed_len + 1; i < name_end; i++) {
                        text_put(&t, s[i] == '.' ? "/" : &s[i], 1);
                    }
                }
                for (size_t i = a; i < name_end; i++) {
                    if (s[i] == '.') {
                        last = s + i + 1;
                    }
                }
                size_t rest = name_end;
                while (rest < n && s[rest] == ' ') {
                    rest++;
                }
                if (n - rest < 3 || memcmp(s + rest, "as ", 3) != 0) {
                    text_puts(&t, " as ");
                    text_put(&t, last, (size_t)(s + name_end - last));
                }
                text_put(&t, s + name_end, n - name_end);
                text_put(&t, "\n", 1);
            }
        }
        if (!rewrite) {
            text_put(&t, s, n);
            text_put(&t, "\n", 1);
        }
        s = next;
    }
    plum_array_free(&up);
    /* The loader frees the program's text with free(). */
    char *program = malloc(t.len + 1);
    if (program == NULL) {
        plum_fatal("out of memory");
    }
    memcpy(program, text_take(&t), t.len + 1);
    plum_array_free(&t);
    return program;
}

static void print_indented(const char *text) {
    const char *s = text;
    while (*s != '\0') {
        const char *next = NULL;
        size_t n = line_len(s, &next);
        printf("      %.*s\n", (int)n, s);
        s = next;
    }
}

/* Text without \r, and without the newlines at its end. */
static void normalise(char *s) {
    size_t j = 0;
    for (size_t i = 0; s[i] != '\0'; i++) {
        if (s[i] != '\r') {
            s[j++] = s[i];
        }
    }
    while (j > 0 && s[j - 1] == '\n') {
        j--;
    }
    s[j] = '\0';
}

/* ```plum no_run: checked, not run (a server, a loop that never ends). */
static int check_only(const char *path, char *program, char **errors) {
    PlumModules modules;
    plum_modules_load_text(&modules, path, program, strlen(program));
    bool ok = plum_cli_check(&modules);
    Text t = {0};
    if (!ok) {
        /* the first error is enough to point at the example */
        for (size_t i = 0; i < modules.count && t.len == 0; i++) {
            const PlumDiagList *d = &modules.items[i]->diags;
            for (size_t k = 0; k < d->items.len; k++) {
                const PlumDiag *g = &d->items.items[k];
                if (g->severity == PLUM_ERROR) {
                    char head[64];
                    snprintf(head, sizeof head, ":%u:%u: error[%s]: ", (unsigned)g->span.line,
                             (unsigned)g->span.column, g->code);
                    text_puts(&t, modules.items[i]->path);
                    text_puts(&t, head);
                    text_puts(&t, g->message);
                    text_puts(&t, "\n");
                    break;
                }
            }
        }
    }
    plum_modules_free(&modules);
    *errors = text_take(&t);
    return ok ? 0 : 1;
}

typedef struct Tally {
    int passed, failed;
} Tally;

static void test_doc(const char *doc, unsigned line, const char *what, const Source *src,
                     const PlumDocModule *m, Tally *tally) {
    Examples examples = {0};
    find_examples(doc, line, &examples);
    for (size_t i = 0; i < examples.len; i++) {
        Example *ex = &examples.items[i];
        char *program = example_program(ex, src, m->file);
        char *path = join3(src->root, "/", m->file);
        char *name = join3(path, " ", "(example)");
        char *output = NULL, *errors = NULL;
        int code;
        if (ex->run) {
            code = plum_test_run_text(name, program, strlen(program), &output, &errors);
        } else {
            code = check_only(name, program, &errors);
            output = plum_strdup("");
        }
        bool passed = code == 0;
        if (passed && ex->expected != NULL) {
            normalise(output);
            normalise(ex->expected);
            passed = strcmp(output, ex->expected) == 0;
        }
        printf("  %s line %-5u %s\n", passed ? "ok  " : "FAIL", ex->line, what);
        if (!passed) {
            if (code != 0) {
                print_indented(errors);
            } else {
                printf("    expected:\n");
                print_indented(ex->expected);
                printf("    printed:\n");
                print_indented(output);
            }
            tally->failed++;
        } else {
            tally->passed++;
        }
        plum_free(output);
        plum_free(errors);
        plum_free(name);
        plum_free(path);
        plum_free(ex->code);
        plum_free(ex->expected);
    }
    plum_array_free(&examples);
}

static void test_item(const PlumDocItem *it, const Source *src, const PlumDocModule *m,
                      Tally *tally) {
    test_doc(it->doc, it->doc_line, it->id, src, m, tally);
    for (size_t i = 0; i < it->member_count; i++) {
        test_item(&it->members[i], src, m, tally);
    }
}

static int run_examples(const PlumDocSet *set, const Source *src) {
    Tally tally = {0, 0};
    for (size_t i = 0; i < set->module_count; i++) {
        const PlumDocModule *m = &set->modules[i];
        printf("%s\n", m->file);
        int before = tally.passed + tally.failed;
        test_doc(m->doc, m->doc_line, m->name, src, m, &tally);
        for (size_t k = 0; k < m->item_count; k++) {
            test_item(&m->items[k], src, m, &tally);
        }
        if (tally.passed + tally.failed == before) {
            printf("  (no examples)\n");
        }
    }
    printf("\n%d passed, %d failed\n", tally.passed, tally.failed);
    return tally.failed > 0 ? EXIT_FAILED : EXIT_OK;
}

/* ------------------------------------------------------------------ */
/* The command                                                         */
/* ------------------------------------------------------------------ */

static int usage(const char *problem) {
    fprintf(stderr,
            "plum: error: %s\n"
            "  hint: plum doc [package-dir | file.plum] [--out DIR] [--format html|md|json|table] "
            "[--test]\n",
            problem);
    return EXIT_USAGE;
}

int plum_doc_command(int argc, char **argv) {
    const char *path = NULL;
    const char *out = NULL;
    PlumDocFormat format = PLUM_DOC_HTML;
    bool test = false, stdlib = false;
    for (int i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--test") == 0) {
            test = true;
        } else if (strcmp(a, "--stdlib") == 0) {
            stdlib = true;
        } else if (strcmp(a, "--out") == 0 || strcmp(a, "-o") == 0) {
            if (i + 1 >= argc) {
                return usage("--out needs a directory");
            }
            out = argv[++i];
        } else if (strcmp(a, "--format") == 0) {
            if (i + 1 >= argc) {
                return usage("--format needs html, md, json or table");
            }
            const char *f = argv[++i];
            if (strcmp(f, "html") == 0) {
                format = PLUM_DOC_HTML;
            } else if (strcmp(f, "md") == 0 || strcmp(f, "markdown") == 0) {
                format = PLUM_DOC_MARKDOWN;
            } else if (strcmp(f, "json") == 0) {
                format = PLUM_DOC_JSON;
            } else if (strcmp(f, "table") == 0) {
                format = PLUM_DOC_TABLE;
            } else {
                fprintf(stderr,
                        "plum: error: unknown format '%s'\n  hint: html, md, json or table\n", f);
                return EXIT_USAGE;
            }
        } else if (a[0] == '-' && a[1] != '\0') {
            fprintf(stderr, "plum: error: unknown option '%s'\n", a);
            return usage("see `plum help`");
        } else if (path == NULL) {
            path = a;
        } else {
            return usage("plum doc takes one package directory or file");
        }
    }
    if (stdlib && (path != NULL || test)) {
        return usage("--stdlib documents the standard library: no path, and no --test");
    }
    if (path == NULL) {
        path = ".";
    }
    if (out != NULL && test) {
        return usage("--test runs the examples and writes nothing; leave out --out");
    }

    PlumDocSet set = {0};
    Source src = {0};
    int status;
    bool package = !stdlib && plum_os_is_dir(path);
    if (stdlib) {
        status = read_stdlib(&set, &src);
    } else if (package) {
        status = read_package(path, &set, &src);
    } else {
        FILE *f = fopen(path, "rb");
        if (f == NULL) {
            fprintf(stderr, "plum: error: cannot read '%s': %s\n", path, strerror(errno));
            return EXIT_NOINPUT;
        }
        fclose(f);
        status = read_file(path, &set, &src);
    }
    if (status == EXIT_OK) {
        if (test) {
            status = run_examples(&set, &src);
        } else {
            char *dir = NULL;
            if (out == NULL) {
                /* a package's docs go in its doc/; a file's in ./doc */
                dir = package ? join3(path, "/", "doc") : plum_strdup("doc");
                out = dir;
            }
            int err = plum_doc_write(&set, format, out);
            if (err != 0) {
                status = EXIT_NOINPUT;
            } else if (strcmp(out, "-") != 0) {
                fprintf(stderr, "plum doc: %zu module%s documented in %s\n", set.module_count,
                        set.module_count == 1 ? "" : "s", out);
            }
            plum_free(dir);
        }
    }
    set_free(&set);
    plum_free(src.root);
    plum_free(src.lib);
    plum_free(src.seed);
    return status;
}
