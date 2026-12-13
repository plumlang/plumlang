/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The dotenv module: `.env` files, the NAME=value lines services keep
 * their settings in, read into a map or into the environment.
 *
 * A line is blank, a `#` comment, or `[export ]NAME=value`. A value is
 * bare (trimmed, ending at a ` #` comment), in single quotes (exactly as
 * written), or in double quotes (with \n \t \r \" \\ \$ escapes). Quoted
 * values may span lines. `$NAME` and `${NAME}` are left alone unless
 * expansion is asked for, since a shell would expand them and a value
 * read from a file shouldn't change by surprise.
 */
#include "stdlib/native.h"

#include "stdlib/platform.h"
#include "util/array.h"
#include "vm/table.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

typedef PLUM_ARRAY(char) Buf;

typedef struct Parser {
    PlumNative *n;
    const char *fn; /* "parse" or "load", for errors */
    const char *s;
    size_t len;
    size_t at;
    unsigned line;
    unsigned opened; /* the line a quoted value started on */
    bool expand;
    PlumTable *out;
} Parser;

static bool fail(Parser *p, const char *what) {
    return plum_native_throw(p->n, PLUM_ERROR_PARSE, "dotenv.%s: line %u: %s", p->fn, p->line,
                             what);
}

static bool is_name_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_name_char(char c) {
    return is_name_start(c) || (c >= '0' && c <= '9') || c == '.';
}

static bool at_end(const Parser *p) {
    return p->at >= p->len;
}

static char peek(const Parser *p) {
    return at_end(p) ? '\0' : p->s[p->at];
}

static void skip_blanks(Parser *p) {
    while (!at_end(p) && (peek(p) == ' ' || peek(p) == '\t')) {
        p->at++;
    }
}

/* Past the end of the line (\n, \r\n or \r). */
static void next_line(Parser *p) {
    while (!at_end(p) && peek(p) != '\n' && peek(p) != '\r') {
        p->at++;
    }
    if (peek(p) == '\r') {
        p->at++;
    }
    if (peek(p) == '\n') {
        p->at++;
    }
    p->line++;
}

static bool at_line_end(const Parser *p) {
    return at_end(p) || peek(p) == '\n' || peek(p) == '\r';
}

static void put(Buf *b, const char *s, size_t len) {
    plum_array_reserve(b, len);
    memcpy(b->items + b->len, s, len);
    b->len += len;
}

/* The value of `name` for $NAME: one read earlier in the file, else the
 * environment's, else "". */
static void put_variable(Parser *p, Buf *b, const char *name, size_t len) {
    PlumValue key = plum_str_value(name, len);
    PlumValue *found = plum_table_find(p->out, key);
    plum_release(key);
    if (found != NULL) {
        const PlumString *s = plum_as_string(*found);
        put(b, s->chars, s->len);
        return;
    }
    char buf[256];
    if (len < sizeof buf) {
        memcpy(buf, name, len);
        buf[len] = '\0';
        const char *v = getenv(buf);
        if (v != NULL) {
            put(b, v, strlen(v));
        }
    }
}

/* $NAME or ${NAME} at p->at (on the '$'); false if it isn't one, and
 * the '$' is then an ordinary character. */
static bool expand_at(Parser *p, Buf *b) {
    size_t at = p->at + 1;
    bool braced = at < p->len && p->s[at] == '{';
    if (braced) {
        at++;
    }
    size_t start = at;
    if (at >= p->len || !is_name_start(p->s[at])) {
        return false;
    }
    while (at < p->len && (is_name_char(p->s[at]) && p->s[at] != '.')) {
        at++;
    }
    size_t end = at;
    if (braced) {
        if (at >= p->len || p->s[at] != '}') {
            return false;
        }
        at++;
    }
    put_variable(p, b, p->s + start, end - start);
    p->at = at;
    return true;
}

/* A value in single quotes: exactly as written, over lines too. */
static bool single_quoted(Parser *p, Buf *b) {
    p->at++; /* ' */
    for (;;) {
        if (at_end(p)) {
            p->line = p->opened;
            return fail(p, "the value in single quotes has no closing quote");
        }
        char c = p->s[p->at++];
        if (c == '\'') {
            return true;
        }
        if (c == '\r' && peek(p) == '\n') {
            continue; /* \r\n inside the quotes is a \n */
        }
        if (c == '\n') {
            p->line++;
        }
        plum_array_push(b, c);
    }
}

/* A value in double quotes: escapes, $NAME when expanding, over lines. */
static bool double_quoted(Parser *p, Buf *b) {
    p->at++; /* " */
    for (;;) {
        if (at_end(p)) {
            p->line = p->opened;
            return fail(p, "the value in double quotes has no closing quote");
        }
        char c = p->s[p->at];
        if (c == '"') {
            p->at++;
            return true;
        }
        if (c == '\\' && p->at + 1 < p->len) {
            char e = p->s[p->at + 1];
            const char *to = e == 'n'    ? "\n"
                             : e == 't'  ? "\t"
                             : e == 'r'  ? "\r"
                             : e == '"'  ? "\""
                             : e == '\\' ? "\\"
                             : e == '$'  ? "$"
                                         : NULL;
            if (to != NULL) {
                plum_array_push(b, to[0]);
                p->at += 2;
                continue;
            }
        }
        if (c == '$' && p->expand && expand_at(p, b)) {
            continue;
        }
        if (c == '\r' && p->at + 1 < p->len && p->s[p->at + 1] == '\n') {
            p->at++; /* \r\n inside the quotes is a \n */
            continue;
        }
        if (c == '\n') {
            p->line++;
        }
        plum_array_push(b, c);
        p->at++;
    }
}

/* A bare value: to the end of the line or a # after a blank, trimmed. */
static void bare(Parser *p, Buf *b) {
    while (!at_line_end(p)) {
        char c = peek(p);
        if (c == '#' && (p->s[p->at - 1] == ' ' || p->s[p->at - 1] == '\t')) {
            break; /* a comment; `a=#1` keeps its # */
        }
        if (c == '$' && p->expand && expand_at(p, b)) {
            continue;
        }
        plum_array_push(b, c);
        p->at++;
    }
    while (b->len > 0 && (b->items[b->len - 1] == ' ' || b->items[b->len - 1] == '\t')) {
        b->len--;
    }
}

static bool starts_with_word(const Parser *p, const char *w) {
    size_t k = strlen(w);
    return p->len - p->at > k && memcmp(p->s + p->at, w, k) == 0 &&
           (p->s[p->at + k] == ' ' || p->s[p->at + k] == '\t');
}

/* One NAME=value line, at its first character. */
static bool assignment(Parser *p) {
    if (starts_with_word(p, "export")) {
        p->at += 6;
        skip_blanks(p);
    }
    size_t start = p->at;
    if (!is_name_start(peek(p))) {
        return fail(p, "expected NAME=value; a name starts with a letter or _");
    }
    while (!at_end(p) && is_name_char(peek(p))) {
        p->at++;
    }
    size_t end = p->at;
    if (!at_line_end(p) && peek(p) != '=' && peek(p) != ' ' && peek(p) != '\t') {
        return fail(p, "a name is letters, digits, _ and . only");
    }
    skip_blanks(p);
    if (peek(p) != '=') {
        return fail(p, "expected NAME=value; there is no '=' after the name");
    }
    p->at++;
    skip_blanks(p);
    Buf value = {0};
    bool ok = true;
    if (peek(p) == '\'' || peek(p) == '"') {
        p->opened = p->line;
        ok = peek(p) == '\'' ? single_quoted(p, &value) : double_quoted(p, &value);
        if (ok) {
            skip_blanks(p);
            if (!at_line_end(p) && peek(p) != '#') {
                ok = fail(p, "only a # comment may follow the closing quote");
            }
        }
    } else {
        bare(p, &value);
    }
    if (ok) {
        plum_table_put(p->out, plum_str_value(p->s + start, end - start),
                       plum_str_value(value.items != NULL ? value.items : "", value.len));
        next_line(p);
    }
    plum_array_free(&value);
    return ok;
}

static bool parse(Parser *p) {
    if (p->len >= 3 && memcmp(p->s, "\xEF\xBB\xBF", 3) == 0) {
        p->at = 3; /* a byte-order mark */
    }
    while (!at_end(p)) {
        skip_blanks(p);
        if (at_line_end(p) || peek(p) == '#') {
            next_line(p);
            continue;
        }
        if (!assignment(p)) {
            return false;
        }
    }
    return true;
}

static bool parse_text(PlumNative *n, const char *fn, const PlumString *text, bool expand,
                       PlumValue *result) {
    PlumTable *out = plum_native_new_map(n);
    Parser p = {n, fn, text->chars, text->len, 0, 1, 1, expand, out};
    if (!parse(&p)) {
        plum_release(plum_obj(&out->obj));
        return false;
    }
    *result = plum_obj(&out->obj);
    return true;
}

static bool d_parse(ARGS) {
    bool expand = argc > 1 && !plum_is_none(args[1]) && plum_as_bool(args[1]);
    return parse_text(n, "parse", plum_as_string(args[0]), expand, result);
}

/* The whole file at `path`, or false having thrown an IOError. */
static bool read_file(PlumNative *n, const char *path, Buf *text) {
    if (plum_os_is_dir(path)) {
        return plum_native_throw(n, PLUM_ERROR_IO, "dotenv.load(\"%s\"): this is a directory",
                                 path);
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return plum_native_throw(n, PLUM_ERROR_IO, "dotenv.load(\"%s\"): %s", path,
                                 strerror(errno));
    }
    char chunk[8192];
    size_t got;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) {
        put(text, chunk, got);
    }
    bool failed = ferror(f) != 0;
    fclose(f);
    if (failed) {
        return plum_native_throw(n, PLUM_ERROR_IO, "dotenv.load(\"%s\"): the file couldn't be read",
                                 path);
    }
    return true;
}

/* load(path, override, expand): the file's variables into the environment. */
static bool d_load(ARGS) {
    const PlumString *path = argc > 0 && !plum_is_none(args[0]) ? plum_as_string(args[0]) : NULL;
    const char *file = path != NULL ? path->chars : ".env";
    bool override = argc > 1 && !plum_is_none(args[1]) && plum_as_bool(args[1]);
    bool expand = argc > 2 && !plum_is_none(args[2]) && plum_as_bool(args[2]);
    if (path != NULL && (path->len == 0 || memchr(path->chars, '\0', path->len) != NULL)) {
        return plum_native_throw(n, PLUM_ERROR_IO,
                                 "dotenv.load: the path is empty or has a zero "
                                 "byte");
    }
    Buf text = {0};
    if (!read_file(n, file, &text)) {
        plum_array_free(&text);
        return false;
    }
    PlumString *s = plum_string_new(text.items != NULL ? text.items : "", text.len);
    plum_array_free(&text);
    PlumValue map;
    bool ok = parse_text(n, "load", s, expand, &map);
    plum_release(plum_obj(&s->obj));
    if (!ok) {
        return false;
    }
    const PlumTable *t = plum_as_table(map);
    for (size_t i = 0; i < t->used; i++) {
        const PlumTableEntry *e = &t->entries[i];
        if (e->removed) {
            continue;
        }
        const PlumString *name = plum_as_string(e->key);
        const PlumString *value = plum_as_string(e->value);
        if (memchr(value->chars, '\0', value->len) != NULL) {
            plum_native_throw(n, PLUM_ERROR_VALUE,
                              "dotenv.load: the value of %s holds a zero byte, which an "
                              "environment variable can't",
                              name->chars);
            plum_release(map); /* after the message: the name is in the map */
            return false;
        }
        if (!override && getenv(name->chars) != NULL) {
            continue;
        }
        if (plum_os_set_env(name->chars, value->chars) != 0) {
            plum_native_throw(n, PLUM_ERROR_IO, "dotenv.load: %s couldn't be set", name->chars);
            plum_release(map);
            return false;
        }
    }
    *result = map;
    return true;
}

static const PlumNativeFunction functions[] = {
    {"parse", "(text: str, expand: bool = bad) -> map[str, str]", d_parse,
     "the NAME=value lines of .env text as a map; with expand, $NAME and ${NAME} are replaced"},
    {"load", "(path: str = \".env\", override: bool = bad, expand: bool = bad) -> map[str, str]",
     d_load,
     "read a .env file into the environment (keeping variables already set, unless override) "
     "and give its map"},
};

const PlumNativeModule plum_module_dotenv = {
    "dotenv",  "read .env files into a map or the environment",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
