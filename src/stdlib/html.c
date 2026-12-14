/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The html module: text made safe to put in HTML, and character
 * references read back.
 *
 * escape replaces the five characters that mean something in HTML.
 * unescape follows the HTML Living Standard's rules for character
 * references in text (13.2.5.72 to 13.2.5.80): the longest named
 * reference that matches (a few old ones work without their ';'), decimal
 * and hex numbers with or without ';', 0, surrogates and numbers past
 * U+10FFFF as U+FFFD, and 0x80 to 0x9F as the Windows-1252 characters
 * they meant. Anything else after an '&' is left as it is.
 */
#include "stdlib/html_entities.h"
#include "stdlib/native.h"

#include "util/array.h"

#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

typedef PLUM_ARRAY(char) Buf;

static void put(Buf *b, const char *s, size_t len) {
    if (len == 0) {
        return;
    }
    plum_array_reserve(b, len);
    memcpy(b->items + b->len, s, len);
    b->len += len;
}

static void put_code(Buf *b, uint32_t c) {
    char out[4];
    size_t len;
    if (c < 0x80) {
        out[0] = (char)c;
        len = 1;
    } else if (c < 0x800) {
        out[0] = (char)(0xC0 | (c >> 6));
        out[1] = (char)(0x80 | (c & 0x3F));
        len = 2;
    } else if (c < 0x10000) {
        out[0] = (char)(0xE0 | (c >> 12));
        out[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        len = 3;
    } else {
        out[0] = (char)(0xF0 | (c >> 18));
        out[1] = (char)(0x80 | ((c >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[3] = (char)(0x80 | (c & 0x3F));
        len = 4;
    }
    put(b, out, len);
}

static bool too_long(PlumNative *n, const char *fn) {
    return plum_native_throw(n, PLUM_ERROR_VALUE,
                             "%s: the text would be longer than %zu bytes, the most a str can "
                             "hold",
                             fn, PLUM_MAX_STRING);
}

/* escape(text, quote = good): & < > and, with quote, " and ' as references. */
static bool h_escape(ARGS) {
    const PlumString *s = plum_as_string(args[0]);
    bool quote = argc < 2 || plum_is_none(args[1]) || plum_as_bool(args[1]);
    Buf b = {0};
    size_t from = 0;
    for (size_t i = 0; i < s->len; i++) {
        const char *with = NULL;
        switch (s->chars[i]) {
        case '&':
            with = "&amp;";
            break;
        case '<':
            with = "&lt;";
            break;
        case '>':
            with = "&gt;";
            break;
        case '"':
            with = quote ? "&quot;" : NULL;
            break;
        case '\'':
            with = quote ? "&#x27;" : NULL;
            break;
        default:
            break;
        }
        if (with != NULL) {
            put(&b, s->chars + from, i - from);
            put(&b, with, strlen(with));
            from = i + 1;
        }
    }
    if (from == 0) {
        plum_array_free(&b);
        *result = plum_retain(args[0]); /* nothing to replace */
        return true;
    }
    put(&b, s->chars + from, s->len - from);
    if (b.len > PLUM_MAX_STRING) {
        plum_array_free(&b);
        return too_long(n, "html.escape");
    }
    *result = plum_str_value(b.items, b.len);
    plum_array_free(&b);
    return true;
}

/* The entry for the name s[0..len), or NULL. */
static const PlumHtmlEntity *find_entity(const char *s, size_t len) {
    size_t lo = 0, hi = plum_html_entity_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const char *name = plum_html_entities[mid].name;
        int c = strncmp(name, s, len);
        if (c == 0 && name[len] != '\0') {
            c = 1; /* the name is longer: it sorts after */
        }
        if (c == 0) {
            return &plum_html_entities[mid];
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

static bool is_alnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static int digit_value(char c, bool hex) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (hex && c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (hex && c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* What 0x80 to 0x9F stand for: the Windows-1252 characters (13.2.5.80). */
static const uint16_t windows_1252[32] = {
    0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0x8D,   0x017D, 0x8F,   0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178,
};

/*
 * The reference at s[i] (just after an '&'): its text into b, and the
 * index after it. Returns i when there is no reference there.
 */
static size_t reference(Buf *b, const char *s, size_t len, size_t i) {
    if (i < len && s[i] == '#') {
        size_t at = i + 1;
        bool hex = at < len && (s[at] == 'x' || s[at] == 'X');
        at += hex ? 1 : 0;
        size_t start = at;
        uint32_t code = 0;
        int d;
        while (at < len && (d = digit_value(s[at], hex)) >= 0) {
            if (code <= 0x10FFFF) {
                code = code * (hex ? 16 : 10) + (uint32_t)d; /* stays past 0x10FFFF once there */
            }
            at++;
        }
        if (at == start) {
            return i; /* "&#" or "&#x" without digits */
        }
        if (at < len && s[at] == ';') {
            at++;
        }
        if (code == 0 || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
            code = 0xFFFD;
        } else if (code >= 0x80 && code <= 0x9F) {
            code = windows_1252[code - 0x80];
        }
        put_code(b, code);
        return at;
    }
    /* the longest name that matches: letters and digits, then maybe ';' */
    size_t run = 0;
    while (i + run < len && run < 32 && is_alnum(s[i + run])) {
        run++;
    }
    if (run > 0 && i + run < len && s[i + run] == ';') {
        const PlumHtmlEntity *e = find_entity(s + i, run + 1);
        if (e != NULL) {
            put_code(b, e->code);
            if (e->second != 0) {
                put_code(b, e->second);
            }
            return i + run + 1;
        }
    }
    for (size_t k = run; k > 0; k--) { /* the old names that need no ';' */
        const PlumHtmlEntity *e = find_entity(s + i, k);
        if (e != NULL) {
            put_code(b, e->code);
            return i + k;
        }
    }
    return i;
}

/* unescape(text): character references back to the characters. */
static bool h_unescape(ARGS) {
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    const char *amp = memchr(s->chars, '&', s->len);
    if (amp == NULL) {
        *result = plum_retain(args[0]);
        return true;
    }
    Buf b = {0};
    size_t from = 0;
    for (size_t i = (size_t)(amp - s->chars); i < s->len; i++) {
        if (s->chars[i] != '&') {
            continue;
        }
        put(&b, s->chars + from, i - from);
        from = reference(&b, s->chars, s->len, i + 1);
        if (from == i + 1) {
            from = i; /* not a reference: the '&' stays */
        } else {
            i = from - 1;
        }
    }
    put(&b, s->chars + from, s->len - from);
    if (b.len > PLUM_MAX_STRING) { /* "&nGt;" is 5 bytes, its characters 6 */
        plum_array_free(&b);
        return too_long(n, "html.unescape");
    }
    *result = plum_str_value(b.items != NULL ? b.items : "", b.len);
    plum_array_free(&b);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"escape", "(text: str, quote: bool = good) -> str", h_escape,
     "& < > and the quotes \" ' as character references (the quotes unless quote is bad): safe "
     "in HTML text and quoted attributes"},
    {"unescape", "(text: str) -> str", h_unescape,
     "every named, decimal and hex character reference as its character, by the HTML "
     "standard's rules"},
};

const PlumNativeModule plum_module_html = {
    "html",    "escape text for HTML, and unescape character references",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
