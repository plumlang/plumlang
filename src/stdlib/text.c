/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The text module: formatting text for people. Wrapping to a width,
 * indenting and dedenting, cutting with an ellipsis, and changing the
 * case of identifiers (snake_case, camelCase, kebab-case, Title Case).
 *
 * Widths are terminal columns, not characters: an East Asian wide
 * character or an emoji takes two, a combining mark none
 * (util/unicode.h). Case changes know Latin, Greek, Cyrillic and the
 * other scripts util/unicode.c maps.
 */
#include "stdlib/native.h"

#include "util/alloc.h"
#include "util/array.h"
#include "util/unicode.h"

#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#define DEFAULT_ELLIPSIS "\xE2\x80\xA6" /* … */

typedef PLUM_ARRAY(char) Buf;

static void put(Buf *b, const char *s, size_t len) {
    if (len > 0) {
        plum_array_reserve(b, len);
        memcpy(b->items + b->len, s, len);
        b->len += len;
    }
}

static void put_cp(Buf *b, uint32_t cp) {
    char out[4];
    put(b, out, plum_unicode_encode(cp, out));
}

static PlumValue buf_value(Buf *b) {
    PlumValue v = plum_str_value(b->items != NULL ? b->items : "", b->len);
    plum_array_free(b);
    return v;
}

/* Too long for a str? Throws and returns false. */
static bool fits(PlumNative *n, const char *who, const Buf *b) {
    if (b->len > PLUM_MAX_STRING) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "text.%s: the result would be longer than %zu bytes, the most a "
                                 "str can hold",
                                 who, PLUM_MAX_STRING);
    }
    return true;
}

/* The columns of s[0..len). */
static int64_t columns(const char *s, size_t len) {
    int64_t w = 0;
    for (size_t i = 0; i < len;) {
        uint32_t cp;
        i += plum_unicode_decode(s + i, len - i, &cp);
        w += cp == PLUM_UNICODE_BAD ? 1 : plum_unicode_width(cp);
    }
    return w;
}

static bool t_width(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    *result = plum_int(columns(s->chars, s->len));
    return true;
}

/* ------------------------------------------------------------------ */
/* Lines                                                               */
/* ------------------------------------------------------------------ */

/* The line at s[*at..): its start and length without the end of line,
 * and *at moved past the end of line. False at the end of s. */
static bool next_line(const char *s, size_t len, size_t *at, size_t *start, size_t *line_len,
                      size_t *eol_len) {
    if (*at >= len) {
        return false;
    }
    *start = *at;
    size_t i = *at;
    while (i < len && s[i] != '\n') {
        i++;
    }
    size_t end = i > *start && s[i - 1] == '\r' && i < len ? i - 1 : i;
    *line_len = end - *start;
    *eol_len = (i < len ? i + 1 : i) - end;
    *at = i < len ? i + 1 : i;
    return true;
}

static bool is_blank(const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (s[i] != ' ' && s[i] != '\t') {
            return false;
        }
    }
    return true;
}

/* indent(text, prefix): prefix before every line that isn't blank. */
static bool t_indent(ARGS) {
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    const PlumString *prefix = plum_as_string(args[1]);
    Buf b = {0};
    size_t at = 0, start, len, eol;
    while (next_line(s->chars, s->len, &at, &start, &len, &eol)) {
        if (!is_blank(s->chars + start, len)) {
            put(&b, prefix->chars, prefix->len);
            if (b.len > PLUM_MAX_STRING) {
                break;
            }
        }
        put(&b, s->chars + start, len + eol);
    }
    if (!fits(n, "indent", &b)) {
        plum_array_free(&b);
        return false;
    }
    *result = buf_value(&b);
    return true;
}

/* dedent(text): the spaces and tabs every non-blank line starts with,
 * taken off; blank lines become empty. */
static bool t_dedent(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    const char *common = NULL; /* the shared margin: a run of spaces and tabs */
    size_t common_len = 0;
    size_t at = 0, start, len, eol;
    while (next_line(s->chars, s->len, &at, &start, &len, &eol)) {
        const char *line = s->chars + start;
        if (is_blank(line, len)) {
            continue;
        }
        size_t margin = 0;
        while (margin < len && (line[margin] == ' ' || line[margin] == '\t')) {
            margin++;
        }
        if (common == NULL) {
            common = line;
            common_len = margin;
        } else {
            size_t k = 0;
            while (k < common_len && k < margin && common[k] == line[k]) {
                k++;
            }
            common_len = k;
        }
    }
    Buf b = {0};
    at = 0;
    while (next_line(s->chars, s->len, &at, &start, &len, &eol)) {
        const char *line = s->chars + start;
        if (is_blank(line, len)) {
            put(&b, line + len, eol);
        } else {
            put(&b, line + common_len, len - common_len + eol);
        }
    }
    *result = buf_value(&b);
    return true;
}

/* ------------------------------------------------------------------ */
/* Wrapping and cutting                                                */
/* ------------------------------------------------------------------ */

static bool is_space_at(const char *s, size_t len, size_t i, size_t *clen) {
    uint32_t cp;
    *clen = plum_unicode_decode(s + i, len - i, &cp);
    return cp != PLUM_UNICODE_BAD && plum_unicode_is_space(cp);
}

/* The columns of the character at s[i] and its length in bytes. */
static int char_columns(const char *s, size_t len, size_t i, size_t *clen) {
    uint32_t cp;
    *clen = plum_unicode_decode(s + i, len - i, &cp);
    return cp == PLUM_UNICODE_BAD ? 1 : plum_unicode_width(cp);
}

typedef struct Wrapper {
    PlumList *out;
    Buf line;
    int64_t used; /* the columns of line */
    int64_t width;
} Wrapper;

static void flush(Wrapper *w) {
    plum_list_push(w->out, plum_str_value(w->line.items != NULL ? w->line.items : "", w->line.len));
    w->line.len = 0;
    w->used = 0;
}

/* Add one word (no spaces) to the lines, breaking it if it is wider than
 * a whole line. */
static void add_word(Wrapper *w, const char *word, size_t len) {
    int64_t cols = columns(word, len);
    if (w->used > 0 && w->used + 1 + cols <= w->width) {
        put(&w->line, " ", 1);
        put(&w->line, word, len);
        w->used += 1 + cols;
        return;
    }
    if (w->used > 0) {
        flush(w);
    }
    if (cols <= w->width) {
        put(&w->line, word, len);
        w->used = cols;
        return;
    }
    for (size_t i = 0; i < len;) { /* too wide for any line: break it */
        size_t clen;
        int c = char_columns(word, len, i, &clen);
        if (w->used > 0 && w->used + c > w->width) {
            flush(w);
        }
        put(&w->line, word + i, clen);
        w->used += c;
        i += clen;
    }
}

/* wrap(text, width): lines of at most width columns, broken at spaces. */
static bool t_wrap(ARGS) {
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    int64_t width = plum_as_int(args[1]);
    if (width < 1) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "text.wrap: the width is %lld; it must be at least 1",
                                 (long long)width);
    }
    Wrapper w = {plum_list_new(0), {0}, 0, width};
    size_t at = 0, start, len, eol;
    while (next_line(s->chars, s->len, &at, &start, &len, &eol)) {
        const char *line = s->chars + start;
        bool any = false;
        for (size_t i = 0; i < len;) {
            size_t clen;
            if (is_space_at(line, len, i, &clen)) {
                i += clen;
                continue;
            }
            size_t word = i;
            while (i < len && !is_space_at(line, len, i, &clen)) {
                i += clen;
            }
            add_word(&w, line + word, i - word);
            any = true;
        }
        if (!any || w.line.len > 0) {
            flush(&w); /* the last line of the paragraph, or a blank line, empty */
        }
    }
    plum_array_free(&w.line);
    *result = plum_obj(&w.out->obj);
    return true;
}

/* truncate(text, width, ellipsis): at most width columns, ending with the
 * ellipsis if anything was cut. */
static bool t_truncate(ARGS) {
    const PlumString *s = plum_as_string(args[0]);
    int64_t width = plum_as_int(args[1]);
    const char *ell = DEFAULT_ELLIPSIS;
    size_t ell_len = strlen(DEFAULT_ELLIPSIS);
    if (argc > 2 && !plum_is_none(args[2])) {
        ell = plum_as_string(args[2])->chars;
        ell_len = plum_as_string(args[2])->len;
    }
    if (width < 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "text.truncate: the width is %lld; it can't be negative",
                                 (long long)width);
    }
    if (columns(s->chars, s->len) <= width) {
        *result = plum_retain(args[0]);
        return true;
    }
    int64_t ell_cols = columns(ell, ell_len);
    if (ell_cols > width) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "text.truncate: the ellipsis takes %lld columns, more than the "
                                 "width, %lld",
                                 (long long)ell_cols, (long long)width);
    }
    int64_t room = width - ell_cols, used = 0;
    size_t i = 0;
    while (i < s->len) {
        size_t clen;
        int c = char_columns(s->chars, s->len, i, &clen);
        if (used + c > room) {
            break;
        }
        used += c;
        i += clen;
    }
    /* combining marks after the last character kept belong with it */
    while (i < s->len) {
        size_t clen;
        if (char_columns(s->chars, s->len, i, &clen) != 0) {
            break;
        }
        i += clen;
    }
    Buf b = {0};
    put(&b, s->chars, i);
    put(&b, ell, ell_len);
    *result = buf_value(&b);
    return true;
}

/* ------------------------------------------------------------------ */
/* Case                                                                */
/* ------------------------------------------------------------------ */

typedef enum Style { SNAKE, KEBAB, CAMEL, PASCAL, TITLE } Style;

static bool is_word_char(uint32_t c) {
    return c != PLUM_UNICODE_BAD && (plum_unicode_is_letter(c) || plum_unicode_is_digit(c));
}

/*
 * The words of an identifier or phrase: runs of letters and digits,
 * split where a lowercase letter or digit meets an uppercase one
 * ("parseHTTPRequest" is parse, HTTP, Request), and written in `style`.
 */
static bool recase(PlumNative *n, const char *who, const PlumValue *args, Style style,
                   PlumValue *result) {
    const PlumString *s = plum_as_string(args[0]);
    const char *t = s->chars;
    size_t len = s->len;
    Buf b = {0};
    size_t words = 0;
    size_t i = 0;
    while (i < len) {
        uint32_t c;
        size_t clen = plum_unicode_decode(t + i, len - i, &c);
        if (!is_word_char(c)) {
            i += clen;
            continue;
        }
        /* one word: from i to its end */
        if (words > 0) {
            if (style == SNAKE) {
                put(&b, "_", 1);
            } else if (style == KEBAB) {
                put(&b, "-", 1);
            } else if (style == TITLE) {
                put(&b, " ", 1);
            }
        }
        size_t k = 0; /* the characters of the word so far */
        uint32_t prev = 0;
        while (i < len) {
            clen = plum_unicode_decode(t + i, len - i, &c);
            if (!is_word_char(c)) {
                break;
            }
            if (k > 0) {
                bool upper = plum_unicode_is_upper(c);
                bool prev_upper = plum_unicode_is_upper(prev);
                if (upper && !prev_upper &&
                    (plum_unicode_is_lower(prev) || plum_unicode_is_digit(prev))) {
                    break; /* fooBar, v2Beta */
                }
                if (upper && prev_upper && i + clen < len) { /* HTTPRequest: HTTP | Request */
                    uint32_t next;
                    plum_unicode_decode(t + i + clen, len - i - clen, &next);
                    if (next != PLUM_UNICODE_BAD && plum_unicode_is_lower(next)) {
                        break;
                    }
                }
            }
            bool first = k == 0;
            bool up = first && (style == PASCAL || style == TITLE || (style == CAMEL && words > 0));
            put_cp(&b, up ? plum_unicode_upper(c) : plum_unicode_lower(c));
            prev = c;
            k++;
            i += clen;
        }
        words++;
    }
    if (!fits(n, who, &b)) {
        plum_array_free(&b);
        return false;
    }
    *result = buf_value(&b);
    return true;
}

static bool t_snake_case(ARGS) {
    (void)argc;
    return recase(n, "snake_case", args, SNAKE, result);
}

static bool t_kebab_case(ARGS) {
    (void)argc;
    return recase(n, "kebab_case", args, KEBAB, result);
}

static bool t_camel_case(ARGS) {
    (void)argc;
    return recase(n, "camel_case", args, CAMEL, result);
}

static bool t_pascal_case(ARGS) {
    (void)argc;
    return recase(n, "pascal_case", args, PASCAL, result);
}

static bool t_title_case(ARGS) {
    (void)argc;
    return recase(n, "title_case", args, TITLE, result);
}

static const PlumNativeFunction functions[] = {
    {"wrap", "(text: str, width: int) -> list[str]", t_wrap,
     "the text as lines of at most width columns, broken at spaces"},
    {"indent", "(text: str, prefix: str) -> str", t_indent,
     "prefix put before every line that isn't blank"},
    {"dedent", "(text: str) -> str", t_dedent,
     "the spaces and tabs that every non-blank line starts with, taken off"},
    {"truncate", "(text: str, width: int, ellipsis: str = \"" DEFAULT_ELLIPSIS "\") -> str",
     t_truncate, "the text cut to at most width columns, ending with the ellipsis if it was cut"},
    {"width", "(text: str) -> int", t_width,
     "the columns the text takes in a terminal: 2 for wide characters, 0 for combining marks"},
    {"snake_case", "(text: str) -> str", t_snake_case,
     "\"parseHTTPRequest\" gives \"parse_http_request\""},
    {"kebab_case", "(text: str) -> str", t_kebab_case,
     "\"parseHTTPRequest\" gives \"parse-http-request\""},
    {"camel_case", "(text: str) -> str", t_camel_case,
     "\"parse_http_request\" gives \"parseHttpRequest\""},
    {"pascal_case", "(text: str) -> str", t_pascal_case,
     "\"parse_http_request\" gives \"ParseHttpRequest\""},
    {"title_case", "(text: str) -> str", t_title_case,
     "\"parse_http_request\" gives \"Parse Http Request\""},
};

const PlumNativeModule plum_module_text = {
    "text",    "formatting text: wrap, indent, truncate, change case",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
