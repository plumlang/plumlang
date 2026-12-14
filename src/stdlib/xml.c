/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The xml module: XML 1.0 documents (with namespaces) read into a tree of
 * Json values, and written back with escaping.
 *
 * An element is a map {"name": str, "ns": str or null, "attrs": map of
 * str, "children": list of elements and str}. Text is str; comments and
 * processing instructions are left out, CDATA sections are text.
 *
 * Safe by default: there are no DTDs (a DOCTYPE with an internal subset
 * is an error, and an external one is never loaded), so no entity but the
 * five predefined ones and character references, and nothing expands: a
 * tree is never larger than its text. Elements nest at most MAX_DEPTH.
 */
#include "stdlib/native.h"

#include "orchard/toml.h" /* plum_utf8_valid */
#include "util/array.h"
#include "vm/table.h"

#include <stdarg.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

/* How deep elements may nest, reading and writing. */
#define MAX_DEPTH 512
/* How many namespace declarations may be in scope at once (each name is
 * looked up through them). */
#define MAX_BINDINGS 256

#define XML_NS   "http://www.w3.org/XML/1998/namespace"
#define XMLNS_NS "http://www.w3.org/2000/xmlns/"

typedef PLUM_ARRAY(char) Buf;

static void put(Buf *b, const char *s, size_t len) {
    if (len == 0) {
        return;
    }
    plum_array_reserve(b, len);
    memcpy(b->items + b->len, s, len);
    b->len += len;
}

static void put_str(Buf *b, const char *s) {
    put(b, s, strlen(s));
}

static PlumValue buf_value(const Buf *b) {
    return plum_str_value(b->items != NULL ? b->items : "", b->len);
}

static PlumValue cstr(const char *s) {
    return plum_str_value(s, strlen(s));
}

/* ------------------------------------------------------------------ */
/* Names and characters                                                */
/* ------------------------------------------------------------------ */

static bool name_start(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == ':' || c >= 0x80;
}

static bool name_char(unsigned char c) {
    return name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* Is `s` a name XML allows, with at most one ':' (between two parts)? */
static bool valid_name(const char *s, size_t len) {
    if (len == 0 || !name_start((unsigned char)s[0]) || s[0] == ':') {
        return false;
    }
    size_t colons = 0;
    for (size_t i = 0; i < len; i++) {
        if (!name_char((unsigned char)s[i])) {
            return false;
        }
        if (s[i] == ':') {
            colons++;
            if (i + 1 == len || !name_start((unsigned char)s[i + 1])) {
                return false;
            }
        }
    }
    return colons <= 1;
}

/* Is the code point a character XML 1.0 allows? */
static bool xml_char(uint32_t cp) {
    return cp == 0x9 || cp == 0xA || cp == 0xD || (cp >= 0x20 && cp <= 0xD7FF) ||
           (cp >= 0xE000 && cp <= 0xFFFD) || (cp >= 0x10000 && cp <= 0x10FFFF);
}

/* The first byte of `s` that isn't an XML character, or `len`. */
static size_t bad_char_at(const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 && c != '\t' && c != '\n' && c != '\r') {
            return i;
        }
        /* U+FFFE and U+FFFF: EF BF BE, EF BF BF */
        if (c == 0xEF && i + 2 < len && (unsigned char)s[i + 1] == 0xBF &&
            ((unsigned char)s[i + 2] == 0xBE || (unsigned char)s[i + 2] == 0xBF)) {
            return i;
        }
    }
    return len;
}

static void put_utf8(Buf *b, uint32_t cp) {
    char out[4];
    size_t k;
    if (cp < 0x80) {
        out[0] = (char)cp;
        k = 1;
    } else if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        k = 2;
    } else if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        k = 3;
    } else {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        k = 4;
    }
    put(b, out, k);
}

/* ------------------------------------------------------------------ */
/* Reading                                                             */
/* ------------------------------------------------------------------ */

/* A namespace prefix in scope ("" for the default namespace). */
typedef struct Binding {
    const char *prefix;
    size_t len;
    PlumValue uri; /* a str, or none to undeclare the default */
} Binding;

typedef struct Parser {
    PlumNative *n;
    const char *s; /* the text with line breaks made \n, and a 0 at the end */
    size_t len;
    size_t at;
    int depth;
    bool keep_space;
    PLUM_ARRAY(Binding) ns;
} Parser;

PLUM_PRINTF(3, 4)
static bool fail_at(Parser *p, size_t pos, const char *fmt, ...) {
    char msg[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    size_t line = 1, col = 1;
    for (size_t i = 0; i < pos && i < p->len; i++) {
        if (p->s[i] == '\n') {
            line++;
            col = 1;
        } else if (((unsigned char)p->s[i] & 0xC0) != 0x80) {
            col++;
        }
    }
    return plum_native_throw(p->n, PLUM_ERROR_PARSE, "xml.parse: line %zu, column %zu: %s", line,
                             col, msg);
}

static char cur(const Parser *p) {
    return p->s[p->at];
}

static bool at_end(const Parser *p) {
    return p->at >= p->len;
}

static bool starts(const Parser *p, const char *word) {
    size_t n = strlen(word);
    return p->len - p->at >= n && memcmp(p->s + p->at, word, n) == 0;
}

static bool skip_space(Parser *p) {
    size_t before = p->at;
    while (is_space(cur(p))) {
        p->at++;
    }
    return p->at > before;
}

static bool read_name(Parser *p, const char **name, size_t *len) {
    size_t start = p->at;
    if (!name_start((unsigned char)cur(p))) {
        return fail_at(p, p->at,
                       at_end(p) ? "expected a name, found the end" : "expected a name, found '%c'",
                       cur(p));
    }
    while (name_char((unsigned char)cur(p))) {
        p->at++;
    }
    if (!valid_name(p->s + start, p->at - start)) {
        return fail_at(p, start, "'%.*s' isn't a name XML namespaces allow (one ':' at most)",
                       (int)(p->at - start > 60 ? 60 : p->at - start), p->s + start);
    }
    *name = p->s + start;
    *len = p->at - start;
    return true;
}

/* An entity or character reference, at its '&'. */
static bool reference(Parser *p, Buf *b) {
    size_t at = p->at++;
    if (cur(p) == '#') {
        p->at++;
        bool hex = cur(p) == 'x';
        p->at += hex ? 1 : 0;
        uint32_t cp = 0;
        size_t digits = p->at;
        for (;; p->at++) {
            char c = cur(p);
            int d = c >= '0' && c <= '9'          ? c - '0'
                    : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                  : -1;
            if (d < 0) {
                break;
            }
            cp = cp * (hex ? 16 : 10) + (uint32_t)d;
            if (cp > 0x10FFFF) {
                cp = 0x110000;
            }
        }
        if (p->at == digits || cur(p) != ';') {
            return fail_at(p, at, "a character reference is &#digits; or &#xhex;");
        }
        p->at++;
        if (!xml_char(cp)) {
            return fail_at(p, at, "'%.*s' isn't a character XML allows",
                           (int)(p->at - at > 20 ? 20 : p->at - at), p->s + at);
        }
        put_utf8(b, cp);
        return true;
    }
    static const struct {
        const char *name;
        char c;
    } predefined[] = {{"lt;", '<'}, {"gt;", '>'}, {"amp;", '&'}, {"apos;", '\''}, {"quot;", '"'}};
    for (size_t i = 0; i < sizeof predefined / sizeof predefined[0]; i++) {
        if (starts(p, predefined[i].name)) {
            p->at += strlen(predefined[i].name);
            plum_array_push(b, predefined[i].c);
            return true;
        }
    }
    size_t start = p->at;
    while (name_char((unsigned char)cur(p))) {
        p->at++;
    }
    if (p->at > start && cur(p) == ';') {
        return fail_at(p, at,
                       "the entity '&%.*s;' isn't defined: xml knows only &lt; &gt; &amp; &apos; "
                       "&quot; and character references (there are no DTDs)",
                       (int)(p->at - start > 40 ? 40 : p->at - start), p->s + start);
    }
    return fail_at(p, at, "a '&' starts a reference like &amp; (write a lone & as &amp;)");
}

/* A comment, at its "<!--". */
static bool comment(Parser *p) {
    size_t at = p->at;
    p->at += 4;
    for (;;) {
        if (at_end(p)) {
            return fail_at(p, at, "this comment has no closing '-->'");
        }
        if (starts(p, "--")) {
            if (starts(p, "-->")) {
                p->at += 3;
                return true;
            }
            return fail_at(p, p->at, "'--' can't be inside a comment");
        }
        p->at++;
    }
}

/* A processing instruction, at its "<?" (not the XML declaration). */
static bool processing_instruction(Parser *p) {
    size_t at = p->at;
    p->at += 2;
    const char *name;
    size_t len;
    if (!read_name(p, &name, &len)) {
        return false;
    }
    if (len == 3 && (name[0] | 0x20) == 'x' && (name[1] | 0x20) == 'm' && (name[2] | 0x20) == 'l') {
        return fail_at(p, at, "the XML declaration can only be at the very start");
    }
    if (!starts(p, "?>") && !skip_space(p)) {
        return fail_at(p, p->at, "expected a space or '?>' after the instruction's name");
    }
    while (!starts(p, "?>")) {
        if (at_end(p)) {
            return fail_at(p, at, "this processing instruction has no closing '?>'");
        }
        p->at++;
    }
    p->at += 2;
    return true;
}

/* A quoted value inside a declaration: version="1.0". */
static bool decl_attr(Parser *p, const char *want, Buf *value, bool *found) {
    size_t save = p->at;
    bool space = skip_space(p);
    *found = false;
    if (!starts(p, want)) {
        p->at = save;
        return true;
    }
    if (!space) {
        return fail_at(p, p->at, "expected a space before '%s'", want);
    }
    p->at += strlen(want);
    skip_space(p);
    if (cur(p) != '=') {
        return fail_at(p, p->at, "expected '=' after '%s'", want);
    }
    p->at++;
    skip_space(p);
    char q = cur(p);
    if (q != '"' && q != '\'') {
        return fail_at(p, p->at, "expected a quoted value for '%s'", want);
    }
    size_t start = ++p->at;
    while (!at_end(p) && cur(p) != q) {
        p->at++;
    }
    if (at_end(p)) {
        return fail_at(p, start - 1, "this value has no closing quote");
    }
    put(value, p->s + start, p->at - start);
    p->at++;
    *found = true;
    return true;
}

static bool ascii_ieq(const Buf *b, const char *word) {
    size_t n = strlen(word);
    if (b->len != n) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = b->items[i];
        if ((c >= 'A' && c <= 'Z' ? c + 32 : c) != word[i]) {
            return false;
        }
    }
    return true;
}

/* <?xml version="1.0" encoding="UTF-8" standalone="yes"?> */
static bool xml_declaration(Parser *p) {
    size_t at = p->at;
    p->at += 5;
    Buf version = {0}, encoding = {0}, standalone = {0};
    bool has_version = false, has_encoding = false, has_standalone = false;
    bool ok = decl_attr(p, "version", &version, &has_version) &&
              decl_attr(p, "encoding", &encoding, &has_encoding) &&
              decl_attr(p, "standalone", &standalone, &has_standalone);
    if (ok && (!has_version || version.len < 3 || memcmp(version.items, "1.", 2) != 0)) {
        ok = fail_at(p, at, "the XML declaration needs version=\"1.0\"");
    }
    if (ok && has_encoding && !ascii_ieq(&encoding, "utf-8") && !ascii_ieq(&encoding, "us-ascii") &&
        !ascii_ieq(&encoding, "ascii")) {
        ok = fail_at(p, at,
                     "the encoding '%.*s' isn't read: give xml.parse UTF-8 text (convert it first)",
                     (int)(encoding.len > 40 ? 40 : encoding.len), encoding.items);
    }
    if (ok && has_standalone && !(standalone.len == 3 && memcmp(standalone.items, "yes", 3) == 0) &&
        !(standalone.len == 2 && memcmp(standalone.items, "no", 2) == 0)) {
        ok = fail_at(p, at, "standalone is \"yes\" or \"no\"");
    }
    plum_array_free(&version);
    plum_array_free(&encoding);
    plum_array_free(&standalone);
    if (!ok) {
        return false;
    }
    skip_space(p);
    if (!starts(p, "?>")) {
        return fail_at(p, p->at, "expected '?>' to end the XML declaration");
    }
    p->at += 2;
    return true;
}

/* <!DOCTYPE name ...>: allowed without an internal subset, and skipped. */
static bool doctype(Parser *p) {
    size_t at = p->at;
    p->at += 9;
    for (char quote = 0; !at_end(p); p->at++) {
        char c = cur(p);
        if (quote != 0) {
            quote = c == quote ? 0 : quote;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '[') {
            return fail_at(p, p->at,
                           "DTDs aren't supported: xml doesn't read a DOCTYPE's internal subset "
                           "(entity declarations and the like), so no entity can expand");
        } else if (c == '>') {
            p->at++;
            return true;
        }
    }
    return fail_at(p, at, "this DOCTYPE has no closing '>'");
}

/* Comments, processing instructions and blanks, outside the root. */
static bool misc(Parser *p) {
    for (;;) {
        skip_space(p);
        if (starts(p, "<!--")) {
            if (!comment(p)) {
                return false;
            }
        } else if (starts(p, "<?")) {
            if (!processing_instruction(p)) {
                return false;
            }
        } else {
            return true;
        }
    }
}

/* The namespace of `prefix` ("" for the default), or false if it has none. */
static bool lookup_ns(const Parser *p, const char *prefix, size_t len, PlumValue *uri) {
    if (len == 3 && memcmp(prefix, "xml", 3) == 0) {
        *uri = plum_none();
        return true;
    }
    for (size_t i = p->ns.len; i-- > 0;) {
        const Binding *b = &p->ns.items[i];
        if (b->len == len && memcmp(b->prefix, prefix, len) == 0) {
            *uri = b->uri;
            return !plum_is_none(b->uri) || len == 0;
        }
    }
    *uri = plum_none();
    return len == 0;
}

static void pop_ns(Parser *p, size_t to) {
    while (p->ns.len > to) {
        plum_release(p->ns.items[--p->ns.len].uri);
    }
}

/* The text so far as a child, unless it is only blanks and those aren't kept. */
static void flush_text(Parser *p, Buf *text, PlumList *children) {
    if (text->len == 0) {
        return;
    }
    bool blank = true;
    for (size_t i = 0; i < text->len && blank; i++) {
        blank = is_space(text->items[i]);
    }
    if (!blank || p->keep_space) {
        plum_list_push(children, buf_value(text));
    }
    text->len = 0;
}

static bool element(Parser *p, PlumValue *out);

/* An element's content, after its start tag, up to and past its end tag. */
static bool content(Parser *p, const char *name, size_t name_len, size_t open, PlumList *children) {
    Buf text = {0};
    bool ok = true;
    for (;;) {
        if (at_end(p)) {
            ok = fail_at(p, open, "the element <%.*s> has no end tag </%.*s>",
                         (int)(name_len > 60 ? 60 : name_len), name,
                         (int)(name_len > 60 ? 60 : name_len), name);
            break;
        }
        char c = cur(p);
        if (c == '&') {
            if (!(ok = reference(p, &text))) {
                break;
            }
        } else if (c != '<') {
            if (c == ']' && starts(p, "]]>")) {
                ok = fail_at(p, p->at, "']]>' can't be in text; write ]]&gt;");
                break;
            }
            plum_array_push(&text, c);
            p->at++;
        } else if (starts(p, "</")) {
            size_t at = p->at;
            p->at += 2;
            const char *end;
            size_t end_len;
            if (!(ok = read_name(p, &end, &end_len))) {
                break;
            }
            if (end_len != name_len || memcmp(end, name, name_len) != 0) {
                ok = fail_at(p, at, "</%.*s> doesn't close <%.*s>",
                             (int)(end_len > 60 ? 60 : end_len), end,
                             (int)(name_len > 60 ? 60 : name_len), name);
                break;
            }
            skip_space(p);
            if (cur(p) != '>') {
                ok = fail_at(p, p->at, "expected '>' to end </%.*s>",
                             (int)(name_len > 60 ? 60 : name_len), name);
                break;
            }
            p->at++;
            break;
        } else if (starts(p, "<!--")) {
            if (!(ok = comment(p))) {
                break;
            }
        } else if (starts(p, "<![CDATA[")) {
            size_t at = p->at;
            p->at += 9;
            size_t start = p->at;
            while (!at_end(p) && !starts(p, "]]>")) {
                p->at++;
            }
            if (at_end(p)) {
                ok = fail_at(p, at, "this CDATA section has no closing ']]>'");
                break;
            }
            put(&text, p->s + start, p->at - start);
            p->at += 3;
        } else if (starts(p, "<?")) {
            if (!(ok = processing_instruction(p))) {
                break;
            }
        } else if (starts(p, "<!")) {
            ok = fail_at(p, p->at,
                         starts(p, "<!DOCTYPE") ? "a DOCTYPE can only come before the root element"
                                                : "unexpected '<!'");
            break;
        } else {
            flush_text(p, &text, children);
            PlumValue child;
            if (!(ok = element(p, &child))) {
                break;
            }
            plum_list_push(children, child);
        }
    }
    if (ok) {
        flush_text(p, &text, children);
    }
    plum_array_free(&text);
    return ok;
}

typedef struct Attr {
    const char *name;
    size_t len;
    size_t at;
    PlumValue value;
} Attr;

static bool element_(Parser *p, PlumValue *out) {
    size_t open = p->at++;
    const char *name;
    size_t name_len;
    if (!read_name(p, &name, &name_len)) {
        return false;
    }
    size_t scope = p->ns.len;
    PlumTable *attrs = plum_native_new_map(p->n);
    PlumValue attrs_value = plum_obj(&attrs->obj);
    PLUM_ARRAY(Attr) list = {0};
    bool ok = true, empty = false;
    /* attributes */
    for (;;) {
        bool space = skip_space(p);
        if (cur(p) == '>' || starts(p, "/>")) {
            empty = cur(p) == '/';
            p->at += empty ? 2 : 1;
            break;
        }
        if (at_end(p)) {
            ok = fail_at(p, open, "the tag <%.*s has no closing '>'",
                         (int)(name_len > 60 ? 60 : name_len), name);
            break;
        }
        if (!space) {
            ok = fail_at(p, p->at, "expected a space before the attribute");
            break;
        }
        Attr a = {NULL, 0, p->at, plum_none()};
        if (!(ok = read_name(p, &a.name, &a.len))) {
            break;
        }
        skip_space(p);
        if (cur(p) != '=') {
            ok = fail_at(p, p->at, "expected '=' after the attribute '%.*s'",
                         (int)(a.len > 60 ? 60 : a.len), a.name);
            break;
        }
        p->at++;
        skip_space(p);
        char q = cur(p);
        if (q != '"' && q != '\'') {
            ok = fail_at(p, p->at, "an attribute's value must be in quotes");
            break;
        }
        size_t vat = p->at++;
        Buf value = {0};
        while (ok && cur(p) != q) {
            char c = cur(p);
            if (at_end(p)) {
                ok = fail_at(p, vat, "this attribute value has no closing quote");
            } else if (c == '<') {
                ok = fail_at(p, p->at, "'<' can't be in an attribute value; write &lt;");
            } else if (c == '&') {
                ok = reference(p, &value);
            } else {
                /* a line break or tab in the text of a value is a space */
                plum_array_push(&value, is_space(c) ? ' ' : c);
                p->at++;
            }
        }
        if (!ok) {
            plum_array_free(&value);
            break;
        }
        p->at++;
        PlumValue key = plum_str_value(a.name, a.len);
        if (plum_table_find(attrs, key) != NULL) {
            plum_release(key);
            plum_array_free(&value);
            ok = fail_at(p, a.at, "the attribute '%.*s' is repeated",
                         (int)(a.len > 60 ? 60 : a.len), a.name);
            break;
        }
        a.value = buf_value(&value);
        plum_array_free(&value);
        plum_table_put(attrs, key, plum_retain(a.value));
        plum_array_push(&list, a);
        /* namespace declarations */
        bool default_ns = a.len == 5 && memcmp(a.name, "xmlns", 5) == 0;
        bool prefixed = a.len > 6 && memcmp(a.name, "xmlns:", 6) == 0;
        if (default_ns || prefixed) {
            const PlumString *uri = plum_as_string(a.value);
            const char *prefix = prefixed ? a.name + 6 : "";
            size_t plen = prefixed ? a.len - 6 : 0;
            bool is_xml = plen == 3 && memcmp(prefix, "xml", 3) == 0;
            bool xml_uri = uri->len == strlen(XML_NS) && memcmp(uri->chars, XML_NS, uri->len) == 0;
            if (prefixed && uri->len == 0) {
                ok = fail_at(p, a.at, "a namespace prefix can't be bound to \"\"");
            } else if ((plen == 5 && memcmp(prefix, "xmlns", 5) == 0) ||
                       (uri->len == strlen(XMLNS_NS) &&
                        memcmp(uri->chars, XMLNS_NS, uri->len) == 0)) {
                ok = fail_at(p, a.at, "the xmlns prefix and namespace are reserved");
            } else if (is_xml != xml_uri) {
                ok = fail_at(p, a.at, "the xml prefix belongs to %s, and only it does", XML_NS);
            }
            if (!ok) {
                break;
            }
            if (p->ns.len >= MAX_BINDINGS) {
                ok = fail_at(p, a.at, "more than %d namespace declarations are in scope",
                             MAX_BINDINGS);
                break;
            }
            Binding bnd = {prefix, plen, uri->len == 0 ? plum_none() : plum_retain(a.value)};
            plum_array_push(&p->ns, bnd);
        }
    }
    /* the element's namespace, and its attributes' prefixes */
    PlumValue ns = plum_none();
    if (ok) {
        const char *colon = memchr(name, ':', name_len);
        size_t plen = colon != NULL ? (size_t)(colon - name) : 0;
        PlumValue found;
        if (plen == 3 && memcmp(name, "xml", 3) == 0) {
            ns = cstr(XML_NS);
        } else if (lookup_ns(p, name, plen, &found)) {
            ns = plum_retain(found);
        } else {
            ok =
                fail_at(p, open + 1, "the namespace prefix '%.*s' isn't declared", (int)plen, name);
        }
        for (size_t i = 0; ok && i < list.len; i++) {
            const Attr *a = &list.items[i];
            const char *c = memchr(a->name, ':', a->len);
            PlumValue unused;
            if (c != NULL && !(c - a->name == 5 && memcmp(a->name, "xmlns", 5) == 0) &&
                !lookup_ns(p, a->name, (size_t)(c - a->name), &unused)) {
                ok = fail_at(p, a->at, "the namespace prefix '%.*s' isn't declared",
                             (int)(c - a->name), a->name);
            }
        }
    }
    for (size_t i = 0; i < list.len; i++) {
        plum_release(list.items[i].value);
    }
    plum_array_free(&list);
    PlumList *children = plum_list_new(0);
    PlumValue children_value = plum_obj(&children->obj);
    if (ok && !empty) {
        ok = content(p, name, name_len, open, children);
    }
    if (!ok) {
        pop_ns(p, scope);
        plum_release(ns);
        plum_release(attrs_value);
        plum_release(children_value);
        return false;
    }
    PlumTable *el = plum_native_new_map(p->n);
    plum_table_put(el, cstr("name"), plum_str_value(name, name_len));
    plum_table_put(el, cstr("ns"), ns);
    plum_table_put(el, cstr("attrs"), attrs_value);
    plum_table_put(el, cstr("children"), children_value);
    pop_ns(p, scope);
    *out = plum_obj(&el->obj);
    return true;
}

static bool element(Parser *p, PlumValue *out) {
    if (++p->depth > MAX_DEPTH) {
        return fail_at(p, p->at, "elements nest more than %d deep", MAX_DEPTH);
    }
    bool ok = element_(p, out);
    p->depth--;
    return ok;
}

static bool document(Parser *p, PlumValue *out) {
    if (starts(p, "<?xml") && is_space(p->s[p->at + 5])) {
        if (!xml_declaration(p)) {
            return false;
        }
    }
    if (!misc(p)) {
        return false;
    }
    if (starts(p, "<!DOCTYPE")) {
        if (!doctype(p) || !misc(p)) {
            return false;
        }
    }
    if (cur(p) != '<' || !name_start((unsigned char)p->s[p->at + 1])) {
        return fail_at(p, p->at,
                       at_end(p) ? "there is no root element" : "expected the root element");
    }
    if (!element(p, out)) {
        return false;
    }
    if (!misc(p)) {
        plum_release(*out);
        return false;
    }
    if (!at_end(p)) {
        plum_release(*out);
        return fail_at(p, p->at,
                       cur(p) == '<' ? "a document has one root element; this is a second"
                                     : "text can't come after the root element");
    }
    return true;
}

static bool x_parse(ARGS) {
    const PlumString *text = plum_as_string(args[0]);
    bool keep_space = argc > 1 && plum_is_bool(args[1]) && plum_as_bool(args[1]);
    if (!plum_utf8_valid(text->chars, text->len) && memchr(text->chars, '\0', text->len) == NULL) {
        return plum_native_throw(n, PLUM_ERROR_PARSE, "xml.parse: the text isn't valid UTF-8");
    }
    /* line breaks made \n (XML 1.0 section 2.11); a byte-order mark dropped */
    Buf b = {0};
    size_t from = text->len >= 3 && memcmp(text->chars, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    plum_array_reserve(&b, text->len + 1);
    for (size_t i = from; i < text->len; i++) {
        char c = text->chars[i];
        if (c == '\r') {
            c = '\n';
            if (i + 1 < text->len && text->chars[i + 1] == '\n') {
                i++;
            }
        }
        plum_array_push(&b, c);
    }
    plum_array_push(&b, '\0');
    b.len--;
    Parser p = {n, b.items, b.len, 0, 0, keep_space, {0}};
    size_t bad = bad_char_at(b.items, b.len);
    bool ok;
    if (bad < b.len) {
        ok = (unsigned char)b.items[bad] < 0x20
                 ? fail_at(&p, bad, "a control character (byte %u) can't be in XML",
                           (unsigned)(unsigned char)b.items[bad])
                 : fail_at(&p, bad, "U+FFFE and U+FFFF aren't characters XML allows");
    } else {
        ok = document(&p, result);
    }
    pop_ns(&p, 0);
    plum_array_free(&p.ns);
    plum_array_free(&b);
    return ok;
}

/* ------------------------------------------------------------------ */
/* Writing                                                             */
/* ------------------------------------------------------------------ */

/* Text escaped for an element's content (attr: for a "quoted" value). */
static void put_escaped(Buf *b, const char *s, size_t len, bool attr) {
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        switch (c) {
        case '&':
            put_str(b, "&amp;");
            break;
        case '<':
            put_str(b, "&lt;");
            break;
        case '>':
            put_str(b, "&gt;");
            break;
        case '"':
            put_str(b, attr ? "&quot;" : "\"");
            break;
        case '\n':
            put_str(b, attr ? "&#10;" : "\n");
            break;
        case '\r':
            put_str(b, "&#13;");
            break;
        case '\t':
            put_str(b, attr ? "&#9;" : "\t");
            break;
        default:
            plum_array_push(b, c);
        }
    }
}

typedef struct Writer {
    PlumNative *n;
    Buf out;
    int64_t indent;
} Writer;

static bool is_map(PlumValue v) {
    return plum_is_obj(v, PLUM_OBJ_MAP) && !plum_as_table(v)->is_set;
}

static const PlumValue *field(PlumValue el, const char *key) {
    PlumValue k = cstr(key);
    const PlumValue *v = plum_table_find(plum_as_table(el), k);
    plum_release(k);
    return v;
}

static bool check_text(Writer *w, const PlumString *s, const char *what) {
    if (!plum_utf8_valid(s->chars, s->len) && memchr(s->chars, '\0', s->len) == NULL) {
        return plum_native_throw(w->n, PLUM_ERROR_VALUE, "xml.stringify: %s isn't valid UTF-8",
                                 what);
    }
    size_t bad = bad_char_at(s->chars, s->len);
    if (bad < s->len) {
        return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                 "xml.stringify: %s holds a character XML 1.0 can't hold (a "
                                 "control character, U+FFFE or U+FFFF)",
                                 what);
    }
    return true;
}

static void newline(Writer *w, int depth) {
    plum_array_push(&w->out, '\n');
    for (int64_t i = 0; i < w->indent * depth; i++) {
        plum_array_push(&w->out, ' ');
    }
}

static bool write_node(Writer *w, PlumValue v, int depth) {
    if (depth > MAX_DEPTH) {
        return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                 "xml.stringify: elements nest more than %d deep (does one hold "
                                 "itself?)",
                                 MAX_DEPTH);
    }
    if (plum_is_obj(v, PLUM_OBJ_STRING)) {
        const PlumString *s = plum_as_string(v);
        if (!check_text(w, s, "text")) {
            return false;
        }
        put_escaped(&w->out, s->chars, s->len, false);
        return true;
    }
    if (!is_map(v)) {
        return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                 "xml.stringify: a node is an element (a map with a \"name\") or a "
                                 "str, not %s",
                                 plum_is_none(v) || plum_is_json_null(v) ? "null" : "this");
    }
    const PlumValue *name = field(v, "name");
    if (name == NULL || !plum_is_obj(*name, PLUM_OBJ_STRING)) {
        return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                 "xml.stringify: an element needs a \"name\" that is a str");
    }
    const PlumString *nm = plum_as_string(*name);
    if (!valid_name(nm->chars, nm->len)) {
        return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                 "xml.stringify: '%.*s' isn't a name XML allows",
                                 (int)(nm->len > 60 ? 60 : nm->len), nm->chars);
    }
    plum_array_push(&w->out, '<');
    put(&w->out, nm->chars, nm->len);
    const PlumValue *attrs = field(v, "attrs");
    if (attrs != NULL && !plum_is_none(*attrs) && !plum_is_json_null(*attrs)) {
        if (!is_map(*attrs)) {
            return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                     "xml.stringify: an element's \"attrs\" is a map of str");
        }
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(plum_as_table(*attrs), &pos)) != NULL) {
            if (!plum_is_obj(e->key, PLUM_OBJ_STRING) || !plum_is_obj(e->value, PLUM_OBJ_STRING)) {
                return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                         "xml.stringify: an element's \"attrs\" is a map of str");
            }
            const PlumString *k = plum_as_string(e->key), *val = plum_as_string(e->value);
            if (!valid_name(k->chars, k->len)) {
                return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                         "xml.stringify: '%.*s' isn't an attribute name XML allows",
                                         (int)(k->len > 60 ? 60 : k->len), k->chars);
            }
            if (!check_text(w, val, "an attribute value")) {
                return false;
            }
            plum_array_push(&w->out, ' ');
            put(&w->out, k->chars, k->len);
            put_str(&w->out, "=\"");
            put_escaped(&w->out, val->chars, val->len, true);
            plum_array_push(&w->out, '"');
        }
    }
    const PlumValue *children = field(v, "children");
    const PlumList *list = NULL;
    if (children != NULL && !plum_is_none(*children) && !plum_is_json_null(*children)) {
        if (!plum_is_obj(*children, PLUM_OBJ_LIST)) {
            return plum_native_throw(w->n, PLUM_ERROR_VALUE,
                                     "xml.stringify: an element's \"children\" is a list");
        }
        list = plum_as_list(*children);
    }
    if (list == NULL || list->len == 0) {
        put_str(&w->out, "/>");
        return true;
    }
    plum_array_push(&w->out, '>');
    /* indent only elements whose children are all elements: text keeps its blanks */
    bool pretty = w->indent > 0;
    for (size_t i = 0; pretty && i < list->len; i++) {
        pretty = !plum_is_obj(list->items[i], PLUM_OBJ_STRING);
    }
    for (size_t i = 0; i < list->len; i++) {
        if (pretty) {
            newline(w, depth + 1);
        }
        if (!write_node(w, list->items[i], depth + 1)) {
            return false;
        }
    }
    if (pretty) {
        newline(w, depth);
    }
    put_str(&w->out, "</");
    put(&w->out, nm->chars, nm->len);
    plum_array_push(&w->out, '>');
    return true;
}

static bool x_stringify(ARGS) {
    int64_t indent = argc > 1 && plum_is_int(args[1]) ? plum_as_int(args[1]) : 0;
    if (indent < 0 || indent > 16) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "xml.stringify: indent must be 0 to 16, not %lld",
                                 (long long)indent);
    }
    Writer w = {n, {0}, indent};
    bool ok = write_node(&w, args[0], 0);
    if (ok) {
        *result = buf_value(&w.out);
    }
    plum_array_free(&w.out);
    return ok;
}

static bool x_escape(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    Buf b = {0};
    for (size_t i = 0; i < s->len; i++) {
        char c = s->chars[i];
        switch (c) {
        case '&':
            put_str(&b, "&amp;");
            break;
        case '<':
            put_str(&b, "&lt;");
            break;
        case '>':
            put_str(&b, "&gt;");
            break;
        case '"':
            put_str(&b, "&quot;");
            break;
        case '\'':
            put_str(&b, "&apos;");
            break;
        default:
            plum_array_push(&b, c);
        }
    }
    *result = buf_value(&b);
    plum_array_free(&b);
    return true;
}

/* ------------------------------------------------------------------ */
/* Finding things in a tree                                            */
/* ------------------------------------------------------------------ */

static const PlumList *children_of(PlumValue el) {
    if (!is_map(el)) {
        return NULL;
    }
    const PlumValue *c = field(el, "children");
    return c != NULL && plum_is_obj(*c, PLUM_OBJ_LIST) ? plum_as_list(*c) : NULL;
}

/* Does element `el` have the name `want`: as written, or by its local part
 * when `want` has no prefix? An empty `want` matches every element. */
static bool named(PlumValue el, const PlumString *want) {
    if (!is_map(el)) {
        return false;
    }
    if (want->len == 0) {
        return true;
    }
    const PlumValue *name = field(el, "name");
    if (name == NULL || !plum_is_obj(*name, PLUM_OBJ_STRING)) {
        return false;
    }
    const PlumString *nm = plum_as_string(*name);
    if (nm->len == want->len && memcmp(nm->chars, want->chars, nm->len) == 0) {
        return true;
    }
    const char *colon = memchr(nm->chars, ':', nm->len);
    if (colon == NULL || memchr(want->chars, ':', want->len) != NULL) {
        return false;
    }
    size_t local = nm->len - (size_t)(colon + 1 - nm->chars);
    return local == want->len && memcmp(colon + 1, want->chars, local) == 0;
}

static bool x_children(ARGS) {
    (void)n;
    const PlumString *want =
        argc > 1 && plum_is_obj(args[1], PLUM_OBJ_STRING) ? plum_as_string(args[1]) : NULL;
    PlumString *empty = want == NULL ? plum_string_new("", 0) : NULL;
    PlumList *out = plum_list_new(0);
    const PlumList *list = children_of(args[0]);
    for (size_t i = 0; list != NULL && i < list->len; i++) {
        if (named(list->items[i], want != NULL ? want : empty)) {
            plum_list_push(out, plum_retain(list->items[i]));
        }
    }
    if (empty != NULL) {
        plum_release(plum_obj(&empty->obj));
    }
    *result = plum_obj(&out->obj);
    return true;
}

static bool x_child(ARGS) {
    (void)n;
    (void)argc;
    *result = plum_none();
    const PlumList *list = children_of(args[0]);
    for (size_t i = 0; list != NULL && i < list->len; i++) {
        if (named(list->items[i], plum_as_string(args[1]))) {
            *result = plum_retain(list->items[i]);
            break;
        }
    }
    return true;
}

static bool gather_text(PlumNative *n, PlumValue v, Buf *b, int depth) {
    if (depth > MAX_DEPTH) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "xml.text: elements nest more than %d deep",
                                 MAX_DEPTH);
    }
    if (plum_is_obj(v, PLUM_OBJ_STRING)) {
        put(b, plum_as_string(v)->chars, plum_as_string(v)->len);
        return true;
    }
    const PlumList *list = children_of(v);
    for (size_t i = 0; list != NULL && i < list->len; i++) {
        if (!gather_text(n, list->items[i], b, depth + 1)) {
            return false;
        }
    }
    return true;
}

static bool x_text(ARGS) {
    (void)argc;
    Buf b = {0};
    bool ok = gather_text(n, args[0], &b, 0);
    if (ok) {
        *result = buf_value(&b);
    }
    plum_array_free(&b);
    return ok;
}

static bool x_attr(ARGS) {
    (void)n;
    (void)argc;
    *result = plum_none();
    if (is_map(args[0])) {
        const PlumValue *attrs = field(args[0], "attrs");
        if (attrs != NULL && is_map(*attrs)) {
            const PlumValue *v = plum_table_find(plum_as_table(*attrs), args[1]);
            if (v != NULL && plum_is_obj(*v, PLUM_OBJ_STRING)) {
                *result = plum_retain(*v);
            }
        }
    }
    return true;
}

static const PlumNativeFunction functions[] = {
    {"parse", "(text: str, keep_space: bool = bad) -> Json", x_parse,
     "an XML document as its root element: a map of name, ns, attrs and children; blank text "
     "between elements is dropped unless keep_space"},
    {"stringify", "(element: Json, indent: int = 0) -> str", x_stringify,
     "an element (or text) as XML, escaped; indent puts elements that hold only elements on "
     "lines of their own"},
    {"escape", "(text: str) -> str", x_escape,
     "the text with & < > \" and ' as entities, for building XML by hand"},
    {"children", "(element: Json, name: str = \"\") -> list[Json]", x_children,
     "the child elements, or those with this name (as written, or its part after the prefix)"},
    {"child", "(element: Json, name: str) -> Json", x_child,
     "the first child element with this name, or null"},
    {"text", "(node: Json) -> str", x_text, "all the text inside an element, in order"},
    {"attr", "(element: Json, name: str) -> str?", x_attr,
     "an attribute's value, or none if the element hasn't it"},
};

const PlumNativeModule plum_module_xml = {
    "xml",     "read and write XML 1.0 with namespaces, safely: no DTDs, no entity expansion",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
