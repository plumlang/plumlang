/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The diff module: what changed between two texts, line by line.
 *
 * The differences are found with Myers' O(ND) algorithm in linear space
 * ("An O(ND) Difference Algorithm and Its Variations", 1986): the middle
 * snake splits the problem in two until a side is empty, marking each line
 * that only one text has. The result is a shortest edit script: as few
 * lines removed and added as there can be.
 *
 * Lines are compared with their line break, so "x" at the end of a text
 * and "x\n" differ (a unified diff says "\ No newline at end of file").
 * They are numbered first (equal lines, equal numbers, through a hash
 * table keyed with random bits, so input can't choose colliding lines).
 * ratio compares characters the same way.
 */
#include "stdlib/native.h"

#include "util/alloc.h"
#include "util/array.h"
#include "util/random.h"

#include <stdio.h>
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

static void puts_(Buf *b, const char *s) {
    put(b, s, strlen(s));
}

/* ---- Myers' algorithm ------------------------------------------------ */

/* Two sequences of numbers, and which items of each are changed (only in
 * that sequence). */
typedef struct Seqs {
    const uint32_t *a, *b;
    bool *a_changed, *b_changed;
} Seqs;

static void compare(Seqs *s, ptrdiff_t a0, ptrdiff_t a1, ptrdiff_t b0, ptrdiff_t b1);

/*
 * The middle snake of a[a0..a1) and b[b0..b1) (both non-empty, with no
 * common first or last item): search from both ends along diagonals until
 * the paths meet, then compare the two halves on either side of the
 * meeting point. If they never meet, nothing is shared.
 */
static void bisect(Seqs *s, ptrdiff_t a0, ptrdiff_t a1, ptrdiff_t b0, ptrdiff_t b1) {
    const uint32_t *a = s->a + a0, *b = s->b + b0;
    ptrdiff_t n = a1 - a0, m = b1 - b0;
    ptrdiff_t max_d = (n + m + 1) / 2;
    ptrdiff_t off = max_d, len = 2 * max_d + 2;
    ptrdiff_t *v1 = plum_alloc(plum_mul_size((size_t)len, sizeof *v1));
    ptrdiff_t *v2 = plum_alloc(plum_mul_size((size_t)len, sizeof *v2));
    for (ptrdiff_t i = 0; i < len; i++) {
        v1[i] = v2[i] = -1;
    }
    v1[off + 1] = 0;
    v2[off + 1] = 0;
    ptrdiff_t delta = n - m;
    bool front = delta % 2 != 0; /* the forward path finds the overlap */
    ptrdiff_t k1start = 0, k1end = 0, k2start = 0, k2end = 0;
    for (ptrdiff_t d = 0; d < max_d; d++) {
        for (ptrdiff_t k1 = -d + k1start; k1 <= d - k1end; k1 += 2) {
            ptrdiff_t k1o = off + k1;
            ptrdiff_t x1 =
                k1 == -d || (k1 != d && v1[k1o - 1] < v1[k1o + 1]) ? v1[k1o + 1] : v1[k1o - 1] + 1;
            ptrdiff_t y1 = x1 - k1;
            while (x1 < n && y1 < m && a[x1] == b[y1]) {
                x1++;
                y1++;
            }
            v1[k1o] = x1;
            if (x1 > n) {
                k1end += 2; /* off the right of the grid */
            } else if (y1 > m) {
                k1start += 2; /* off the bottom */
            } else if (front) {
                ptrdiff_t k2o = off + delta - k1;
                if (k2o >= 0 && k2o < len && v2[k2o] != -1 && x1 >= n - v2[k2o]) {
                    plum_free(v1);
                    plum_free(v2);
                    compare(s, a0, a0 + x1, b0, b0 + y1);
                    compare(s, a0 + x1, a1, b0 + y1, b1);
                    return;
                }
            }
        }
        for (ptrdiff_t k2 = -d + k2start; k2 <= d - k2end; k2 += 2) {
            ptrdiff_t k2o = off + k2;
            ptrdiff_t x2 =
                k2 == -d || (k2 != d && v2[k2o - 1] < v2[k2o + 1]) ? v2[k2o + 1] : v2[k2o - 1] + 1;
            ptrdiff_t y2 = x2 - k2;
            while (x2 < n && y2 < m && a[n - x2 - 1] == b[m - y2 - 1]) {
                x2++;
                y2++;
            }
            v2[k2o] = x2;
            if (x2 > n) {
                k2end += 2;
            } else if (y2 > m) {
                k2start += 2;
            } else if (!front) {
                ptrdiff_t k1o = off + delta - k2;
                if (k1o >= 0 && k1o < len && v1[k1o] != -1) {
                    ptrdiff_t x1 = v1[k1o];
                    ptrdiff_t y1 = off + x1 - k1o;
                    if (x1 >= n - x2) {
                        plum_free(v1);
                        plum_free(v2);
                        compare(s, a0, a0 + x1, b0, b0 + y1);
                        compare(s, a0 + x1, a1, b0 + y1, b1);
                        return;
                    }
                }
            }
        }
    }
    plum_free(v1);
    plum_free(v2);
    for (ptrdiff_t i = a0; i < a1; i++) {
        s->a_changed[i] = true;
    }
    for (ptrdiff_t i = b0; i < b1; i++) {
        s->b_changed[i] = true;
    }
}

/* Mark what differs between a[a0..a1) and b[b0..b1). */
static void compare(Seqs *s, ptrdiff_t a0, ptrdiff_t a1, ptrdiff_t b0, ptrdiff_t b1) {
    while (a0 < a1 && b0 < b1 && s->a[a0] == s->b[b0]) {
        a0++;
        b0++;
    }
    while (a1 > a0 && b1 > b0 && s->a[a1 - 1] == s->b[b1 - 1]) {
        a1--;
        b1--;
    }
    if (a0 == a1) {
        for (ptrdiff_t i = b0; i < b1; i++) {
            s->b_changed[i] = true;
        }
    } else if (b0 == b1) {
        for (ptrdiff_t i = a0; i < a1; i++) {
            s->a_changed[i] = true;
        }
    } else {
        bisect(s, a0, a1, b0, b1);
    }
}

/* ---- Lines ----------------------------------------------------------- */

typedef struct Line {
    const char *start;
    size_t len; /* with its '\n', if it has one */
} Line;

typedef PLUM_ARRAY(Line) Lines;

static void split_lines(const PlumString *text, Lines *out) {
    size_t start = 0;
    for (size_t i = 0; i < text->len; i++) {
        if (text->chars[i] == '\n') {
            plum_array_push(out, ((Line){text->chars + start, i + 1 - start}));
            start = i + 1;
        }
    }
    if (start < text->len) {
        plum_array_push(out, ((Line){text->chars + start, text->len - start}));
    }
}

/* Number the lines of both texts: equal lines get equal numbers. */
typedef struct Slot {
    const Line *line; /* NULL: empty */
    uint32_t id;
} Slot;

static void number_lines(const Lines *a, const Lines *b, uint32_t *a_ids, uint32_t *b_ids) {
    size_t total = a->len + b->len, cap = 16;
    while (cap < total * 2) {
        cap *= 2;
    }
    Slot *slots = plum_alloc_zeroed(cap, sizeof *slots);
    uint64_t key[2];
    plum_random_key(key);
    uint32_t next = 0;
    for (size_t i = 0; i < total; i++) {
        const Line *line = i < a->len ? &a->items[i] : &b->items[i - a->len];
        size_t at = (size_t)plum_siphash(key, line->start, line->len) & (cap - 1);
        while (slots[at].line != NULL &&
               (slots[at].line->len != line->len ||
                memcmp(slots[at].line->start, line->start, line->len) != 0)) {
            at = (at + 1) & (cap - 1);
        }
        if (slots[at].line == NULL) {
            slots[at].line = line;
            slots[at].id = next++;
        }
        if (i < a->len) {
            a_ids[i] = slots[at].id;
        } else {
            b_ids[i - a->len] = slots[at].id;
        }
    }
    plum_free(slots);
}

/* The diff of two texts by lines: their lines, and which changed. */
typedef struct LineDiff {
    Lines a, b;
    bool *a_changed, *b_changed;
} LineDiff;

static void line_diff(const PlumString *a, const PlumString *b, LineDiff *d) {
    memset(d, 0, sizeof *d);
    split_lines(a, &d->a);
    split_lines(b, &d->b);
    uint32_t *a_ids = plum_alloc(plum_mul_size(d->a.len + 1, sizeof *a_ids));
    uint32_t *b_ids = plum_alloc(plum_mul_size(d->b.len + 1, sizeof *b_ids));
    d->a_changed = plum_alloc_zeroed(d->a.len + 1, sizeof *d->a_changed);
    d->b_changed = plum_alloc_zeroed(d->b.len + 1, sizeof *d->b_changed);
    number_lines(&d->a, &d->b, a_ids, b_ids);
    Seqs s = {a_ids, b_ids, d->a_changed, d->b_changed};
    compare(&s, 0, (ptrdiff_t)d->a.len, 0, (ptrdiff_t)d->b.len);
    plum_free(a_ids);
    plum_free(b_ids);
}

static void line_diff_free(LineDiff *d) {
    plum_array_free(&d->a);
    plum_array_free(&d->b);
    plum_free(d->a_changed);
    plum_free(d->b_changed);
}

/* ---- lines(a, b) ----------------------------------------------------- */

static PlumValue marked(const char *mark, const Line *line) {
    size_t len = line->len;
    if (len > 0 && line->start[len - 1] == '\n') {
        len--;
    }
    PlumString *out = plum_string_alloc(2 + len);
    memcpy(out->chars, mark, 2);
    memcpy(out->chars + 2, line->start, len);
    return plum_obj(&out->obj);
}

/* lines(a, b): every line, marked "  " (in both), "- " (only a) or "+ " (only b). */
static bool d_lines(ARGS) {
    (void)argc;
    LineDiff d;
    line_diff(plum_as_string(args[0]), plum_as_string(args[1]), &d);
    if (d.a.len + d.b.len > PLUM_MAX_LIST) {
        line_diff_free(&d);
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "diff.lines: more than %zu lines, the most a list can hold",
                                 PLUM_MAX_LIST);
    }
    PlumList *out = plum_list_new(d.a.len + d.b.len);
    size_t i = 0, j = 0;
    while (i < d.a.len || j < d.b.len) {
        if (i < d.a.len && d.a_changed[i]) {
            plum_list_push(out, marked("- ", &d.a.items[i++]));
        } else if (j < d.b.len && d.b_changed[j]) {
            plum_list_push(out, marked("+ ", &d.b.items[j++]));
        } else {
            plum_list_push(out, marked("  ", &d.a.items[i]));
            i++;
            j++;
        }
    }
    line_diff_free(&d);
    *result = plum_obj(&out->obj);
    return true;
}

/* ---- unified(a, b, ...) ---------------------------------------------- */

static void put_line(Buf *b, char mark, const Line *line) {
    put(b, &mark, 1);
    put(b, line->start, line->len);
    if (line->len == 0 || line->start[line->len - 1] != '\n') {
        puts_(b, "\n\\ No newline at end of file\n");
    }
}

/* "start,count" as unified diffs write a range: "start" alone for one
 * line, and the line before for none. */
static void put_range(Buf *b, size_t start, size_t count) {
    char text[48];
    if (count == 1) {
        snprintf(text, sizeof text, "%zu", start + 1);
    } else {
        snprintf(text, sizeof text, "%zu,%zu", count == 0 ? start : start + 1, count);
    }
    puts_(b, text);
}

/* unified(a, b, from_name = "a", to_name = "b", context = 3) */
static bool d_unified(ARGS) {
    const char *fn = "diff.unified";
    const PlumString *from = argc > 2 && !plum_is_none(args[2]) ? plum_as_string(args[2]) : NULL;
    const PlumString *to = argc > 3 && !plum_is_none(args[3]) ? plum_as_string(args[3]) : NULL;
    int64_t context = argc > 4 && !plum_is_none(args[4]) ? plum_as_int(args[4]) : 3;
    if (context < 0 || context > 1000000) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: context must be 0 to 1000000 lines, not %lld", fn,
                                 (long long)context);
    }
    const PlumString *names[2] = {from, to};
    for (int k = 0; k < 2; k++) {
        if (names[k] != NULL && memchr(names[k]->chars, '\n', names[k]->len) != NULL) {
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "%s: %s holds a line break; a file name in a diff must "
                                     "fit on its line",
                                     fn, k == 0 ? "from_name" : "to_name");
        }
    }
    LineDiff d;
    line_diff(plum_as_string(args[0]), plum_as_string(args[1]), &d);
    /* Walk both texts together: i in a, j in b. A hunk takes the changes
     * that lie at most 2 * context unchanged lines apart. */
    Buf out = {0};
    size_t ctx = (size_t)context;
    size_t i = 0, j = 0;
    while (true) {
        while (i < d.a.len && j < d.b.len && !d.a_changed[i] && !d.b_changed[j]) {
            i++;
            j++;
        }
        if (i >= d.a.len && j >= d.b.len) {
            break;
        }
        /* a change starts at (i, j): find where its hunk ends */
        size_t hi_a = i, hi_b = j;
        while (true) {
            while (hi_a < d.a.len && d.a_changed[hi_a]) {
                hi_a++;
            }
            while (hi_b < d.b.len && d.b_changed[hi_b]) {
                hi_b++;
            }
            size_t same = 0; /* unchanged lines after this change */
            while (hi_a + same < d.a.len && hi_b + same < d.b.len && !d.a_changed[hi_a + same] &&
                   !d.b_changed[hi_b + same]) {
                same++;
            }
            bool more = hi_a + same < d.a.len || hi_b + same < d.b.len;
            if (!more || same > 2 * ctx) {
                break;
            }
            hi_a += same;
            hi_b += same;
        }
        size_t before = i < ctx ? i : ctx;
        size_t start_a = i - before, start_b = j - before;
        size_t after = d.a.len - hi_a < ctx ? d.a.len - hi_a : ctx;
        size_t end_a = hi_a + after, end_b = hi_b + after;
        if (out.len == 0) {
            puts_(&out, "--- ");
            put(&out, from != NULL ? from->chars : "a", from != NULL ? from->len : 1);
            puts_(&out, "\n+++ ");
            put(&out, to != NULL ? to->chars : "b", to != NULL ? to->len : 1);
            puts_(&out, "\n");
        }
        puts_(&out, "@@ -");
        put_range(&out, start_a, end_a - start_a);
        puts_(&out, " +");
        put_range(&out, start_b, end_b - start_b);
        puts_(&out, " @@\n");
        size_t x = start_a, y = start_b;
        while (x < end_a || y < end_b) {
            if (x < end_a && d.a_changed[x]) {
                put_line(&out, '-', &d.a.items[x++]);
            } else if (y < end_b && d.b_changed[y]) {
                put_line(&out, '+', &d.b.items[y++]);
            } else {
                put_line(&out, ' ', &d.a.items[x]);
                x++;
                y++;
            }
        }
        i = end_a;
        j = end_b;
    }
    line_diff_free(&d);
    if (out.len > PLUM_MAX_STRING) {
        plum_array_free(&out);
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the diff would be longer than %zu bytes, the most a str "
                                 "can hold",
                                 fn, PLUM_MAX_STRING);
    }
    *result = plum_str_value(out.items != NULL ? out.items : "", out.len);
    plum_array_free(&out);
    return true;
}

/* ---- ratio(a, b) ----------------------------------------------------- */

/* The characters of the text as numbers: code points, and a byte that
 * isn't part of valid UTF-8 as 0x110000 plus the byte. */
static uint32_t *code_points(const PlumString *s, size_t *count) {
    uint32_t *out = plum_alloc(plum_mul_size(s->len + 1, sizeof *out));
    const unsigned char *p = (const unsigned char *)s->chars;
    size_t i = 0, k = 0;
    while (i < s->len) {
        unsigned char c = p[i];
        size_t need = c < 0x80                ? 0
                      : c >= 0xC2 && c < 0xE0 ? 1
                      : c >= 0xE0 && c < 0xF0 ? 2
                      : c >= 0xF0 && c < 0xF5 ? 3
                                              : 4;
        uint32_t cp = need == 0 ? c : need == 1 ? c & 0x1F : need == 2 ? c & 0x0F : c & 0x07;
        bool ok = need < 4 && i + need < s->len;
        for (size_t t = 1; ok && t <= need; t++) {
            ok = (p[i + t] & 0xC0) == 0x80;
            cp = (cp << 6) | (p[i + t] & 0x3F);
        }
        if (ok && ((need == 2 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) ||
                   (need == 3 && (cp < 0x10000 || cp > 0x10FFFF)))) {
            ok = false; /* overlong, a surrogate or past U+10FFFF */
        }
        if (ok) {
            out[k++] = cp;
            i += need + 1;
        } else {
            out[k++] = 0x110000u + c;
            i++;
        }
    }
    *count = k;
    return out;
}

/* ratio(a, b): 2 * (characters in common) / (characters in both). */
static bool d_ratio(ARGS) {
    (void)n;
    (void)argc;
    size_t na, nb;
    uint32_t *a = code_points(plum_as_string(args[0]), &na);
    uint32_t *b = code_points(plum_as_string(args[1]), &nb);
    if (na + nb == 0) {
        plum_free(a);
        plum_free(b);
        *result = plum_float(1.0);
        return true;
    }
    bool *a_changed = plum_alloc_zeroed(na + 1, sizeof *a_changed);
    bool *b_changed = plum_alloc_zeroed(nb + 1, sizeof *b_changed);
    Seqs s = {a, b, a_changed, b_changed};
    compare(&s, 0, (ptrdiff_t)na, 0, (ptrdiff_t)nb);
    size_t common = 0;
    for (size_t i = 0; i < na; i++) {
        common += a_changed[i] ? 0 : 1;
    }
    plum_free(a);
    plum_free(b);
    plum_free(a_changed);
    plum_free(b_changed);
    *result = plum_float(2.0 * (double)common / (double)(na + nb));
    return true;
}

static const PlumNativeFunction functions[] = {
    {"lines", "(a: str, b: str) -> list[str]", d_lines,
     "every line of a and b in order, marked \"  \" (in both), \"- \" (only in a) or \"+ \" "
     "(only in b)"},
    {"unified",
     "(a: str, b: str, from_name: str = \"a\", to_name: str = \"b\", context: int = 3) -> str",
     d_unified,
     "the changes from a to b as a unified diff, with context lines around each; \"\" if the "
     "texts are the same"},
    {"ratio", "(a: str, b: str) -> float", d_ratio,
     "how alike the texts are, 0.0 to 1.0: twice the characters they share in order, over the "
     "characters in both"},
};

const PlumNativeModule plum_module_diff = {
    "diff",    "line diffs (Myers), unified diffs and a similarity ratio",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
