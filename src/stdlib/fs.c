/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* The fs module: files and directories. Failures throw IOError with the
 * operating system's reason. */
#include "stdlib/native.h"

#include "stdlib/platform.h"
#include "util/alloc.h"
#include "util/array.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#if defined(_WIN32)
#define IS_WIN_SEP(c) ((c) == '\\')
#else
#define IS_WIN_SEP(c) false
#endif

/* A path argument, refusing zero bytes (they would cut it short). */
static const char *path_of(PlumNative *n, const char *what, PlumValue v) {
    const PlumString *s = plum_as_string(v);
    if (s->len == 0) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s(\"\"): the path is empty", what);
        return NULL;
    }
    if (memchr(s->chars, '\0', s->len) != NULL) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s(): the path contains a zero byte", what);
        return NULL;
    }
    return s->chars;
}

static bool io_fail(PlumNative *n, const char *what, const char *path, int err) {
    return plum_native_throw(n, PLUM_ERROR_IO, "%s(\"%s\"): %s", what, path, strerror(err));
}

static bool fs_read(ARGS) {
    (void)argc;
    const char *path = path_of(n, "read", args[0]);
    if (path == NULL) {
        return false;
    }
    if (plum_os_is_dir(path)) {
        return plum_native_throw(n, PLUM_ERROR_IO, "read(\"%s\"): this is a directory", path);
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return io_fail(n, "read", path, errno);
    }
    PLUM_ARRAY(char) text = {0};
    char chunk[8192];
    size_t got;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) {
        for (size_t i = 0; i < got; i++) {
            plum_array_push(&text, chunk[i]);
        }
    }
    bool failed = ferror(f) != 0;
    fclose(f);
    if (failed) {
        plum_array_free(&text);
        return plum_native_throw(n, PLUM_ERROR_IO, "read(\"%s\"): the file couldn't be read", path);
    }
    *result = plum_str_value(text.items != NULL ? text.items : "", text.len);
    plum_array_free(&text);
    return true;
}

static bool put_file(PlumNative *n, const char *what, const char *mode, const PlumValue *args,
                     PlumValue *result) {
    const char *path = path_of(n, what, args[0]);
    if (path == NULL) {
        return false;
    }
    const PlumString *text = plum_as_string(args[1]);
    FILE *f = fopen(path, mode);
    if (f == NULL) {
        return io_fail(n, what, path, errno);
    }
    size_t wrote = fwrite(text->chars, 1, text->len, f);
    bool ok = wrote == text->len && fclose(f) == 0;
    if (!ok) {
        return plum_native_throw(n, PLUM_ERROR_IO, "%s(\"%s\"): the file couldn't be written", what,
                                 path);
    }
    *result = plum_none();
    return true;
}

static bool fs_write(ARGS) {
    (void)argc;
    return put_file(n, "write", "wb", args, result);
}

static bool fs_append(ARGS) {
    (void)argc;
    return put_file(n, "append", "ab", args, result);
}

static bool fs_exists(ARGS) {
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    bool found = false;
    if (s->len > 0 && memchr(s->chars, '\0', s->len) == NULL) {
        FILE *f = fopen(s->chars, "rb");
        found = f != NULL || plum_os_is_dir(s->chars);
        if (f != NULL) {
            fclose(f);
        }
    }
    (void)n;
    *result = plum_bool(found);
    return true;
}

static bool fs_is_dir(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    *result =
        plum_bool(s->len > 0 && memchr(s->chars, '\0', s->len) == NULL && plum_os_is_dir(s->chars));
    return true;
}

static bool fs_remove(ARGS) {
    (void)argc;
    const char *path = path_of(n, "remove", args[0]);
    if (path == NULL) {
        return false;
    }
    int err = plum_os_is_dir(path) ? plum_os_remove_dir(path) : (remove(path) == 0 ? 0 : errno);
    if (err != 0) {
        return io_fail(n, "remove", path, err);
    }
    *result = plum_none();
    return true;
}

static bool fs_rename(ARGS) {
    (void)argc;
    const char *from = path_of(n, "rename", args[0]);
    const char *to = from != NULL ? path_of(n, "rename", args[1]) : NULL;
    if (to == NULL) {
        return false;
    }
    if (rename(from, to) != 0) {
        return io_fail(n, "rename", from, errno);
    }
    *result = plum_none();
    return true;
}

static bool fs_make_dir(ARGS) {
    (void)argc;
    const char *path = path_of(n, "make_dir", args[0]);
    if (path == NULL) {
        return false;
    }
    int err = plum_os_make_dir(path);
    if (err != 0 && !(err == EEXIST && plum_os_is_dir(path))) {
        return io_fail(n, "make_dir", path, err);
    }
    *result = plum_none();
    return true;
}

static bool is_separator(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

/* make_dirs(path): the directory and every missing one above it, like
 * `mkdir -p`. */
static bool fs_make_dirs(ARGS) {
    (void)argc;
    const char *path = path_of(n, "make_dirs", args[0]);
    if (path == NULL) {
        return false;
    }
    size_t len = strlen(path);
    char *buf = plum_alloc(len + 1);
    memcpy(buf, path, len + 1);
    for (size_t i = 1; i <= len; i++) {
        /* each prefix that ends before a separator, then the whole path;
         * not a root (`/`, `C:\`) or an empty part (`a//b`) */
        if (i < len && !(is_separator(buf[i]) && !is_separator(buf[i - 1]) && buf[i - 1] != ':')) {
            continue;
        }
        char saved = buf[i];
        buf[i] = '\0';
        int err = plum_os_make_dir(buf);
        if (err != 0 && !(err == EEXIST && plum_os_is_dir(buf))) {
            bool ok = io_fail(n, "make_dirs", buf, err);
            plum_free(buf);
            return ok;
        }
        buf[i] = saved;
    }
    plum_free(buf);
    *result = plum_none();
    return true;
}

static void add_name(void *ctx, const char *name) {
    plum_list_push((PlumList *)ctx, plum_str_value(name, strlen(name)));
}

static int by_text(const void *a, const void *b) {
    const PlumString *x = plum_as_string(*(const PlumValue *)a);
    const PlumString *y = plum_as_string(*(const PlumValue *)b);
    size_t len = x->len < y->len ? x->len : y->len;
    int c = memcmp(x->chars, y->chars, len);
    return c != 0 ? c : (x->len > y->len) - (x->len < y->len);
}

/* list(dir): the names in a directory, sorted. */
static bool fs_list(ARGS) {
    (void)argc;
    const char *path = path_of(n, "list", args[0]);
    if (path == NULL) {
        return false;
    }
    PlumList *out = plum_list_new(0);
    int err = plum_os_list_dir(path, add_name, out);
    if (err != 0) {
        plum_release(plum_obj(&out->obj));
        return io_fail(n, "list", path, err);
    }
    if (out->len > 1) {
        qsort(out->items, out->len, sizeof(PlumValue), by_text);
    }
    *result = plum_obj(&out->obj);
    return true;
}

static bool fs_temp_dir(ARGS) {
    (void)n;
    (void)args;
    (void)argc;
    char buf[4096];
    plum_os_temp_dir(buf, sizeof buf);
    *result = plum_str_value(buf, strlen(buf));
    return true;
}

/* ------------------------------------------------------------------ */
/* glob and walk                                                       */
/* ------------------------------------------------------------------ */

#define MAX_BRACE_PATTERNS 1024

typedef PLUM_ARRAY(char) Buf;
typedef PLUM_ARRAY(char *) Strings;

static void strings_free(Strings *s) {
    for (size_t i = 0; i < s->len; i++) {
        plum_free(s->items[i]);
    }
    plum_array_free(s);
}

/* The character starting at s[*i] (moving *i past it), UTF-8 decoded
 * loosely: enough to compare characters and ranges. */
static uint32_t next_cp(const char *s, size_t len, size_t *i) {
    unsigned char c = (unsigned char)s[*i];
    size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1Fu) : n == 3 ? (c & 0x0Fu) : (c & 0x07u);
    size_t k = 1;
    for (; k < n && *i + k < len && ((unsigned char)s[*i + k] & 0xC0) == 0x80; k++) {
        cp = (cp << 6) | ((unsigned char)s[*i + k] & 0x3Fu);
    }
    *i += k;
    return k == n ? cp : c;
}

/* At p[*i] just past a '[': does the set hold c? Moves *i past the ']'.
 * Returns -1 if the set has no ']' (the '[' is then a plain character). */
static int set_has(const char *p, size_t len, size_t *i, uint32_t c) {
    size_t at = *i;
    bool negate = at < len && (p[at] == '!' || p[at] == '^');
    if (negate) {
        at++;
    }
    bool found = false, first = true;
    while (at < len && (p[at] != ']' || first)) {
        first = false;
        uint32_t lo = next_cp(p, len, &at), hi = lo;
        if (at + 1 < len && p[at] == '-' && p[at + 1] != ']') {
            at++;
            hi = next_cp(p, len, &at);
        }
        found = found || (c >= lo && c <= hi);
    }
    if (at >= len) {
        return -1;
    }
    *i = at + 1;
    return found != negate;
}

/*
 * Does `name` (one part of a path) match `pat` (one part of a pattern):
 * * any run of characters, ? one, [abc] [a-z] [!abc] one of a set. A name
 * starting with '.' needs the pattern to start with one too.
 */
static bool name_matches(const char *pat, size_t plen, const char *name, size_t nlen) {
    if (nlen > 0 && name[0] == '.' && (plen == 0 || pat[0] != '.')) {
        return false;
    }
    size_t p = 0, n = 0, star_p = SIZE_MAX, star_n = 0;
    while (n < nlen) {
        if (p < plen && pat[p] == '*') {
            while (p < plen && pat[p] == '*') {
                p++;
            }
            star_p = p;
            star_n = n;
            continue;
        }
        if (p < plen) {
            size_t pi = p, ni = n;
            uint32_t c = next_cp(name, nlen, &ni);
            bool ok;
            if (pat[p] == '?') {
                ok = true;
                pi++;
            } else if (pat[p] == '[') {
                pi++;
                int has = set_has(pat, plen, &pi, c);
                if (has < 0) { /* a lone [ */
                    pi = p + 1;
                    ok = c == '[';
                } else {
                    ok = has == 1;
                }
            } else {
                ok = next_cp(pat, plen, &pi) == c;
            }
            if (ok) {
                p = pi;
                n = ni;
                continue;
            }
        }
        if (star_p == SIZE_MAX) {
            return false;
        }
        p = star_p; /* let the last * take one more character */
        next_cp(name, nlen, &star_n);
        n = star_n;
    }
    while (p < plen && pat[p] == '*') {
        p++;
    }
    return p == plen;
}

static bool has_wildcard(const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '*' || s[i] == '?' || s[i] == '[') {
            return true;
        }
    }
    return false;
}

/* The parts of a /-separated path or pattern (empty parts dropped). */
static void split_parts(const char *s, size_t len, Strings *out) {
    size_t start = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i == len || s[i] == '/' || IS_WIN_SEP(s[i])) {
            if (i > start) {
                plum_array_push(out, plum_strndup(s + start, i - start));
            }
            start = i + 1;
        }
    }
}

/* Does a path's parts match a pattern's parts, where ** matches any
 * number of parts? */
static bool parts_match(char *const *pat, size_t np, char *const *path, size_t nq) {
    if (np == 0) {
        return nq == 0;
    }
    if (strcmp(pat[0], "**") == 0) {
        for (size_t skip = 0; skip <= nq; skip++) {
            if (parts_match(pat + 1, np - 1, path + skip, nq - skip)) {
                return true;
            }
        }
        return false;
    }
    return nq > 0 && name_matches(pat[0], strlen(pat[0]), path[0], strlen(path[0])) &&
           parts_match(pat + 1, np - 1, path + 1, nq - 1);
}

/* Ignore patterns: one without a / matches a name anywhere; one with a /
 * matches the path's last parts ("a/b" ignores x/a/b and a/b). */
typedef struct Ignore {
    Strings names;             /* patterns without a / */
    PLUM_ARRAY(Strings) paths; /* the parts of those with one */
} Ignore;

static void ignore_init(Ignore *ig, PlumValue list) {
    memset(ig, 0, sizeof *ig);
    if (plum_is_none(list)) {
        return;
    }
    const PlumList *l = plum_as_list(list);
    for (size_t i = 0; i < l->len; i++) {
        const PlumString *s = plum_as_string(l->items[i]);
        bool slash = false;
        for (size_t k = 0; k < s->len; k++) {
            slash = slash || s->chars[k] == '/';
        }
        if (!slash) {
            plum_array_push(&ig->names, plum_strndup(s->chars, s->len));
        } else {
            Strings parts = {0};
            plum_array_push(&parts, plum_strdup("**")); /* it may match the end of a path */
            split_parts(s->chars, s->len, &parts);
            plum_array_push(&ig->paths, parts);
        }
    }
}

static void ignore_free(Ignore *ig) {
    strings_free(&ig->names);
    for (size_t i = 0; i < ig->paths.len; i++) {
        strings_free(&ig->paths.items[i]);
    }
    plum_array_free(&ig->paths);
}

/* Is the entry `name`, at `path`, ignored? */
static bool ignored(const Ignore *ig, const char *name, const char *path) {
    for (size_t i = 0; i < ig->names.len; i++) {
        const char *p = ig->names.items[i];
        /* an ignore pattern may name hidden files with * (".*" or "*") */
        if (name_matches(p, strlen(p), name, strlen(name)) ||
            (name[0] == '.' && p[0] == '*' &&
             name_matches(p + 1, strlen(p + 1), name + 1, strlen(name + 1)))) {
            return true;
        }
    }
    if (ig->paths.len == 0) {
        return false;
    }
    Strings parts = {0};
    split_parts(path, strlen(path), &parts);
    bool hit = false;
    for (size_t i = 0; i < ig->paths.len && !hit; i++) {
        hit = parts_match(ig->paths.items[i].items, ig->paths.items[i].len, parts.items, parts.len);
    }
    strings_free(&parts);
    return hit;
}

/* base joined with name by a '/' ("" and "." as base give name alone). */
static char *join(const char *base, const char *name) {
    size_t b = strlen(base), k = strlen(name);
    if (b == 0) {
        return plum_strdup(name);
    }
    bool sep = base[b - 1] == '/' || IS_WIN_SEP(base[b - 1]);
    char *out = plum_alloc(b + k + 2);
    memcpy(out, base, b);
    if (!sep) {
        out[b++] = '/';
    }
    memcpy(out + b, name, k + 1);
    return out;
}

static void add_cname(void *ctx, const char *name) {
    plum_array_push((Strings *)ctx, plum_strdup(name));
}

static int by_cstr(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The names in a directory, sorted; 0 or an errno-style code. */
static int sorted_names(const char *dir, Strings *names) {
    int err = plum_os_list_dir(dir[0] != '\0' ? dir : ".", add_cname, names);
    if (err == 0 && names->len > 1) {
        qsort(names->items, names->len, sizeof(char *), by_cstr);
    }
    return err;
}

/* Expand {a,b} alternatives; false if there would be too many. */
static bool expand_braces(const char *s, Strings *out) {
    size_t len = strlen(s), open = SIZE_MAX;
    int depth = 0;
    for (size_t i = 0; i < len; i++) { /* the first { with a matching } */
        if (s[i] == '{') {
            if (depth++ == 0) {
                open = i;
            }
        } else if (s[i] == '}' && depth > 0 && --depth == 0) {
            /* the alternatives, split at top-level commas */
            size_t start = open + 1;
            int d = 0;
            bool comma = false;
            for (size_t k = open + 1; k <= i; k++) {
                if (k < i && s[k] == '{') {
                    d++;
                } else if (k < i && s[k] == '}') {
                    d--;
                } else if (k == i || (s[k] == ',' && d == 0)) {
                    comma = comma || k < i;
                    if (k == i && !comma) {
                        break; /* "{x}" with no comma: plain text */
                    }
                    Buf b = {0};
                    for (size_t j = 0; j < open; j++) {
                        plum_array_push(&b, s[j]);
                    }
                    for (size_t j = start; j < k; j++) {
                        plum_array_push(&b, s[j]);
                    }
                    for (size_t j = i + 1; j <= len; j++) {
                        plum_array_push(&b, s[j]); /* with the '\0' */
                    }
                    bool ok = expand_braces(b.items, out);
                    plum_array_free(&b);
                    if (!ok) {
                        return false;
                    }
                    start = k + 1;
                }
            }
            if (comma) {
                return true;
            }
            depth = 0;
            open = SIZE_MAX;
        }
    }
    if (out->len >= MAX_BRACE_PATTERNS) {
        return false;
    }
    plum_array_push(out, plum_strdup(s));
    return true;
}

typedef struct Globber {
    char *const *parts;
    size_t count;
    const Ignore *ignore;
    Strings found;
} Globber;

/* Everything under dir (for a trailing **), not following links. */
static void glob_all(Globber *g, const char *dir) {
    Strings names = {0};
    if (sorted_names(dir, &names) == 0) {
        for (size_t i = 0; i < names.len; i++) {
            const char *name = names.items[i];
            char *path = join(dir, name);
            if (name[0] == '.' || ignored(g->ignore, name, path)) {
                plum_free(path);
                continue;
            }
            int64_t size;
            bool is_dir = plum_os_file_kind(path, &size) == PLUM_FILE_DIR;
            plum_array_push(&g->found, path);
            if (is_dir) {
                glob_all(g, path);
            }
        }
    }
    strings_free(&names);
}

/* Match parts[i..] in the directory `base` ("" for the working one). */
static void glob_at(Globber *g, const char *base, size_t i) {
    if (i == g->count) {
        if (base[0] != '\0') {
            plum_array_push(&g->found, plum_strdup(base));
        }
        return;
    }
    const char *part = g->parts[i];
    bool last = i + 1 == g->count;
    if (strcmp(part, "**") == 0) {
        if (last) {
            glob_all(g, base);
            return;
        }
        glob_at(g, base, i + 1); /* no directories */
        Strings names = {0};
        if (sorted_names(base, &names) == 0) {
            for (size_t k = 0; k < names.len; k++) {
                const char *name = names.items[k];
                char *path = join(base, name);
                int64_t size;
                if (name[0] != '.' && !ignored(g->ignore, name, path) &&
                    plum_os_file_kind(path, &size) == PLUM_FILE_DIR) {
                    glob_at(g, path, i); /* one more, and maybe others */
                }
                plum_free(path);
            }
        }
        strings_free(&names);
        return;
    }
    if (!has_wildcard(part, strlen(part))) {
        char *path = join(base, part);
        int64_t size;
        if (!ignored(g->ignore, part, path) &&
            (last ? plum_os_file_kind(path, &size) != PLUM_FILE_NONE : plum_os_is_dir(path))) {
            glob_at(g, path, i + 1);
        }
        plum_free(path);
        return;
    }
    Strings names = {0};
    if (sorted_names(base, &names) == 0) {
        for (size_t k = 0; k < names.len; k++) {
            const char *name = names.items[k];
            if (!name_matches(part, strlen(part), name, strlen(name))) {
                continue;
            }
            char *path = join(base, name);
            if (!ignored(g->ignore, name, path) && (last || plum_os_is_dir(path))) {
                glob_at(g, path, i + 1);
            }
            plum_free(path);
        }
    }
    strings_free(&names);
}

static PlumValue sorted_list(Strings *found) {
    if (found->len > 1) {
        qsort(found->items, found->len, sizeof(char *), by_cstr);
    }
    PlumList *out = plum_list_new(found->len);
    for (size_t i = 0; i < found->len; i++) {
        if (i > 0 && strcmp(found->items[i], found->items[i - 1]) == 0) {
            continue; /* found by two patterns, or by ** in two ways */
        }
        plum_list_push(out, plum_str_value(found->items[i], strlen(found->items[i])));
    }
    return plum_obj(&out->obj);
}

/* glob(pattern, ignore): the paths that match, sorted. */
static bool fs_glob(ARGS) {
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    if (s->len == 0) {
        return plum_native_throw(n, PLUM_ERROR_IO, "glob(\"\"): the pattern is empty");
    }
    if (memchr(s->chars, '\0', s->len) != NULL) {
        return plum_native_throw(n, PLUM_ERROR_IO, "glob(): the pattern contains a zero byte");
    }
    Strings patterns = {0};
    if (!expand_braces(s->chars, &patterns)) {
        strings_free(&patterns);
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "glob(\"%s\"): the {,} alternatives make more than %d patterns",
                                 s->chars, MAX_BRACE_PATTERNS);
    }
    Ignore ig;
    ignore_init(&ig, argc > 1 ? args[1] : plum_none());
    Globber g = {NULL, 0, &ig, {0}};
    for (size_t p = 0; p < patterns.len; p++) {
        const char *pat = patterns.items[p];
        Strings parts = {0};
        split_parts(pat, strlen(pat), &parts);
        g.parts = parts.items;
        g.count = parts.len;
        /* an absolute pattern starts at the root */
        glob_at(&g, pat[0] == '/' || IS_WIN_SEP(pat[0]) ? "/" : "", 0);
        strings_free(&parts);
    }
    *result = sorted_list(&g.found);
    strings_free(&g.found);
    strings_free(&patterns);
    ignore_free(&ig);
    return true;
}

typedef struct Walker {
    PlumNative *n;
    const Ignore *ignore;
    PlumList *out;
    size_t root_len; /* of the root and its '/' in each path, for ignore paths */
} Walker;

static const char *kind_name(PlumFileKind kind) {
    return kind == PLUM_FILE_REGULAR ? "file"
           : kind == PLUM_FILE_DIR   ? "dir"
           : kind == PLUM_FILE_LINK  ? "link"
                                     : "other";
}

static bool walk_dir(Walker *w, const char *dir) {
    Strings names = {0};
    int err = sorted_names(dir, &names);
    if (err != 0) {
        strings_free(&names);
        return io_fail(w->n, "walk", dir, err);
    }
    bool ok = true;
    for (size_t i = 0; ok && i < names.len; i++) {
        const char *name = names.items[i];
        char *path = join(dir, name);
        const char *rel = strlen(path) >= w->root_len ? path + w->root_len : path;
        if (ignored(w->ignore, name, rel)) {
            plum_free(path);
            continue;
        }
        int64_t size;
        PlumFileKind kind = plum_os_file_kind(path, &size);
        if (kind != PLUM_FILE_NONE) { /* gone since it was listed: leave it out */
            PlumTuple *t = plum_tuple_new(3);
            t->items[0] = plum_str_value(path, strlen(path));
            t->items[1] = plum_str_value(kind_name(kind), strlen(kind_name(kind)));
            t->items[2] = plum_int(size);
            plum_list_push(w->out, plum_obj(&t->obj));
            if (kind == PLUM_FILE_DIR) {
                ok = walk_dir(w, path);
            }
        }
        plum_free(path);
    }
    strings_free(&names);
    return ok;
}

/* walk(path, ignore): everything under path, depth first, sorted. */
static bool fs_walk(ARGS) {
    const char *path = path_of(n, "walk", args[0]);
    if (path == NULL) {
        return false;
    }
    if (!plum_os_is_dir(path)) {
        int64_t size;
        return plum_os_file_kind(path, &size) == PLUM_FILE_NONE
                   ? io_fail(n, "walk", path, ENOENT)
                   : plum_native_throw(n, PLUM_ERROR_IO, "walk(\"%s\"): this is not a directory",
                                       path);
    }
    /* "." walks the working directory with paths like "a/b"; "src/" with "src/a". */
    size_t len = strlen(path);
    while (len > 1 && (path[len - 1] == '/' || IS_WIN_SEP(path[len - 1]))) {
        len--;
    }
    char *root = len == 1 && path[0] == '.' ? plum_strdup("") : plum_strndup(path, len);
    Ignore ig;
    ignore_init(&ig, argc > 1 ? args[1] : plum_none());
    Walker w = {n, &ig, plum_list_new(0), 0};
    size_t rl = strlen(root);
    w.root_len = rl == 0 ? 0 : rl + (root[rl - 1] == '/' || IS_WIN_SEP(root[rl - 1]) ? 0 : 1);
    bool ok = walk_dir(&w, root);
    plum_free(root);
    ignore_free(&ig);
    if (!ok) {
        plum_release(plum_obj(&w.out->obj));
        return false;
    }
    *result = plum_obj(&w.out->obj);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"read", "(path: str) -> str", fs_read, "the whole file as text"},
    {"write", "(path: str, text: str)", fs_write, "make or replace the file with text"},
    {"append", "(path: str, text: str)", fs_append, "add text to the end of the file"},
    {"exists", "(path: str) -> bool", fs_exists, "is there a file or directory at path?"},
    {"is_dir", "(path: str) -> bool", fs_is_dir, "is path a directory?"},
    {"remove", "(path: str)", fs_remove, "delete a file, or an empty directory"},
    {"rename", "(from: str, to: str)", fs_rename, "move or rename a file or directory"},
    {"make_dir", "(path: str)", fs_make_dir, "make a directory (fine if it already exists)"},
    {"make_dirs", "(path: str)", fs_make_dirs,
     "make a directory and every missing one above it (fine if they exist)"},
    {"list", "(path: str) -> list[str]", fs_list, "the names in a directory, sorted"},
    {"temp_dir", "() -> str", fs_temp_dir, "a directory for temporary files"},
    {"glob", "(pattern: str, ignore: list[str] = []) -> list[str]", fs_glob,
     "the paths that match a pattern such as src/**/*.plum, sorted"},
    {"walk", "(path: str, ignore: list[str] = []) -> list[(str, str, int)]", fs_walk,
     "everything under a directory, depth first and sorted, as (path, kind, size)"},
};

const PlumNativeModule plum_module_fs = {
    "fs", "files and directories", functions, sizeof functions / sizeof functions[0], NULL, 0,
};
