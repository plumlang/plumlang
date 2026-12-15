/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Writing `plum doc`'s model (cli/doc.h) out: a static HTML site, a
 * Markdown page per module, or one JSON file (docs/doc.md).
 *
 * The HTML has no external assets and no script but the index page's
 * small search, which reads an index inlined in the page; without
 * JavaScript the index lists everything instead. Colours follow the
 * reader's light or dark setting.
 *
 * Doc comments are Markdown. The HTML pages render a small, safe subset
 * of it (md_block): paragraphs, headings, lists, quotes, fenced code, code
 * spans, emphasis, links and autolinks. Every other character is escaped,
 * so no HTML in a comment reaches the page, and a link is kept only for
 * http, https, mailto and relative addresses. A code span that names an
 * item (`Money`, `Money.add`, `money.of`) links to it.
 */
#include "cli/doc.h"

#include "stdlib/platform.h"
#include "util/alloc.h"
#include "util/array.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

typedef PLUM_ARRAY(char) Text;

static void put(Text *t, const char *s, size_t n) {
    plum_array_reserve(t, n + 1);
    memcpy(t->items + t->len, s, n);
    t->len += n;
    t->items[t->len] = '\0';
}

static void puts_(Text *t, const char *s) {
    put(t, s, strlen(s));
}

static void putc_(Text *t, char c) {
    put(t, &c, 1);
}

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static bool is_ident_start(char c) {
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool is_ident(char c) {
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

/* `s` with & < > " ' escaped, for HTML text and attributes. */
static void esc(Text *t, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        switch (s[i]) {
        case '&':
            puts_(t, "&amp;");
            break;
        case '<':
            puts_(t, "&lt;");
            break;
        case '>':
            puts_(t, "&gt;");
            break;
        case '"':
            puts_(t, "&quot;");
            break;
        case '\'':
            puts_(t, "&#39;");
            break;
        default:
            putc_(t, s[i]);
        }
    }
}

static void escs(Text *t, const char *s) {
    esc(t, s, strlen(s));
}

/* A JSON string; `<` as < too, so it can sit inside a <script>. */
static void json_str(Text *t, const char *s) {
    if (s == NULL) {
        puts_(t, "null");
        return;
    }
    putc_(t, '"');
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; p++) {
        char buf[8];
        switch (*p) {
        case '"':
            puts_(t, "\\\"");
            break;
        case '\\':
            puts_(t, "\\\\");
            break;
        case '\n':
            puts_(t, "\\n");
            break;
        case '\t':
            puts_(t, "\\t");
            break;
        case '\r':
            puts_(t, "\\r");
            break;
        case '<':
            puts_(t, "\\u003c");
            break;
        default:
            if (*p < 0x20) {
                snprintf(buf, sizeof buf, "\\u%04x", *p);
                puts_(t, buf);
            } else {
                putc_(t, (char)*p);
            }
        }
    }
    putc_(t, '"');
}

/* ------------------------------------------------------------------ */
/* Finding items by name, for links                                    */
/* ------------------------------------------------------------------ */

typedef struct Site {
    const PlumDocSet *set;
    const PlumDocModule *here; /* the module whose page is being written */
    PlumDocFormat format;
    const PlumDocItem *owner; /* the tree, trait or kind whose docs these are */
    bool on_index;            /* writing the index page: every link names its page */
    Text href;                /* the last link found */
} Site;

/* The page of module `m`: NAME.html (NAME.md); never the index's name. */
static void page_name(Text *t, const PlumDocModule *m, PlumDocFormat format) {
    puts_(t, m->name);
    if (strcmp(m->name, "index") == 0) {
        puts_(t, ".module");
    }
    puts_(t, format == PLUM_DOC_HTML ? ".html" : ".md");
}

static bool is_type(PlumDocKind k) {
    return k == PLUM_DOC_TREE || k == PLUM_DOC_TRAIT || k == PLUM_DOC_KIND;
}

/* The item of `m` whose id is `id` (`n` bytes): top-level or a member. */
static const PlumDocItem *find_id(const PlumDocModule *m, const char *id, size_t n) {
    for (size_t i = 0; i < m->item_count; i++) {
        const PlumDocItem *it = &m->items[i];
        if (strlen(it->id) == n && memcmp(it->id, id, n) == 0) {
            return it;
        }
        for (size_t k = 0; k < it->member_count; k++) {
            const PlumDocItem *mem = &it->members[k];
            if (strlen(mem->id) == n && memcmp(mem->id, id, n) == 0) {
                return mem;
            }
        }
    }
    return NULL;
}

/* The last part of a module's name: what code calls it after `seed`. */
static const char *short_name(const PlumDocModule *m) {
    const char *dot = strrchr(m->name, '.');
    return dot != NULL ? dot + 1 : m->name;
}

static const char *link_to(Site *s, const PlumDocModule *m, const PlumDocItem *it) {
    s->href.len = 0;
    put(&s->href, "", 0);
    if (m != s->here || s->on_index) {
        page_name(&s->href, m, s->format);
    }
    putc_(&s->href, '#');
    puts_(&s->href, it->id);
    return s->href.items;
}

/*
 * The address of what `name` (`n` bytes) names, or NULL: an item of this
 * module (`Money`, `Money.add`), of a module by its name (`money.of`,
 * `palette.Colour`), or a type of another module that no other module has.
 * With `types`, a bare name must be a tree, trait or kind.
 */
static const char *resolve(Site *s, const char *name, size_t n, bool types) {
    if (n >= 2 && name[n - 2] == '(' && name[n - 1] == ')') {
        n -= 2;
    }
    if (n == 0) {
        return NULL;
    }
    bool dotted = memchr(name, '.', n) != NULL;
    const PlumDocItem *it;
    if (!dotted && s->owner != NULL && !types) {
        /* in a tree's docs, `minor` is its field */
        for (size_t i = 0; i < s->owner->member_count; i++) {
            it = &s->owner->members[i];
            if (strlen(it->name) == n && memcmp(it->name, name, n) == 0) {
                return link_to(s, s->here, it);
            }
        }
    }
    it = find_id(s->here, name, n);
    if (it != NULL && (dotted || !types || is_type(it->kind))) {
        return link_to(s, s->here, it);
    }
    if (dotted) {
        for (size_t i = 0; i < s->set->module_count; i++) {
            const PlumDocModule *m = &s->set->modules[i];
            for (int full = 0; full < 2; full++) {
                const char *mn = full ? m->name : short_name(m);
                size_t ml = strlen(mn);
                if (ml < n && name[ml] == '.' && memcmp(name, mn, ml) == 0) {
                    it = find_id(m, name + ml + 1, n - ml - 1);
                    if (it != NULL) {
                        return link_to(s, m, it);
                    }
                }
            }
        }
        return NULL;
    }
    const PlumDocModule *found_in = NULL;
    const PlumDocItem *found = NULL;
    for (size_t i = 0; i < s->set->module_count; i++) {
        const PlumDocModule *m = &s->set->modules[i];
        it = m != s->here ? find_id(m, name, n) : NULL;
        if (it != NULL && is_type(it->kind)) {
            if (found != NULL) {
                return NULL; /* two modules have one: which is meant? */
            }
            found = it;
            found_in = m;
        }
    }
    return found != NULL ? link_to(s, found_in, found) : NULL;
}

/* ------------------------------------------------------------------ */
/* Markdown to HTML                                                    */
/* ------------------------------------------------------------------ */

static void md_inline(Site *s, Text *t, const char *p, size_t n);

/* Where the run of `k` backticks that closes a code span opened before
 * `from` starts, or n. */
static size_t close_ticks(const char *p, size_t n, size_t from, size_t k) {
    for (size_t i = from; i < n; i++) {
        if (p[i] != '`') {
            continue;
        }
        size_t j = i;
        while (j < n && p[j] == '`') {
            j++;
        }
        if (j - i == k) {
            return i;
        }
        i = j - 1;
    }
    return n;
}

/* Where `delim` (1 or 2 '*') closes emphasis opened before `from`: after
 * a character that isn't a space, outside code spans; or n. */
static size_t close_emphasis(const char *p, size_t n, size_t from, size_t k) {
    for (size_t i = from; i < n; i++) {
        if (p[i] == '`') {
            size_t j = i;
            while (j < n && p[j] == '`') {
                j++;
            }
            size_t c = close_ticks(p, n, j, j - i);
            i = c < n ? c + (j - i) - 1 : j - 1;
            continue;
        }
        if (p[i] == '\\') {
            i++;
            continue;
        }
        if (p[i] == '*' && i > from && !is_space(p[i - 1])) {
            size_t j = i;
            while (j < n && p[j] == '*') {
                j++;
            }
            if (j - i == k) {
                return i;
            }
            if (k == 2 && j - i == 3) {
                return i + 1;
            }
            i = j - 1;
        }
    }
    return n;
}

/* Is `url` safe to link to: http(s), mailto, or relative (no scheme)? */
static bool safe_url(const char *u, size_t n) {
    if (n == 0) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)u[i];
        if (c <= ' ' || c == '"' || c == '<' || c == '>' || c == '`' || c == 0x7f) {
            return false;
        }
    }
    const char *schemes[] = {"http://", "https://", "mailto:"};
    for (size_t i = 0; i < sizeof schemes / sizeof schemes[0]; i++) {
        size_t k = strlen(schemes[i]);
        if (n > k && strncmp(u, schemes[i], k) == 0) {
            return true;
        }
    }
    /* relative: no ':' before the first '/', '?' or '#' */
    for (size_t i = 0; i < n; i++) {
        if (u[i] == '/' || u[i] == '?' || u[i] == '#') {
            return true;
        }
        if (u[i] == ':') {
            return false;
        }
    }
    return true;
}

static void a_open(Text *t, const char *href, size_t hn) {
    puts_(t, "<a href=\"");
    esc(t, href, hn);
    puts_(t, "\">");
}

static bool is_punct(char c) {
    return c != '\0' && strchr("!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~", c) != NULL;
}

static void md_inline(Site *s, Text *t, const char *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        char c = p[i];
        if (c == '\\' && i + 1 < n && is_punct(p[i + 1])) {
            esc(t, &p[++i], 1);
        } else if (c == '`') {
            size_t j = i;
            while (j < n && p[j] == '`') {
                j++;
            }
            size_t k = j - i;
            size_t end = close_ticks(p, n, j, k);
            if (end == n) {
                esc(t, p + i, k); /* no closing run: plain backticks */
                i = j - 1;
                continue;
            }
            const char *code = p + j;
            size_t cn = end - j;
            if (cn >= 2 && code[0] == ' ' && code[cn - 1] == ' ') {
                code++, cn -= 2;
            }
            const char *href = resolve(s, code, cn, false);
            if (href != NULL) {
                a_open(t, href, strlen(href));
            }
            puts_(t, "<code>");
            for (size_t m = 0; m < cn; m++) {
                esc(t, code[m] == '\n' ? " " : &code[m], 1);
            }
            puts_(t, "</code>");
            if (href != NULL) {
                puts_(t, "</a>");
            }
            i = end + k - 1;
        } else if (c == '*' && i + 1 < n && !is_space(p[i + 1])) {
            size_t k = p[i + 1] == '*' ? 2 : 1;
            if (k == 2 && (i + 2 >= n || is_space(p[i + 2]))) {
                esc(t, p + i, 2);
                i++;
                continue;
            }
            size_t end = close_emphasis(p, n, i + k, k);
            if (end == n) {
                esc(t, p + i, k);
                i += k - 1;
                continue;
            }
            puts_(t, k == 2 ? "<strong>" : "<em>");
            md_inline(s, t, p + i + k, end - i - k);
            puts_(t, k == 2 ? "</strong>" : "</em>");
            i = end + k - 1;
        } else if (c == '[') {
            /* [text](url) */
            size_t depth = 0, close = n;
            for (size_t j = i; j < n; j++) {
                if (p[j] == '\\') {
                    j++;
                } else if (p[j] == '[') {
                    depth++;
                } else if (p[j] == ']' && --depth == 0) {
                    close = j;
                    break;
                }
            }
            size_t url_end = n;
            if (close + 1 < n && p[close + 1] == '(') {
                /* to the ')' that balances it: (url (with brackets)) */
                size_t parens = 0;
                for (size_t j = close + 2; j < n; j++) {
                    if (p[j] == '(') {
                        parens++;
                    } else if (p[j] == ')' && parens-- == 0) {
                        url_end = j;
                        break;
                    }
                }
            }
            if (url_end == n) {
                esc(t, "[", 1);
                continue;
            }
            const char *url = p + close + 2;
            size_t un = url_end - close - 2;
            bool ok = safe_url(url, un);
            if (ok) {
                a_open(t, url, un);
            }
            md_inline(s, t, p + i + 1, close - i - 1);
            if (ok) {
                puts_(t, "</a>");
            }
            i = url_end;
        } else if (c == '<') {
            /* <https://...> */
            const char *q = memchr(p + i, '>', n - i);
            size_t un = q != NULL ? (size_t)(q - p) - i - 1 : 0;
            if (q != NULL && un > 8 &&
                (strncmp(p + i + 1, "http://", 7) == 0 || strncmp(p + i + 1, "https://", 8) == 0) &&
                safe_url(p + i + 1, un)) {
                a_open(t, p + i + 1, un);
                esc(t, p + i + 1, un);
                puts_(t, "</a>");
                i += un + 1;
            } else {
                esc(t, "<", 1);
            }
        } else {
            esc(t, &c, 1);
        }
    }
}

typedef enum ListKind { LIST_NONE, LIST_UL, LIST_OL } ListKind;

typedef struct Block {
    Site *site;
    Text *out;
    Text para;  /* the paragraph so far */
    Text item;  /* the list item so far */
    Text quote; /* the quote so far */
    ListKind list;
    int shift; /* added to heading levels */
} Block;

static void flush_para(Block *b) {
    if (b->para.len > 0) {
        puts_(b->out, "<p>");
        md_inline(b->site, b->out, b->para.items, b->para.len);
        puts_(b->out, "</p>\n");
        b->para.len = 0;
    }
}

static void flush_item(Block *b) {
    if (b->item.len > 0) {
        puts_(b->out, "<li>");
        md_inline(b->site, b->out, b->item.items, b->item.len);
        puts_(b->out, "</li>\n");
        b->item.len = 0;
    }
}

static void close_list(Block *b) {
    flush_item(b);
    if (b->list != LIST_NONE) {
        puts_(b->out, b->list == LIST_UL ? "</ul>\n" : "</ol>\n");
        b->list = LIST_NONE;
    }
}

static void flush_quote(Block *b) {
    if (b->quote.len > 0) {
        puts_(b->out, "<blockquote><p>");
        md_inline(b->site, b->out, b->quote.items, b->quote.len);
        puts_(b->out, "</p></blockquote>\n");
        b->quote.len = 0;
    }
}

static void flush_all(Block *b) {
    flush_para(b);
    flush_quote(b);
    close_list(b);
}

static void add_line(Text *t, const char *s, size_t n) {
    if (t->len > 0) {
        putc_(t, '\n');
    }
    put(t, s, n);
}

/* A list marker at the start of `s`: its kind and length with the space. */
static ListKind list_marker(const char *s, size_t n, size_t *len) {
    if (n >= 2 && (s[0] == '-' || s[0] == '*' || s[0] == '+') && s[1] == ' ') {
        *len = 2;
        return LIST_UL;
    }
    size_t d = 0;
    while (d < n && d < 9 && s[d] >= '0' && s[d] <= '9') {
        d++;
    }
    if (d > 0 && d + 1 < n && (s[d] == '.' || s[d] == ')') && s[d + 1] == ' ') {
        *len = d + 2;
        return LIST_OL;
    }
    return LIST_NONE;
}

/* The HTML of a doc comment's Markdown, into `out`. */
static void md_block(Site *site, Text *out, const char *md, int shift) {
    if (md == NULL) {
        return;
    }
    Block b = {site, out, {0}, {0}, {0}, LIST_NONE, shift};
    bool fenced = false;
    const char *s = md;
    while (*s != '\0') {
        const char *nl = strchr(s, '\n');
        size_t n = nl != NULL ? (size_t)(nl - s) : strlen(s);
        const char *next = nl != NULL ? nl + 1 : s + n;
        size_t indent = 0;
        while (indent < n && s[indent] == ' ') {
            indent++;
        }
        const char *l = s + indent;
        size_t ln = n - indent;
        if (fenced) {
            if (indent < 4 && ln >= 3 && memcmp(l, "```", 3) == 0) {
                size_t k = 3;
                while (k < ln && (l[k] == '`' || is_space(l[k]))) {
                    k++;
                }
                if (k == ln) {
                    puts_(out, "</code></pre>\n");
                    fenced = false;
                    s = next;
                    continue;
                }
            }
            esc(out, s, n);
            putc_(out, '\n');
            s = next;
            continue;
        }
        size_t marker = 0;
        ListKind lk = LIST_NONE;
        if (ln == 0) {
            flush_all(&b);
        } else if (indent < 4 && ln >= 3 && memcmp(l, "```", 3) == 0) {
            flush_all(&b);
            size_t k = 3;
            while (k < ln && l[k] == '`') {
                k++;
            }
            while (k < ln && l[k] == ' ') {
                k++;
            }
            size_t w = k;
            while (w < ln && !is_space(l[w]) && l[w] != ',') {
                w++;
            }
            puts_(out, "<pre><code");
            if (w > k) {
                puts_(out, " class=\"language-");
                esc(out, l + k, w - k);
                puts_(out, "\"");
            }
            puts_(out, ">");
            fenced = true;
        } else if (indent < 4 && l[0] == '#') {
            size_t level = 0;
            while (level < ln && l[level] == '#') {
                level++;
            }
            if (level <= 6 && (level == ln || l[level] == ' ')) {
                flush_all(&b);
                size_t h = level + (size_t)b.shift;
                char tag[8];
                snprintf(tag, sizeof tag, "h%zu", h > 6 ? (size_t)6 : h);
                const char *text = l + level;
                size_t tn = ln - level;
                while (tn > 0 && *text == ' ') {
                    text++, tn--;
                }
                while (tn > 0 && (text[tn - 1] == '#' || text[tn - 1] == ' ')) {
                    tn--;
                }
                puts_(out, "<");
                puts_(out, tag);
                puts_(out, ">");
                md_inline(site, out, text, tn);
                puts_(out, "</");
                puts_(out, tag);
                puts_(out, ">\n");
            } else {
                flush_quote(&b);
                add_line(b.list != LIST_NONE ? &b.item : &b.para, l, ln);
            }
        } else if (indent < 4 && l[0] == '>') {
            flush_para(&b);
            close_list(&b);
            size_t k = ln > 1 && l[1] == ' ' ? 2 : 1;
            add_line(&b.quote, l + k, ln - k);
        } else if (indent < 4 && (lk = list_marker(l, ln, &marker)) != LIST_NONE &&
                   (b.list != LIST_NONE || b.para.len == 0 || lk == LIST_UL)) {
            flush_para(&b);
            flush_quote(&b);
            if (b.list != lk) {
                close_list(&b);
                puts_(out, lk == LIST_UL ? "<ul>\n" : "<ol>\n");
                b.list = lk;
            }
            flush_item(&b);
            add_line(&b.item, l + marker, ln - marker);
        } else if (b.list != LIST_NONE) {
            add_line(&b.item, l, ln); /* the item goes on */
        } else if (b.quote.len > 0) {
            add_line(&b.quote, l, ln);
        } else {
            add_line(&b.para, l, ln);
        }
        s = next;
    }
    if (fenced) {
        puts_(out, "</code></pre>\n"); /* never closed (W0202) */
    }
    flush_all(&b);
    plum_array_free(&b.para);
    plum_array_free(&b.item);
    plum_array_free(&b.quote);
}

/* The first sentence of a doc comment, as Markdown on one line: up to
 * the first ". " or the end of its first paragraph. */
static void summary(Text *t, const char *doc) {
    if (doc == NULL) {
        return;
    }
    const char *s = doc;
    size_t start = t->len;
    while (*s != '\0') {
        const char *nl = strchr(s, '\n');
        size_t n = nl != NULL ? (size_t)(nl - s) : strlen(s);
        size_t k = 0;
        while (k < n && is_space(s[k])) {
            k++;
        }
        if (k == n || (n - k >= 3 && memcmp(s + k, "```", 3) == 0) || s[k] == '#') {
            if (t->len > start) {
                break;
            }
            if (k < n) {
                break; /* a doc that starts with code or a heading: no summary */
            }
        } else {
            if (t->len > start) {
                putc_(t, ' ');
            }
            put(t, s + k, n - k);
        }
        s = nl != NULL ? nl + 1 : s + n;
    }
    /* up to the first full stop that ends a sentence, outside code */
    bool code = false;
    for (size_t i = start; i < t->len; i++) {
        if (t->items[i] == '`') {
            code = !code;
        } else if (!code && t->items[i] == '.' && (i + 1 == t->len || t->items[i + 1] == ' ')) {
            t->len = i + 1;
            t->items[t->len] = '\0';
            break;
        }
    }
}

/* ------------------------------------------------------------------ */
/* HTML                                                                */
/* ------------------------------------------------------------------ */

static const char *STYLE =
    ":root{color-scheme:light dark;--bg:#fff;--fg:#1f2328;--muted:#59636e;--line:#d1d9e0;"
    "--code:#f6f8fa;--link:#6b3fa0;--kw:#8250df}\n"
    "@media (prefers-color-scheme:dark){:root{--bg:#0d1117;--fg:#e6edf3;--muted:#9198a1;"
    "--line:#3d444d;--code:#161b22;--link:#c4a7f5;--kw:#d2a8ff}}\n"
    "*{box-sizing:border-box}\n"
    "body{margin:0;background:var(--bg);color:var(--fg);"
    "font:16px/1.55 system-ui,-apple-system,\"Segoe UI\",Roboto,sans-serif}\n"
    "a{color:var(--link)}\n"
    ".layout{display:flex;max-width:76rem;margin:0 auto}\n"
    "nav{flex:0 0 16rem;padding:1.25rem 1rem;border-right:1px solid var(--line);"
    "font-size:.9rem;position:sticky;top:0;align-self:flex-start;max-height:100vh;overflow:auto}\n"
    "nav ul{list-style:none;padding-left:0;margin:.25rem 0 1rem}\n"
    "nav li{margin:.1rem 0;overflow-wrap:anywhere}\n"
    "main{flex:1;min-width:0;padding:1.25rem 2rem 4rem}\n"
    "code,pre,.sig{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}\n"
    "code{font-size:.9em}\n"
    ":not(pre)>code{background:var(--code);padding:.1em .3em;border-radius:4px}\n"
    "pre{background:var(--code);padding:.75rem 1rem;border-radius:6px;overflow:auto;"
    "border:1px solid var(--line)}\n"
    "h1 small,.muted{color:var(--muted);font-weight:400}\n"
    "h2{border-bottom:1px solid var(--line);padding-bottom:.25rem;margin-top:2.5rem}\n"
    ".item{margin:1.75rem 0}\n"
    ".sig{font-size:.95rem;font-weight:400;background:var(--code);padding:.5rem .75rem;"
    "border-radius:6px;border-left:3px solid var(--kw);margin:.5rem 0;overflow-wrap:anywhere}\n"
    ".sig a{text-decoration:none}\n"
    ".kw{color:var(--kw);font-weight:600}\n"
    ".members{margin-left:1.5rem}\n"
    ".members .item{margin:.9rem 0}\n"
    "h4.sig{background:none;padding:.15rem .6rem;border-left-width:2px;font-size:.9rem}\n"
    ".members .doc p{margin:.25rem 0 .25rem .6rem}\n"
    ".doc>:first-child{margin-top:.25rem}\n"
    "dt{margin-top:.5rem}\n"
    "dd{margin-left:1.25rem}\n"
    "input[type=search]{width:100%;padding:.4rem .6rem;font:inherit;color:inherit;"
    "background:var(--bg);border:1px solid var(--line);border-radius:6px;margin:.25rem 0 .75rem}\n"
    "@media (max-width:50rem){.layout{display:block}nav{position:static;max-height:none;"
    "border-right:0;border-bottom:1px solid var(--line)}main{padding:1rem}}\n";

/* The search on the index page: it shows the input (hidden without
 * JavaScript), and lists the entries of the inlined index that match. */
static const char *SEARCH =
    "(function(){\n"
    "var q=document.getElementById('q'),r=document.getElementById('results'),"
    "all=document.getElementById('all'),"
    "idx=JSON.parse(document.getElementById('search-index').textContent);\n"
    "q.hidden=false;\n"
    "function show(){var t=q.value.trim().toLowerCase();r.textContent='';all.hidden=!!t;"
    "if(!t)return;\n"
    "var hits=idx.filter(function(e){return e[0].toLowerCase().indexOf(t)>=0;})"
    ".concat(idx.filter(function(e){return e[0].toLowerCase().indexOf(t)<0&&"
    "e[3].toLowerCase().indexOf(t)>=0;}));\n"
    "hits.slice(0,200).forEach(function(e){var li=document.createElement('li'),"
    "a=document.createElement('a'),s=document.createElement('span');"
    "a.href=e[2];a.textContent=e[0];s.className='muted';"
    "s.textContent=' '+e[1]+(e[3]?': '+e[3]:'');li.appendChild(a);li.appendChild(s);"
    "r.appendChild(li);});\n"
    "if(!hits.length){var li=document.createElement('li');li.textContent='Nothing matches.';"
    "r.appendChild(li);}}\n"
    "q.addEventListener('input',show);\n"
    "var m=/[?&]q=([^&]*)/.exec(location.search);"
    "if(m){q.value=decodeURIComponent(m[1].replace(/\\+/g,' '));show();}\n"
    "})();\n";

static void html_head(Text *t, const char *title) {
    puts_(t, "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
             "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
             "<meta name=\"generator\" content=\"plum doc\">\n<title>");
    escs(t, title);
    puts_(t, "</title>\n<style>\n");
    puts_(t, STYLE);
    puts_(t, "</style>\n</head>\n<body>\n<div class=\"layout\">\n");
}

static void html_page_link(Text *t, const PlumDocModule *m) {
    puts_(t, "<a href=\"");
    Text page = {0};
    page_name(&page, m, PLUM_DOC_HTML);
    escs(t, page.items);
    plum_array_free(&page);
    puts_(t, "\">");
    escs(t, m->name);
    puts_(t, "</a>");
}

/* The side bar: the package, its modules, and this page's items. */
static void html_nav(Text *t, const PlumDocSet *set, const PlumDocModule *here) {
    puts_(t, "<nav>\n<p><a href=\"index.html\"><strong>");
    escs(t, set->name);
    puts_(t, "</strong></a>");
    if (set->version != NULL) {
        puts_(t, " <span class=\"muted\">");
        escs(t, set->version);
        puts_(t, "</span>");
    }
    puts_(t, "</p>\n");
    if (here != NULL) {
        /* to the index's search (the index has its own box) */
        puts_(t, "<form action=\"index.html\" role=\"search\">"
                 "<input type=\"search\" name=\"q\" placeholder=\"Search\" "
                 "aria-label=\"Search\"></form>\n");
    }
    if (set->module_count > 1 || here == NULL) {
        puts_(t, "<p class=\"muted\">Modules</p>\n<ul>\n");
        for (size_t i = 0; i < set->module_count; i++) {
            puts_(t, "<li>");
            if (&set->modules[i] == here) {
                puts_(t, "<strong>");
            }
            html_page_link(t, &set->modules[i]);
            if (&set->modules[i] == here) {
                puts_(t, "</strong>");
            }
            puts_(t, "</li>\n");
        }
        puts_(t, "</ul>\n");
    }
    if (here != NULL && here->item_count > 0) {
        puts_(t, "<p class=\"muted\">In ");
        escs(t, here->name);
        puts_(t, "</p>\n<ul>\n");
        for (size_t i = 0; i < here->item_count; i++) {
            puts_(t, "<li><a href=\"#");
            escs(t, here->items[i].id);
            puts_(t, "\">");
            escs(t, here->items[i].name);
            puts_(t, "</a></li>\n");
        }
        puts_(t, "</ul>\n");
    }
    puts_(t, "</nav>\n");
}

/* A signature, escaped, its first name a link to the item itself and the
 * types it names links to theirs. */
static void html_sig(Site *s, Text *t, const PlumDocItem *it) {
    const char *kw = plum_doc_keyword(it->kind);
    if (it->kind == PLUM_DOC_METHOD && strcmp(it->name, "init") == 0) {
        kw = ""; /* the constructor: Money(...) */
    }
    if (kw[0] != '\0') {
        puts_(t, "<span class=\"kw\">");
        puts_(t, kw);
        puts_(t, "</span> ");
    }
    const char *p = it->sig;
    size_t n = strlen(p);
    bool first = true, quoted = false;
    for (size_t i = 0; i < n; i++) {
        if (p[i] == '"' && (i == 0 || p[i - 1] != '\\')) {
            quoted = !quoted;
        }
        if (quoted || !is_ident_start(p[i]) || (i > 0 && is_ident(p[i - 1]))) {
            esc(t, &p[i], 1);
            continue;
        }
        size_t j = i;
        while (j < n &&
               (is_ident(p[j]) || (p[j] == '.' && j + 1 < n && is_ident_start(p[j + 1])))) {
            j++;
        }
        if (first && it->kind == PLUM_DOC_FIELD && j - i == 4 && memcmp(p + i, "weak", 4) == 0) {
            esc(t, p + i, j - i);
            i = j - 1;
            continue;
        }
        const char *href;
        if (first) {
            puts_(t, "<a href=\"#");
            escs(t, it->id);
            puts_(t, "\"><strong>");
            esc(t, p + i, j - i);
            puts_(t, "</strong></a>");
            first = false;
        } else if ((href = resolve(s, p + i, j - i, true)) != NULL) {
            a_open(t, href, strlen(href));
            esc(t, p + i, j - i);
            puts_(t, "</a>");
        } else {
            esc(t, p + i, j - i);
        }
        i = j - 1;
    }
}

static void html_item(Site *s, Text *t, const PlumDocItem *it, bool member) {
    if (!member) {
        s->owner = it->member_count > 0 ? it : NULL;
    }
    puts_(t, member ? "<div class=\"item\" id=\"" : "<section class=\"item\" id=\"");
    escs(t, it->id);
    puts_(t, member ? "\">\n<h4 class=\"sig\">" : "\">\n<h3 class=\"sig\">");
    html_sig(s, t, it);
    puts_(t, member ? "</h4>\n" : "</h3>\n");
    if (it->doc != NULL) {
        puts_(t, "<div class=\"doc\">\n");
        md_block(s, t, it->doc, member ? 4 : 3);
        puts_(t, "</div>\n");
    }
    if (it->member_count > 0) {
        puts_(t, "<div class=\"members\">\n");
        for (size_t i = 0; i < it->member_count; i++) {
            html_item(s, t, &it->members[i], true);
        }
        puts_(t, "</div>\n");
    }
    puts_(t, member ? "</div>\n" : "</section>\n");
    if (!member) {
        s->owner = NULL;
    }
}

static void html_module(Site *s, Text *t, const PlumDocModule *m) {
    Text title = {0};
    puts_(&title, m->name);
    puts_(&title, " - ");
    puts_(&title, s->set->name);
    html_head(t, title.items);
    plum_array_free(&title);
    html_nav(t, s->set, m);
    puts_(t, "<main>\n<h1><small>module</small> ");
    escs(t, m->name);
    puts_(t, "</h1>\n");
    if (m->doc != NULL) {
        puts_(t, "<div class=\"doc\">\n");
        md_block(s, t, m->doc, 1);
        puts_(t, "</div>\n");
    }
    if (m->item_count == 0) {
        puts_(t, "<p class=\"muted\">This module has no public declarations.</p>\n");
    }
    struct {
        const char *title, *id;
        int group;
    } sections[] = {
        {"Types", "types", 0}, {"Functions", "functions", 1}, {"Constants", "constants", 2}};
    for (size_t g = 0; g < 3; g++) {
        bool any = false;
        for (size_t i = 0; i < m->item_count; i++) {
            const PlumDocItem *it = &m->items[i];
            int group = is_type(it->kind) ? 0 : it->kind == PLUM_DOC_FUNCTION ? 1 : 2;
            if (group != sections[g].group) {
                continue;
            }
            if (!any) {
                puts_(t, "<h2 id=\"");
                puts_(t, sections[g].id);
                puts_(t, "\">");
                puts_(t, sections[g].title);
                puts_(t, "</h2>\n");
                any = true;
            }
            html_item(s, t, it, false);
        }
    }
    puts_(t, "</main>\n</div>\n</body>\n</html>\n");
}

/* A summary as plain text, for the search: without its backticks. */
static const char *plain(Text *v) {
    put(v, "", 0);
    size_t k = 0;
    for (size_t i = 0; i < v->len; i++) {
        if (v->items[i] != '`') {
            v->items[k++] = v->items[i];
        }
    }
    v->len = k;
    v->items[k] = '\0';
    return v->items;
}

static void index_entry(Site *s, Text *t, const PlumDocModule *m, const PlumDocItem *it) {
    Text v = {0};
    put(&v, "", 0);
    puts_(t, "[");
    json_str(t, it->id);
    puts_(t, ",");
    json_str(t, plum_doc_kind_name(it->kind));
    puts_(t, ",");
    link_to(s, m, it);
    json_str(t, s->href.items);
    puts_(t, ",");
    summary(&v, it->doc);
    json_str(t, plain(&v));
    puts_(t, "]");
    plum_array_free(&v);
}

static void html_index(Site *s, Text *t) {
    const PlumDocSet *set = s->set;
    s->on_index = true;
    html_head(t, set->name);
    html_nav(t, set, NULL);
    puts_(t, "<main>\n<h1>");
    escs(t, set->name);
    if (set->version != NULL) {
        puts_(t, " <small>");
        escs(t, set->version);
        puts_(t, "</small>");
    }
    puts_(t, "</h1>\n");
    if (set->description != NULL) {
        puts_(t, "<p>");
        escs(t, set->description);
        puts_(t, "</p>\n");
    }
    if (set->license != NULL || set->repository != NULL) {
        puts_(t, "<p class=\"muted\">");
        if (set->license != NULL) {
            puts_(t, "License: ");
            escs(t, set->license);
        }
        if (set->repository != NULL && safe_url(set->repository, strlen(set->repository))) {
            puts_(t, set->license != NULL ? " &middot; " : "");
            a_open(t, set->repository, strlen(set->repository));
            escs(t, set->repository);
            puts_(t, "</a>");
        }
        puts_(t, "</p>\n");
    }
    puts_(t, "<input type=\"search\" id=\"q\" placeholder=\"Search the API\" "
             "aria-label=\"Search the API\" autocomplete=\"off\" hidden>\n"
             "<ul id=\"results\"></ul>\n<div id=\"all\">\n");
    for (size_t i = 0; i < set->module_count; i++) {
        const PlumDocModule *m = &set->modules[i];
        s->here = m;
        puts_(t, "<h2>");
        html_page_link(t, m);
        puts_(t, "</h2>\n");
        Text sum = {0};
        summary(&sum, m->doc);
        if (sum.len > 0) {
            puts_(t, "<p>");
            md_inline(s, t, sum.items, sum.len);
            puts_(t, "</p>\n");
        }
        plum_array_free(&sum);
        if (m->item_count > 0) {
            puts_(t, "<dl>\n");
        }
        for (size_t k = 0; k < m->item_count; k++) {
            const PlumDocItem *it = &m->items[k];
            Text page = {0};
            page_name(&page, m, PLUM_DOC_HTML);
            puts_(t, "<dt><span class=\"kw\">");
            puts_(t, plum_doc_keyword(it->kind));
            puts_(t, "</span> <a href=\"");
            escs(t, page.items);
            puts_(t, "#");
            escs(t, it->id);
            puts_(t, "\">");
            escs(t, it->name);
            puts_(t, "</a></dt>\n");
            plum_array_free(&page);
            summary(&sum, it->doc);
            if (sum.len > 0) {
                puts_(t, "<dd>");
                md_inline(s, t, sum.items, sum.len);
                puts_(t, "</dd>\n");
            }
            plum_array_free(&sum);
        }
        if (m->item_count > 0) {
            puts_(t, "</dl>\n");
        }
    }
    puts_(t, "</div>\n</main>\n</div>\n");
    /* the search index: [name, kind, address, summary] */
    puts_(t, "<script type=\"application/json\" id=\"search-index\">[");
    bool comma = false;
    for (size_t i = 0; i < set->module_count; i++) {
        const PlumDocModule *m = &set->modules[i];
        Text page = {0}, sum = {0};
        page_name(&page, m, PLUM_DOC_HTML);
        summary(&sum, m->doc);
        puts_(t, comma ? ",\n[" : "\n[");
        comma = true;
        json_str(t, m->name);
        puts_(t, ",\"module\",");
        json_str(t, page.items);
        puts_(t, ",");
        json_str(t, plain(&sum));
        puts_(t, "]");
        plum_array_free(&page);
        plum_array_free(&sum);
        for (size_t k = 0; k < m->item_count; k++) {
            const PlumDocItem *it = &m->items[k];
            puts_(t, ",\n");
            index_entry(s, t, m, it);
            for (size_t j = 0; j < it->member_count; j++) {
                puts_(t, ",\n");
                index_entry(s, t, m, &it->members[j]);
            }
        }
    }
    puts_(t, "\n]</script>\n<script>\n");
    puts_(t, SEARCH);
    puts_(t, "</script>\n</body>\n</html>\n");
}

/* ------------------------------------------------------------------ */
/* Markdown                                                            */
/* ------------------------------------------------------------------ */

/* A line of Markdown as it is, but for HTML tags: outside code spans, a
 * `<` that would start one is written `&lt;`, so a page is no less safe
 * than the HTML site whatever renders it. Autolinks stay. */
static void md_text(Text *t, const char *s, size_t n) {
    bool code = false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c == '`') {
            code = !code;
        } else if (!code && c == '<' && i + 1 < n &&
                   (is_ident_start(s[i + 1]) || s[i + 1] == '/' || s[i + 1] == '!' ||
                    s[i + 1] == '?') &&
                   strncmp(s + i + 1, "http://", 7) != 0 &&
                   strncmp(s + i + 1, "https://", 8) != 0) {
            puts_(t, "&lt;");
            continue;
        }
        putc_(t, c);
    }
}

/* A doc comment's Markdown as it is, but headings `shift` levels deeper
 * (outside code blocks) and a code block left open closed. */
static void md_doc(Text *t, const char *doc, int shift) {
    bool fenced = false;
    const char *s = doc;
    while (*s != '\0') {
        const char *nl = strchr(s, '\n');
        size_t n = nl != NULL ? (size_t)(nl - s) : strlen(s);
        size_t k = 0;
        while (k < n && s[k] == ' ') {
            k++;
        }
        if (k < 4 && n - k >= 3 && memcmp(s + k, "```", 3) == 0) {
            fenced = !fenced;
        } else if (!fenced && k < 4 && k < n && s[k] == '#') {
            for (int i = 0; i < shift; i++) {
                putc_(t, '#');
            }
        }
        if (fenced || (k < 4 && n - k >= 3 && memcmp(s + k, "```", 3) == 0)) {
            put(t, s, n);
        } else {
            md_text(t, s, n);
        }
        putc_(t, '\n');
        s = nl != NULL ? nl + 1 : s + n;
    }
    if (fenced) {
        puts_(t, "```\n");
    }
}

static void md_item(Text *t, const PlumDocItem *it, bool member) {
    puts_(t, member ? "#### " : "### ");
    puts_(t, it->id);
    puts_(t, "\n\n```plum\n");
    const char *kw = plum_doc_keyword(it->kind);
    if (it->kind == PLUM_DOC_METHOD && strcmp(it->name, "init") == 0) {
        kw = "";
    }
    if (kw[0] != '\0') {
        puts_(t, kw);
        putc_(t, ' ');
    }
    puts_(t, it->sig);
    puts_(t, "\n```\n\n");
    if (it->doc != NULL) {
        md_doc(t, it->doc, member ? 4 : 3);
        putc_(t, '\n');
    }
    for (size_t i = 0; i < it->member_count; i++) {
        md_item(t, &it->members[i], true);
    }
}

static void md_module(Site *s, Text *t, const PlumDocModule *m) {
    puts_(t, "# ");
    puts_(t, m->name);
    puts_(t, "\n\n[");
    puts_(t, s->set->name);
    puts_(t, "](index.md)\n\n");
    if (m->doc != NULL) {
        md_doc(t, m->doc, 1);
        putc_(t, '\n');
    }
    const char *titles[] = {"Types", "Functions", "Constants"};
    for (int g = 0; g < 3; g++) {
        bool any = false;
        for (size_t i = 0; i < m->item_count; i++) {
            const PlumDocItem *it = &m->items[i];
            int group = is_type(it->kind) ? 0 : it->kind == PLUM_DOC_FUNCTION ? 1 : 2;
            if (group != g) {
                continue;
            }
            if (!any) {
                puts_(t, "## ");
                puts_(t, titles[g]);
                puts_(t, "\n\n");
                any = true;
            }
            md_item(t, it, false);
        }
    }
}

static void md_index(Site *s, Text *t) {
    const PlumDocSet *set = s->set;
    puts_(t, "# ");
    puts_(t, set->name);
    if (set->version != NULL) {
        putc_(t, ' ');
        puts_(t, set->version);
    }
    puts_(t, "\n\n");
    if (set->description != NULL) {
        puts_(t, set->description);
        puts_(t, "\n\n");
    }
    puts_(t, "| Module | |\n|---|---|\n");
    for (size_t i = 0; i < set->module_count; i++) {
        const PlumDocModule *m = &set->modules[i];
        Text page = {0}, sum = {0};
        page_name(&page, m, PLUM_DOC_MARKDOWN);
        summary(&sum, m->doc);
        puts_(t, "| [");
        puts_(t, m->name);
        puts_(t, "](");
        puts_(t, page.items);
        puts_(t, ") | ");
        for (size_t k = 0; k < sum.len; k++) {
            if (sum.items[k] == '|') {
                putc_(t, '\\');
            }
            putc_(t, sum.items[k]);
        }
        puts_(t, " |\n");
        plum_array_free(&page);
        plum_array_free(&sum);
    }
}

/* ------------------------------------------------------------------ */
/* Markdown reference tables                                           */
/* ------------------------------------------------------------------ */

/* Text for a table cell: as md_text writes it, with `|` as `\|`, which
 * GitHub reads as a `|` even in a code span. */
static void cell(Text *t, const char *s, size_t n) {
    Text v = {0};
    md_text(&v, s, n);
    for (size_t i = 0; i < v.len; i++) {
        if (v.items[i] == '|') {
            putc_(t, '\\');
        }
        putc_(t, v.items[i]);
    }
    plum_array_free(&v);
}

/* The first paragraph of a doc comment, on one line, for a table cell.
 * Returns whether the doc comment says more after it. */
static bool first_paragraph(Text *t, const char *doc) {
    if (doc == NULL) {
        return false;
    }
    Text para = {0};
    const char *s = doc;
    while (*s != '\0') {
        const char *nl = strchr(s, '\n');
        size_t n = nl != NULL ? (size_t)(nl - s) : strlen(s);
        size_t k = 0;
        while (k < n && is_space(s[k])) {
            k++;
        }
        bool blank = k == n;
        bool block = !blank && ((n - k >= 3 && memcmp(s + k, "```", 3) == 0) || s[k] == '#');
        if (blank || block) {
            if (para.len > 0 || block) {
                break; /* the end of the paragraph, or a doc that starts with a block */
            }
        } else {
            if (para.len > 0) {
                putc_(&para, ' ');
            }
            size_t e = n;
            while (e > k && is_space(s[e - 1])) {
                e--;
            }
            put(&para, s + k, e - k);
        }
        s = nl != NULL ? nl + 1 : s + n;
    }
    if (para.len > 0) {
        cell(t, para.items, para.len);
    }
    plum_array_free(&para);
    /* more: anything but blank lines after the paragraph */
    for (; *s != '\0'; s++) {
        if (!is_space(*s)) {
            return true;
        }
    }
    return false;
}

/* `s` as a code span in a table cell: fenced with one more backtick than
 * the longest run in it, spaced off when it holds one, and `|` as `\|`. */
static void code_cell(Text *t, const char *s, size_t n) {
    size_t longest = 0, run = 0;
    for (size_t i = 0; i < n; i++) {
        run = s[i] == '`' ? run + 1 : 0;
        longest = run > longest ? run : longest;
    }
    for (size_t k = 0; k <= longest; k++) {
        putc_(t, '`');
    }
    if (longest > 0) {
        putc_(t, ' ');
    }
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '|') {
            putc_(t, '\\');
        }
        putc_(t, s[i]);
    }
    if (longest > 0) {
        putc_(t, ' ');
    }
    for (size_t k = 0; k <= longest; k++) {
        putc_(t, '`');
    }
}

static void table_row(Text *t, const PlumDocItem *it, const char *owner, Text *more) {
    puts_(t, "| ");
    code_cell(t, it->id, strlen(it->id));
    puts_(t, " | ");
    Text sig = {0};
    if (is_type(it->kind)) {
        puts_(&sig, plum_doc_keyword(it->kind));
        putc_(&sig, ' ');
    } else if (owner != NULL && !(it->kind == PLUM_DOC_METHOD && strcmp(it->name, "init") == 0)) {
        puts_(&sig, owner); /* `Pot.describe() -> str`; a constructor is `Pot(...)` already */
        putc_(&sig, '.');
    }
    puts_(&sig, it->sig);
    code_cell(t, sig.items, sig.len);
    plum_array_free(&sig);
    puts_(t, " | ");
    if (first_paragraph(t, it->doc)) {
        /* the whole doc comment, under the table */
        puts_(more, "### `");
        puts_(more, it->id);
        puts_(more, "`\n\n");
        md_doc(more, it->doc, 3);
        putc_(more, '\n');
    }
    puts_(t, " |\n");
}

/*
 * A module's items as one Markdown table, in the order they are written,
 * members under their tree, trait or kind: name, signature, and the first
 * paragraph of the doc comment. A doc comment longer than that follows
 * the table in full, under a `###` heading. No title and no module doc:
 * it goes under a heading of a page written by hand, as in docs/stdlib.
 */
static void table_module(Text *t, const PlumDocModule *m) {
    if (m->item_count == 0) {
        puts_(t, "Nothing public.\n");
        return;
    }
    Text more = {0};
    puts_(t, "| Name | Signature | What it does |\n|---|---|---|\n");
    for (size_t i = 0; i < m->item_count; i++) {
        const PlumDocItem *it = &m->items[i];
        table_row(t, it, NULL, &more);
        for (size_t j = 0; j < it->member_count; j++) {
            table_row(t, &it->members[j], it->name, &more);
        }
    }
    if (more.len > 0) {
        putc_(t, '\n');
        put(t, more.items, more.len);
    }
    plum_array_free(&more);
}

/* ------------------------------------------------------------------ */
/* JSON                                                                */
/* ------------------------------------------------------------------ */

static void indent(Text *t, int depth) {
    putc_(t, '\n');
    for (int i = 0; i < depth; i++) {
        puts_(t, "  ");
    }
}

static void json_field(Text *t, int depth, const char *key, const char *value, bool comma) {
    indent(t, depth);
    json_str(t, key);
    puts_(t, ": ");
    json_str(t, value);
    if (comma) {
        putc_(t, ',');
    }
}

static void json_item(Text *t, const PlumDocItem *it, int depth) {
    char line[32];
    puts_(t, "{");
    json_field(t, depth + 1, "kind", plum_doc_kind_name(it->kind), true);
    json_field(t, depth + 1, "name", it->name, true);
    json_field(t, depth + 1, "id", it->id, true);
    json_field(t, depth + 1, "signature", it->sig, true);
    Text decl = {0};
    const char *kw = plum_doc_keyword(it->kind);
    if (kw[0] != '\0' && !(it->kind == PLUM_DOC_METHOD && strcmp(it->name, "init") == 0)) {
        puts_(&decl, kw);
        putc_(&decl, ' ');
    }
    puts_(&decl, it->sig);
    json_field(t, depth + 1, "declaration", decl.items, true);
    plum_array_free(&decl);
    indent(t, depth + 1);
    snprintf(line, sizeof line, "\"line\": %u,", it->line);
    puts_(t, line);
    Text sum = {0};
    summary(&sum, it->doc);
    json_field(t, depth + 1, "summary",
               it->doc != NULL ? (sum.items != NULL ? sum.items : "") : NULL, true);
    plum_array_free(&sum);
    json_field(t, depth + 1, "doc", it->doc, it->member_count > 0);
    if (it->member_count > 0) {
        indent(t, depth + 1);
        puts_(t, "\"members\": [");
        for (size_t i = 0; i < it->member_count; i++) {
            indent(t, depth + 2);
            json_item(t, &it->members[i], depth + 2);
            if (i + 1 < it->member_count) {
                putc_(t, ',');
            }
        }
        indent(t, depth + 1);
        puts_(t, "]");
    }
    indent(t, depth);
    puts_(t, "}");
}

static void json_set(Text *t, const PlumDocSet *set) {
    puts_(t, "{\n  \"format\": 1,\n  \"package\": {");
    json_field(t, 2, "name", set->name, true);
    json_field(t, 2, "version", set->version, true);
    json_field(t, 2, "description", set->description, true);
    json_field(t, 2, "license", set->license, true);
    json_field(t, 2, "repository", set->repository, false);
    puts_(t, "\n  },\n  \"modules\": [");
    for (size_t i = 0; i < set->module_count; i++) {
        const PlumDocModule *m = &set->modules[i];
        indent(t, 2);
        puts_(t, "{");
        json_field(t, 3, "name", m->name, true);
        json_field(t, 3, "file", m->file, true);
        Text sum = {0};
        summary(&sum, m->doc);
        json_field(t, 3, "summary", m->doc != NULL ? (sum.items != NULL ? sum.items : "") : NULL,
                   true);
        plum_array_free(&sum);
        json_field(t, 3, "doc", m->doc, true);
        indent(t, 3);
        puts_(t, "\"items\": [");
        for (size_t k = 0; k < m->item_count; k++) {
            indent(t, 4);
            json_item(t, &m->items[k], 4);
            if (k + 1 < m->item_count) {
                putc_(t, ',');
            }
        }
        if (m->item_count > 0) {
            indent(t, 3);
        }
        puts_(t, "]");
        indent(t, 2);
        puts_(t, i + 1 < set->module_count ? "}," : "}");
    }
    puts_(t, "\n  ]\n}\n");
}

/* ------------------------------------------------------------------ */
/* Files                                                               */
/* ------------------------------------------------------------------ */

/* Make `dir` and the directories above it that aren't there. */
static int make_dirs(const char *dir) {
    Text path = {0};
    puts_(&path, dir);
    int err = 0;
    for (size_t i = 1; i <= path.len && err == 0; i++) {
        char c = path.items[i];
        if (c != '/' && c != '\\' && c != '\0') {
            continue;
        }
        path.items[i] = '\0';
        if (!plum_os_is_dir(path.items)) {
            err = plum_os_make_dir(path.items);
            if (err == EEXIST) {
                err = 0;
            }
        }
        path.items[i] = c;
    }
    if (err != 0) {
        fprintf(stderr, "plum: error: cannot make the directory '%s': %s\n", dir, strerror(err));
    }
    plum_array_free(&path);
    return err;
}

static int write_file(const char *dir, const char *name, const Text *t) {
    Text path = {0};
    puts_(&path, dir);
    putc_(&path, '/');
    puts_(&path, name);
    FILE *f = fopen(path.items, "wb");
    int err = 0;
    if (f == NULL || fwrite(t->items, 1, t->len, f) != t->len) {
        err = errno != 0 ? errno : EIO;
    }
    if (f != NULL && fclose(f) != 0 && err == 0) {
        err = errno != 0 ? errno : EIO;
    }
    if (err != 0) {
        fprintf(stderr, "plum: error: cannot write '%s': %s\n", path.items, strerror(err));
    }
    plum_array_free(&path);
    return err;
}

int plum_doc_write(const PlumDocSet *set, PlumDocFormat format, const char *out) {
    Site site = {set, NULL, format, NULL, false, {0}};
    Text t = {0};
    int err = 0;
    if (format == PLUM_DOC_JSON && strcmp(out, "-") == 0) {
        json_set(&t, set);
        fwrite(t.items, 1, t.len, stdout);
        plum_array_free(&t);
        return 0;
    }
    err = make_dirs(out);
    if (err == 0 && format == PLUM_DOC_JSON) {
        json_set(&t, set);
        err = write_file(out, "doc.json", &t);
    }
    if (format != PLUM_DOC_JSON) {
        for (size_t i = 0; i < set->module_count && err == 0; i++) {
            const PlumDocModule *m = &set->modules[i];
            site.here = m;
            t.len = 0;
            if (format == PLUM_DOC_HTML) {
                html_module(&site, &t, m);
            } else if (format == PLUM_DOC_TABLE) {
                table_module(&t, m);
            } else {
                md_module(&site, &t, m);
            }
            Text page = {0};
            page_name(&page, m, format);
            err = write_file(out, page.items, &t);
            plum_array_free(&page);
        }
        if (err == 0 && format != PLUM_DOC_TABLE) { /* tables have no index */
            t.len = 0;
            if (format == PLUM_DOC_HTML) {
                html_index(&site, &t);
                err = write_file(out, "index.html", &t);
            } else {
                md_index(&site, &t);
                err = write_file(out, "index.md", &t);
            }
        }
    }
    plum_array_free(&t);
    plum_array_free(&site.href);
    return err;
}
