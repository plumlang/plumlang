/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The markdown module: CommonMark to HTML.
 *
 * The parsing strategy is the one the CommonMark specification describes
 * (appendix A) and its reference implementations follow: lines are fed
 * through a tree of open blocks (block quotes, lists, list items,
 * paragraphs, headings, code, HTML), then the text of paragraphs and
 * headings is parsed into inlines, with a delimiter stack for emphasis
 * and a bracket stack for links. Rendering walks the tree without
 * recursion, so deep nesting can't exhaust the stack.
 *
 * Safe by default: raw HTML (blocks and inline tags) is escaped and shown
 * as text, and links to javascript:, vbscript:, file: and data: (but for
 * images) URLs lose their target, unless the caller passes html: good.
 */
#include "stdlib/native.h"

#include "util/alloc.h"
#include "util/array.h"
#include "vm/table.h"

#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

/* Containers (block quotes and list items) nest at most this deep; a
 * marker past it is text. */
#define MAX_NESTING 100
/* A link label is at most this long (CommonMark's limit). */
#define MAX_LABEL 999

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

static void put_n(Buf *b, char c, size_t count) {
    for (size_t i = 0; i < count; i++) {
        plum_array_push(b, c);
    }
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

/* The code point at s[*i] (advancing *i), U+FFFD for a bad byte. */
static uint32_t utf8_next(const char *s, size_t len, size_t *i) {
    unsigned char c = (unsigned char)s[*i];
    size_t need = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t cp = c < 0x80 ? c : c >= 0xF0 ? c & 0x07u : c >= 0xE0 ? c & 0x0Fu : c & 0x1Fu;
    if (c >= 0x80 && need == 0) {
        (*i)++;
        return 0xFFFD;
    }
    (*i)++;
    for (size_t k = 0; k < need; k++) {
        if (*i >= len || ((unsigned char)s[*i] & 0xC0) != 0x80) {
            return 0xFFFD;
        }
        cp = (cp << 6) | ((unsigned char)s[(*i)++] & 0x3Fu);
    }
    return cp;
}

/* The code point that ends just before s[i]. */
static uint32_t utf8_before(const char *s, size_t i) {
    size_t start = i;
    while (start > 0 && i - start < 4 && ((unsigned char)s[start - 1] & 0xC0) == 0x80) {
        start--;
    }
    if (start > 0) {
        start--;
    }
    size_t at = start;
    return utf8_next(s, i, &at);
}

static bool is_ascii_punct(uint32_t c) {
    return (c >= '!' && c <= '/') || (c >= ':' && c <= '@') || (c >= '[' && c <= '`') ||
           (c >= '{' && c <= '~');
}

/* Unicode punctuation and symbols (the P and S categories), roughly: the
 * ASCII ones and the blocks that hold mostly them. */
static bool is_punct(uint32_t c) {
    return is_ascii_punct(c) ||
           (c >= 0xA1 && c <= 0xBF && c != 0xAA && c != 0xB2 && c != 0xB3 && c != 0xB5 &&
            c != 0xB9 && c != 0xBA && c != 0xBC && c != 0xBD && c != 0xBE) ||
           c == 0xD7 || c == 0xF7 || (c >= 0x2010 && c <= 0x2027) || (c >= 0x2030 && c <= 0x205E) ||
           (c >= 0x20A0 && c <= 0x20C0) || (c >= 0x2190 && c <= 0x23FF) ||
           (c >= 0x2500 && c <= 0x27BF) || (c >= 0x2E00 && c <= 0x2E5D) ||
           (c >= 0x3001 && c <= 0x3003) || (c >= 0x3008 && c <= 0x3011) ||
           (c >= 0xFF01 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20) ||
           (c >= 0xFF3B && c <= 0xFF40) || (c >= 0xFF5B && c <= 0xFF65);
}

/* Unicode whitespace: the Zs category, tab, line feed, form feed, CR. */
static bool is_unicode_space(uint32_t c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r' || c == 0xA0 ||
           c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000;
}

static bool is_space_or_tab(char c) {
    return c == ' ' || c == '\t';
}

static int lower(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static bool starts_ci(const char *s, size_t len, const char *word) {
    size_t n = strlen(word);
    if (len < n) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (lower((unsigned char)s[i]) != word[i]) {
            return false;
        }
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Entities                                                            */
/* ------------------------------------------------------------------ */

/* The names of U+00A0 to U+00FF, in order. */
static const char *const latin1[] = {
    "nbsp",   "iexcl",  "cent",   "pound",  "curren", "yen",    "brvbar", "sect",   "uml",
    "copy",   "ordf",   "laquo",  "not",    "shy",    "reg",    "macr",   "deg",    "plusmn",
    "sup2",   "sup3",   "acute",  "micro",  "para",   "middot", "cedil",  "sup1",   "ordm",
    "raquo",  "frac14", "frac12", "frac34", "iquest", "Agrave", "Aacute", "Acirc",  "Atilde",
    "Auml",   "Aring",  "AElig",  "Ccedil", "Egrave", "Eacute", "Ecirc",  "Euml",   "Igrave",
    "Iacute", "Icirc",  "Iuml",   "ETH",    "Ntilde", "Ograve", "Oacute", "Ocirc",  "Otilde",
    "Ouml",   "times",  "Oslash", "Ugrave", "Uacute", "Ucirc",  "Uuml",   "Yacute", "THORN",
    "szlig",  "agrave", "aacute", "acirc",  "atilde", "auml",   "aring",  "aelig",  "ccedil",
    "egrave", "eacute", "ecirc",  "euml",   "igrave", "iacute", "icirc",  "iuml",   "eth",
    "ntilde", "ograve", "oacute", "ocirc",  "otilde", "ouml",   "divide", "oslash", "ugrave",
    "uacute", "ucirc",  "uuml",   "yacute", "thorn",  "yuml",
};

/* The Greek letters from U+0391 and U+03B1, in order ("" for U+03A2). */
static const char *const greek[] = {
    "Alpha", "Beta",   "Gamma",   "Delta", "Epsilon", "Zeta",    "Eta",   "Theta", "Iota",
    "Kappa", "Lambda", "Mu",      "Nu",    "Xi",      "Omicron", "Pi",    "Rho",   "",
    "Sigma", "Tau",    "Upsilon", "Phi",   "Chi",     "Psi",     "Omega",
};

static const struct {
    const char *name;
    uint32_t cp, cp2;
} entities[] = {
    {"quot", 34, 0},
    {"amp", 38, 0},
    {"apos", 39, 0},
    {"lt", 60, 0},
    {"gt", 62, 0},
    {"OElig", 338, 0},
    {"oelig", 339, 0},
    {"Scaron", 352, 0},
    {"scaron", 353, 0},
    {"Yuml", 376, 0},
    {"fnof", 402, 0},
    {"circ", 710, 0},
    {"tilde", 732, 0},
    {"Dcaron", 270, 0},
    {"dcaron", 271, 0},
    {"sigmaf", 962, 0},
    {"thetasym", 977, 0},
    {"upsih", 978, 0},
    {"piv", 982, 0},
    {"ensp", 8194, 0},
    {"emsp", 8195, 0},
    {"thinsp", 8201, 0},
    {"zwnj", 8204, 0},
    {"zwj", 8205, 0},
    {"lrm", 8206, 0},
    {"rlm", 8207, 0},
    {"ndash", 8211, 0},
    {"mdash", 8212, 0},
    {"lsquo", 8216, 0},
    {"rsquo", 8217, 0},
    {"sbquo", 8218, 0},
    {"ldquo", 8220, 0},
    {"rdquo", 8221, 0},
    {"bdquo", 8222, 0},
    {"dagger", 8224, 0},
    {"Dagger", 8225, 0},
    {"bull", 8226, 0},
    {"hellip", 8230, 0},
    {"permil", 8240, 0},
    {"prime", 8242, 0},
    {"Prime", 8243, 0},
    {"lsaquo", 8249, 0},
    {"rsaquo", 8250, 0},
    {"oline", 8254, 0},
    {"frasl", 8260, 0},
    {"euro", 8364, 0},
    {"HilbertSpace", 8459, 0},
    {"image", 8465, 0},
    {"weierp", 8472, 0},
    {"real", 8476, 0},
    {"trade", 8482, 0},
    {"alefsym", 8501, 0},
    {"DifferentialD", 8518, 0},
    {"larr", 8592, 0},
    {"uarr", 8593, 0},
    {"rarr", 8594, 0},
    {"darr", 8595, 0},
    {"harr", 8596, 0},
    {"crarr", 8629, 0},
    {"lArr", 8656, 0},
    {"uArr", 8657, 0},
    {"rArr", 8658, 0},
    {"dArr", 8659, 0},
    {"hArr", 8660, 0},
    {"forall", 8704, 0},
    {"part", 8706, 0},
    {"exist", 8707, 0},
    {"empty", 8709, 0},
    {"nabla", 8711, 0},
    {"isin", 8712, 0},
    {"notin", 8713, 0},
    {"ni", 8715, 0},
    {"prod", 8719, 0},
    {"sum", 8721, 0},
    {"minus", 8722, 0},
    {"lowast", 8727, 0},
    {"radic", 8730, 0},
    {"prop", 8733, 0},
    {"infin", 8734, 0},
    {"ang", 8736, 0},
    {"and", 8743, 0},
    {"or", 8744, 0},
    {"cap", 8745, 0},
    {"cup", 8746, 0},
    {"int", 8747, 0},
    {"there4", 8756, 0},
    {"ClockwiseContourIntegral", 8754, 0},
    {"sim", 8764, 0},
    {"cong", 8773, 0},
    {"asymp", 8776, 0},
    {"ne", 8800, 0},
    {"equiv", 8801, 0},
    {"le", 8804, 0},
    {"ge", 8805, 0},
    {"ngE", 8807, 824},
    {"sub", 8834, 0},
    {"sup", 8835, 0},
    {"nsub", 8836, 0},
    {"sube", 8838, 0},
    {"supe", 8839, 0},
    {"oplus", 8853, 0},
    {"otimes", 8855, 0},
    {"perp", 8869, 0},
    {"sdot", 8901, 0},
    {"lceil", 8968, 0},
    {"rceil", 8969, 0},
    {"lfloor", 8970, 0},
    {"rfloor", 8971, 0},
    {"lang", 10216, 0},
    {"rang", 10217, 0},
    {"loz", 9674, 0},
    {"spades", 9824, 0},
    {"clubs", 9827, 0},
    {"hearts", 9829, 0},
    {"diams", 9830, 0},
    {"Tab", 9, 0},
    {"NewLine", 10, 0},
    {"excl", 33, 0},
    {"num", 35, 0},
    {"dollar", 36, 0},
    {"percnt", 37, 0},
    {"lpar", 40, 0},
    {"rpar", 41, 0},
    {"ast", 42, 0},
    {"plus", 43, 0},
    {"comma", 44, 0},
    {"period", 46, 0},
    {"sol", 47, 0},
    {"colon", 58, 0},
    {"semi", 59, 0},
    {"equals", 61, 0},
    {"quest", 63, 0},
    {"commat", 64, 0},
    {"lsqb", 91, 0},
    {"bsol", 92, 0},
    {"rsqb", 93, 0},
    {"Hat", 94, 0},
    {"lowbar", 95, 0},
    {"grave", 96, 0},
    {"lcub", 123, 0},
    {"verbar", 124, 0},
    {"rcub", 125, 0},
    {"check", 10003, 0},
    {"star", 9734, 0},
    {"starf", 9733, 0},
};

/* Decode the named entity `name` (without & and ;) into `b`. */
static bool named_entity(const char *name, size_t len, Buf *b) {
    for (size_t i = 0; i < sizeof latin1 / sizeof latin1[0]; i++) {
        if (strlen(latin1[i]) == len && memcmp(latin1[i], name, len) == 0) {
            put_utf8(b, 0xA0 + (uint32_t)i);
            return true;
        }
    }
    for (size_t i = 0; i < sizeof greek / sizeof greek[0]; i++) {
        size_t gl = strlen(greek[i]);
        if (gl == len && gl > 0 && memcmp(greek[i], name, len) == 0) {
            put_utf8(b, 0x391 + (uint32_t)i);
            return true;
        }
        if (gl == len && gl > 0 && lower(name[0]) == name[0] && lower(greek[i][0]) == name[0] &&
            memcmp(greek[i] + 1, name + 1, len - 1) == 0) {
            put_utf8(b, 0x3B1 + (uint32_t)i);
            return true;
        }
    }
    for (size_t i = 0; i < sizeof entities / sizeof entities[0]; i++) {
        if (strlen(entities[i].name) == len && memcmp(entities[i].name, name, len) == 0) {
            put_utf8(b, entities[i].cp);
            if (entities[i].cp2 != 0) {
                put_utf8(b, entities[i].cp2);
            }
            return true;
        }
    }
    return false;
}

static bool is_alnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static bool is_hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* An entity or numeric reference at s (its '&'): its length, with the
 * decoded text in `b`, or 0 if there is none to decode. */
static size_t entity(const char *s, size_t len, Buf *b) {
    if (len < 3 || s[0] != '&') {
        return 0;
    }
    if (s[1] == '#') {
        bool hex = len > 2 && (s[2] == 'x' || s[2] == 'X');
        size_t i = hex ? 3 : 2, start = i;
        uint32_t cp = 0;
        while (i < len && (hex ? is_hex(s[i]) : (s[i] >= '0' && s[i] <= '9')) &&
               i - start < (hex ? 6u : 7u)) {
            int d = s[i] <= '9' ? s[i] - '0' : lower(s[i]) - 'a' + 10;
            cp = cp * (hex ? 16 : 10) + (uint32_t)d;
            i++;
        }
        if (i == start || i >= len || s[i] != ';') {
            return 0;
        }
        if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) {
            cp = 0xFFFD;
        }
        put_utf8(b, cp);
        return i + 1;
    }
    size_t i = 1;
    while (i < len && is_alnum(s[i]) && i < 33) {
        i++;
    }
    if (i < 3 || i >= len || s[i] != ';' ||
        !((s[1] >= 'a' && s[1] <= 'z') || (s[1] >= 'A' && s[1] <= 'Z'))) {
        return 0;
    }
    return named_entity(s + 1, i - 1, b) ? i + 1 : 0;
}

static bool is_escapable(char c) {
    return c != '\0' && is_ascii_punct((unsigned char)c);
}

/* Backslash escapes and entities replaced by what they stand for. */
static void unescape(const char *s, size_t len, Buf *b) {
    for (size_t i = 0; i < len;) {
        if (s[i] == '\\' && i + 1 < len && is_escapable(s[i + 1])) {
            plum_array_push(b, s[i + 1]);
            i += 2;
        } else if (s[i] == '&') {
            size_t k = entity(s + i, len - i, b);
            if (k == 0) {
                plum_array_push(b, '&');
                k = 1;
            }
            i += k;
        } else {
            plum_array_push(b, s[i++]);
        }
    }
}

/* ------------------------------------------------------------------ */
/* The tree                                                            */
/* ------------------------------------------------------------------ */

typedef enum Kind {
    K_DOCUMENT,
    K_QUOTE,
    K_LIST,
    K_ITEM,
    K_PARAGRAPH,
    K_HEADING,
    K_THEMATIC,
    K_CODE_BLOCK,
    K_HTML_BLOCK,
    K_TEXT,
    K_SOFTBREAK,
    K_LINEBREAK,
    K_CODE,
    K_EMPH,
    K_STRONG,
    K_LINK,
    K_IMAGE,
    K_HTML_INLINE,
} Kind;

typedef struct Node {
    Kind kind;
    struct Node *parent, *first, *last, *prev, *next;
    bool open, last_line_blank, last_line_checked;
    int start_line;
    Buf content; /* a block's lines, or an inline's text */
    /* lists and items */
    bool ordered, tight;
    char marker; /* the bullet, or the delimiter after the number */
    int start, marker_offset, padding;
    /* headings */
    int level;
    /* code blocks */
    bool fenced;
    char fence_char;
    int fence_len, fence_offset;
    Buf info;
    /* HTML blocks */
    int html_type;
    /* links and images */
    Buf dest, title;
} Node;

typedef struct Ref {
    Buf dest, title;
} Ref;

typedef struct Md {
    PlumNative *n;
    bool unsafe;
    PLUM_ARRAY(Node *) nodes; /* every node made, to free them */
    PLUM_ARRAY(Ref) refs;
    PlumTable *ref_index; /* normalized label -> index in refs */
    PlumValue ref_index_value;
    Node *doc, *tip, *oldtip, *last_matched;
    /* the line being read */
    const char *line;
    size_t line_len;
    int line_number;
    size_t offset, next_nonspace, last_line_length;
    int column, next_nonspace_column, indent;
    bool indented, blank, partially_consumed_tab, all_closed;
} Md;

static Node *new_node(Md *p, Kind kind) {
    Node *node = plum_alloc(sizeof *node);
    memset(node, 0, sizeof *node);
    node->kind = kind;
    node->open = true;
    plum_array_push(&p->nodes, node);
    return node;
}

static void append_child(Node *parent, Node *child) {
    child->parent = parent;
    child->next = NULL;
    child->prev = parent->last;
    if (parent->last != NULL) {
        parent->last->next = child;
    } else {
        parent->first = child;
    }
    parent->last = child;
}

static void unlink_node(Node *node) {
    if (node->prev != NULL) {
        node->prev->next = node->next;
    } else if (node->parent != NULL) {
        node->parent->first = node->next;
    }
    if (node->next != NULL) {
        node->next->prev = node->prev;
    } else if (node->parent != NULL) {
        node->parent->last = node->prev;
    }
    node->parent = node->prev = node->next = NULL;
}

static void insert_after(Node *node, Node *sibling) {
    unlink_node(sibling);
    sibling->next = node->next;
    if (sibling->next != NULL) {
        sibling->next->prev = sibling;
    }
    sibling->prev = node;
    node->next = sibling;
    sibling->parent = node->parent;
    if (sibling->next == NULL && sibling->parent != NULL) {
        sibling->parent->last = sibling;
    }
}

static Node *text_node(Md *p, const char *s, size_t len) {
    Node *t = new_node(p, K_TEXT);
    put(&t->content, s, len);
    return t;
}

/* ------------------------------------------------------------------ */
/* Link reference definitions                                          */
/* ------------------------------------------------------------------ */

/* A label's normal form: inner text trimmed, blanks collapsed, case folded. */
static void normalize_label(const char *s, size_t len, Buf *out) {
    size_t i = 0;
    bool space = false;
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            space = out->len > 0;
            i++;
            continue;
        }
        if (space) {
            plum_array_push(out, ' ');
            space = false;
        }
        uint32_t cp = utf8_next(s, len, &i);
        if (cp < 0x80) {
            plum_array_push(out, (char)lower((int)cp));
        } else if (cp == 0xDF || cp == 0x1E9E) {
            put_str(out, "ss"); /* ß and ẞ fold to ss */
        } else {
            if ((cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) || (cp >= 0x391 && cp <= 0x3A9) ||
                (cp >= 0x410 && cp <= 0x42F)) {
                cp += 32;
            } else if (cp >= 0x400 && cp <= 0x40F) {
                cp += 80;
            } else if (cp >= 0x100 && cp <= 0x17F && cp % 2 == 0 && cp != 0x130 && cp != 0x138) {
                cp += 1;
            }
            put_utf8(out, cp);
        }
    }
}

/* A link label at s ("[...]"): its length with the brackets, or 0. */
static size_t link_label(const char *s, size_t len) {
    if (len == 0 || s[0] != '[') {
        return 0;
    }
    for (size_t i = 1; i < len && i <= MAX_LABEL + 1; i++) {
        if (s[i] == '\\' && i + 1 < len && is_escapable(s[i + 1])) {
            i++;
        } else if (s[i] == '[') {
            return 0;
        } else if (s[i] == ']') {
            return i + 1;
        }
    }
    return 0;
}

/* Blanks, at most one line break, blanks. */
static size_t spnl(const char *s, size_t len, size_t i) {
    while (i < len && is_space_or_tab(s[i])) {
        i++;
    }
    if (i < len && s[i] == '\n') {
        i++;
        while (i < len && is_space_or_tab(s[i])) {
            i++;
        }
    }
    return i;
}

/* Percent-encode what a URL can't hold as it is (as commonmark.js does). */
static void normalize_url(const char *s, size_t len, Buf *out) {
    static const char safe[] = ";/?:@&=+$,-_.!~*'()#";
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '%' && i + 2 < len && is_hex(s[i + 1]) && is_hex(s[i + 2])) {
            plum_array_push(out, '%');
        } else if (is_alnum((char)c) || (c != 0 && strchr(safe, c) != NULL)) {
            plum_array_push(out, (char)c);
        } else {
            char hex[4];
            snprintf(hex, sizeof hex, "%%%02X", c);
            put_str(out, hex);
        }
    }
}

/* A link destination at s[*i]: <...> or a run without blanks and with
 * balanced parentheses. */
static bool link_dest(const char *s, size_t len, size_t *i, Buf *out) {
    size_t at = *i;
    Buf raw = {0};
    if (at < len && s[at] == '<') {
        size_t k = at + 1;
        while (k < len && s[k] != '>' && s[k] != '<' && s[k] != '\n') {
            k += s[k] == '\\' && k + 1 < len && is_escapable(s[k + 1]) ? 2 : 1;
        }
        if (k >= len || s[k] != '>') {
            return false;
        }
        unescape(s + at + 1, k - at - 1, &raw);
        *i = k + 1;
    } else {
        size_t k = at;
        int parens = 0;
        while (k < len) {
            unsigned char c = (unsigned char)s[k];
            if (c == '\\' && k + 1 < len && is_escapable(s[k + 1])) {
                k += 2;
            } else if (c == '(') {
                if (++parens > 32) {
                    return false;
                }
                k++;
            } else if (c == ')') {
                if (parens < 1) {
                    break;
                }
                parens--;
                k++;
            } else if (c <= 0x20 || c == 0x7F) {
                break;
            } else {
                k++;
            }
        }
        if ((k == at && (k >= len || s[k] != ')')) || parens != 0) {
            return false;
        }
        unescape(s + at, k - at, &raw);
        *i = k;
    }
    normalize_url(raw.items != NULL ? raw.items : "", raw.len, out);
    plum_array_free(&raw);
    return true;
}

/* A link title at s[*i]: "...", '...' or (...). */
static bool link_title(const char *s, size_t len, size_t *i, Buf *out) {
    size_t at = *i;
    if (at >= len) {
        return false;
    }
    char open = s[at], close = open == '(' ? ')' : open;
    if (open != '"' && open != '\'' && open != '(') {
        return false;
    }
    size_t k = at + 1;
    while (k < len && s[k] != close) {
        if (s[k] == '\\' && k + 1 < len && is_escapable(s[k + 1])) {
            k += 2;
            continue;
        }
        if (open == '(' && s[k] == '(') {
            return false;
        }
        /* a blank line ends a paragraph, so a title can't hold one */
        if (s[k] == '\n') {
            size_t j = k + 1;
            while (j < len && is_space_or_tab(s[j])) {
                j++;
            }
            if (j < len && s[j] == '\n') {
                return false;
            }
        }
        k++;
    }
    if (k >= len) {
        return false;
    }
    unescape(s + at + 1, k - at - 1, out);
    *i = k + 1;
    return true;
}

static const Ref *find_ref(Md *p, const char *label, size_t len) {
    Buf norm = {0};
    normalize_label(label + 1, len - 2, &norm);
    const Ref *ref = NULL;
    if (norm.len > 0) {
        PlumValue key = plum_str_value(norm.items, norm.len);
        const PlumValue *found = plum_table_find(p->ref_index, key);
        if (found != NULL) {
            ref = &p->refs.items[plum_as_int(*found)];
        }
        plum_release(key);
    }
    plum_array_free(&norm);
    return ref;
}

/* A link reference definition at the start of s: its length, or 0. */
static size_t parse_reference(Md *p, const char *s, size_t len) {
    size_t label = link_label(s, len);
    if (label <= 2 || label >= len || s[label] != ':') {
        return 0;
    }
    size_t i = spnl(s, len, label + 1);
    Buf dest = {0}, title = {0};
    if (!link_dest(s, len, &i, &dest)) {
        plum_array_free(&dest);
        return 0;
    }
    size_t before_title = i;
    i = spnl(s, len, i);
    bool has_title = i != before_title && link_title(s, len, &i, &title);
    if (!has_title) {
        i = before_title;
        title.len = 0;
    }
    /* the rest of the line must be blank */
    size_t j = i;
    while (j < len && is_space_or_tab(s[j])) {
        j++;
    }
    if (j < len && s[j] != '\n') {
        if (!has_title) {
            plum_array_free(&dest);
            plum_array_free(&title);
            return 0;
        }
        /* drop the title: the definition may still end before it */
        title.len = 0;
        j = before_title;
        while (j < len && is_space_or_tab(s[j])) {
            j++;
        }
        if (j < len && s[j] != '\n') {
            plum_array_free(&dest);
            plum_array_free(&title);
            return 0;
        }
    }
    if (j < len) {
        j++; /* the line break */
    }
    Buf norm = {0};
    normalize_label(s + 1, label - 2, &norm);
    if (norm.len == 0) {
        plum_array_free(&norm);
        plum_array_free(&dest);
        plum_array_free(&title);
        return 0;
    }
    PlumValue key = plum_str_value(norm.items, norm.len);
    plum_array_free(&norm);
    if (plum_table_find(p->ref_index, key) == NULL) {
        Ref ref = {dest, title};
        plum_table_put(p->ref_index, key, plum_int((int64_t)p->refs.len));
        plum_array_push(&p->refs, ref);
    } else {
        plum_release(key);
        plum_array_free(&dest);
        plum_array_free(&title);
    }
    return j;
}

/* ------------------------------------------------------------------ */
/* HTML                                                                */
/* ------------------------------------------------------------------ */

static bool is_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static size_t skip_html_space(const char *s, size_t len, size_t i, bool *newline) {
    while (i < len && (is_space_or_tab(s[i]) || s[i] == '\n')) {
        if (s[i] == '\n') {
            if (*newline) {
                return i;
            }
            *newline = true;
        }
        i++;
    }
    return i;
}

/* An open tag at s ("<name attr='v'>"): its length, or 0. */
static size_t open_tag(const char *s, size_t len) {
    if (len < 3 || s[0] != '<' || !is_letter(s[1])) {
        return 0;
    }
    size_t i = 2;
    while (i < len && (is_alnum(s[i]) || s[i] == '-')) {
        i++;
    }
    for (;;) {
        bool nl = false;
        size_t ws = skip_html_space(s, len, i, &nl);
        if (ws < len && s[ws] == '>') {
            return ws + 1;
        }
        if (ws + 1 < len && s[ws] == '/' && s[ws + 1] == '>') {
            return ws + 2;
        }
        if (ws == i || ws >= len) {
            return 0;
        }
        /* an attribute */
        i = ws;
        if (!(is_letter(s[i]) || s[i] == '_' || s[i] == ':')) {
            return 0;
        }
        while (i < len &&
               (is_alnum(s[i]) || s[i] == '_' || s[i] == '.' || s[i] == ':' || s[i] == '-')) {
            i++;
        }
        bool nl2 = false;
        size_t eq = skip_html_space(s, len, i, &nl2);
        if (eq < len && s[eq] == '=') {
            bool nl3 = false;
            size_t v = skip_html_space(s, len, eq + 1, &nl3);
            if (v >= len) {
                return 0;
            }
            if (s[v] == '"' || s[v] == '\'') {
                const char *close = memchr(s + v + 1, s[v], len - v - 1);
                if (close == NULL) {
                    return 0;
                }
                i = (size_t)(close - s) + 1;
            } else {
                size_t start = v;
                while (v < len && (unsigned char)s[v] > 0x20 && strchr("\"'=<>`", s[v]) == NULL) {
                    v++;
                }
                if (v == start) {
                    return 0;
                }
                i = v;
            }
        }
    }
}

/* A closing tag at s ("</name >"): its length, or 0. */
static size_t close_tag(const char *s, size_t len) {
    if (len < 4 || s[0] != '<' || s[1] != '/' || !is_letter(s[2])) {
        return 0;
    }
    size_t i = 3;
    while (i < len && (is_alnum(s[i]) || s[i] == '-')) {
        i++;
    }
    bool nl = false;
    i = skip_html_space(s, len, i, &nl);
    return i < len && s[i] == '>' ? i + 1 : 0;
}

static size_t find(const char *s, size_t len, size_t from, const char *what) {
    size_t n = strlen(what);
    for (size_t i = from; i + n <= len; i++) {
        if (memcmp(s + i, what, n) == 0) {
            return i;
        }
    }
    return (size_t)-1;
}

/* Inline raw HTML at s: a tag, a comment, a processing instruction, a
 * declaration or a CDATA section; its length, or 0. */
static size_t html_tag(const char *s, size_t len) {
    size_t k;
    if ((k = open_tag(s, len)) > 0 || (k = close_tag(s, len)) > 0) {
        return k;
    }
    if (len >= 5 && memcmp(s, "<!--", 4) == 0) {
        if (s[4] == '>') {
            return 5;
        }
        if (len >= 6 && memcmp(s + 4, "->", 2) == 0) {
            return 6;
        }
        k = find(s, len, 4, "-->");
        return k == (size_t)-1 ? 0 : k + 3;
    }
    if (len >= 2 && memcmp(s, "<?", 2) == 0) {
        k = find(s, len, 2, "?>");
        return k == (size_t)-1 ? 0 : k + 2;
    }
    if (len >= 9 && memcmp(s, "<![CDATA[", 9) == 0) {
        k = find(s, len, 9, "]]>");
        return k == (size_t)-1 ? 0 : k + 3;
    }
    if (len >= 3 && s[0] == '<' && s[1] == '!' && is_letter(s[2])) {
        const char *close = memchr(s, '>', len);
        return close == NULL ? 0 : (size_t)(close - s) + 1;
    }
    return 0;
}

static const char *const block_tags[] = {
    "address",  "article",  "aside",    "base",       "basefont", "blockquote", "body",   "caption",
    "center",   "col",      "colgroup", "dd",         "details",  "dialog",     "dir",    "div",
    "dl",       "dt",       "fieldset", "figcaption", "figure",   "footer",     "form",   "frame",
    "frameset", "h1",       "h2",       "h3",         "h4",       "h5",         "h6",     "head",
    "header",   "hr",       "html",     "iframe",     "legend",   "li",         "link",   "main",
    "menu",     "menuitem", "nav",      "noframes",   "ol",       "optgroup",   "option", "p",
    "param",    "search",   "section",  "summary",    "table",    "tbody",      "td",     "tfoot",
    "th",       "thead",    "title",    "tr",         "track",    "ul",
};

/* Which kind of HTML block (1 to 7) starts at s, or 0. */
static int html_block_start(const char *s, size_t len, bool in_paragraph) {
    if (len < 2 || s[0] != '<') {
        return 0;
    }
    static const char *const raw[] = {"script", "pre", "textarea", "style"};
    for (size_t i = 0; i < 4; i++) {
        size_t n = strlen(raw[i]);
        if (starts_ci(s + 1, len - 1, raw[i]) &&
            (len == n + 1 || is_space_or_tab(s[n + 1]) || s[n + 1] == '>')) {
            return 1;
        }
    }
    if (len >= 4 && memcmp(s, "<!--", 4) == 0) {
        return 2;
    }
    if (s[1] == '?') {
        return 3;
    }
    if (len >= 3 && s[1] == '!' && is_letter(s[2])) {
        return 4;
    }
    if (len >= 9 && memcmp(s, "<![CDATA[", 9) == 0) {
        return 5;
    }
    size_t at = s[1] == '/' ? 2 : 1;
    for (size_t i = 0; i < sizeof block_tags / sizeof block_tags[0]; i++) {
        size_t n = strlen(block_tags[i]);
        if (starts_ci(s + at, len - at, block_tags[i])) {
            size_t e = at + n;
            if (e == len || is_space_or_tab(s[e]) || s[e] == '>' ||
                (s[e] == '/' && e + 1 < len && s[e + 1] == '>')) {
                return 6;
            }
        }
    }
    if (!in_paragraph) {
        size_t k = open_tag(s, len);
        if (k == 0) {
            k = close_tag(s, len);
        }
        if (k > 0) {
            while (k < len && is_space_or_tab(s[k])) {
                k++;
            }
            if (k == len) {
                return 7;
            }
        }
    }
    return 0;
}

/* Does the line end an HTML block of kind `type` (1 to 5)? */
static bool html_block_ends(int type, const char *s, size_t len) {
    switch (type) {
    case 1:
        for (size_t i = 0; i + 2 < len; i++) {
            if (s[i] == '<' && s[i + 1] == '/' &&
                (starts_ci(s + i + 2, len - i - 2, "script>") ||
                 starts_ci(s + i + 2, len - i - 2, "pre>") ||
                 starts_ci(s + i + 2, len - i - 2, "textarea>") ||
                 starts_ci(s + i + 2, len - i - 2, "style>"))) {
                return true;
            }
        }
        return false;
    case 2:
        return find(s, len, 0, "-->") != (size_t)-1;
    case 3:
        return find(s, len, 0, "?>") != (size_t)-1;
    case 4:
        return memchr(s, '>', len) != NULL;
    case 5:
        return find(s, len, 0, "]]>") != (size_t)-1;
    default:
        return false;
    }
}

/* ------------------------------------------------------------------ */
/* Blocks                                                              */
/* ------------------------------------------------------------------ */

static char peek_at(const Md *p, size_t i) {
    return i < p->line_len ? p->line[i] : '\0';
}

static bool accepts_lines(Kind k) {
    return k == K_PARAGRAPH || k == K_CODE_BLOCK || k == K_HTML_BLOCK;
}

static bool can_contain(Kind parent, Kind child) {
    switch (parent) {
    case K_DOCUMENT:
    case K_QUOTE:
    case K_ITEM:
        return child != K_ITEM;
    case K_LIST:
        return child == K_ITEM;
    default:
        return false;
    }
}

static void find_next_nonspace(Md *p) {
    size_t i = p->offset;
    int cols = p->column;
    char c;
    while ((c = peek_at(p, i)) != '\0') {
        if (c == ' ') {
            i++;
            cols++;
        } else if (c == '\t') {
            i++;
            cols += 4 - (cols % 4);
        } else {
            break;
        }
    }
    p->blank = i >= p->line_len;
    p->next_nonspace = i;
    p->next_nonspace_column = cols;
    p->indent = cols - p->column;
    p->indented = p->indent >= 4;
}

static void advance_next_nonspace(Md *p) {
    p->offset = p->next_nonspace;
    p->column = p->next_nonspace_column;
    p->partially_consumed_tab = false;
}

static void advance_offset(Md *p, int count, bool columns) {
    char c;
    while (count > 0 && (c = peek_at(p, p->offset)) != '\0') {
        if (c == '\t') {
            int to_tab = 4 - (p->column % 4);
            if (columns) {
                p->partially_consumed_tab = to_tab > count;
                int advance = to_tab > count ? count : to_tab;
                p->column += advance;
                p->offset += p->partially_consumed_tab ? 0 : 1;
                count -= advance;
            } else {
                p->partially_consumed_tab = false;
                p->column += to_tab;
                p->offset += 1;
                count -= 1;
            }
        } else {
            p->partially_consumed_tab = false;
            p->offset += 1;
            p->column += 1;
            count -= 1;
        }
    }
}

static void add_line(Md *p) {
    if (p->partially_consumed_tab) {
        p->offset += 1; /* skip over the tab, adding the spaces left of it */
        put_n(&p->tip->content, ' ', (size_t)(4 - (p->column % 4)));
    }
    if (p->offset < p->line_len) {
        put(&p->tip->content, p->line + p->offset, p->line_len - p->offset);
    }
    plum_array_push(&p->tip->content, '\n');
}

static bool ends_with_blank_line(Node *block) {
    while (block != NULL) {
        if (block->last_line_blank) {
            return true;
        }
        if (!block->last_line_checked && (block->kind == K_LIST || block->kind == K_ITEM)) {
            block->last_line_checked = true;
            block = block->last;
        } else {
            block->last_line_checked = true;
            break;
        }
    }
    return false;
}

static bool is_blank_text(const Buf *b) {
    for (size_t i = 0; i < b->len; i++) {
        if (!is_space_or_tab(b->items[i]) && b->items[i] != '\n') {
            return false;
        }
    }
    return true;
}

/* The link reference definitions at the start of a paragraph's text are
 * taken out of it; true if there were any. */
static bool take_references(Md *p, Node *block) {
    bool any = false;
    size_t at = 0, k;
    while (at < block->content.len && block->content.items[at] == '[' &&
           (k = parse_reference(p, block->content.items + at, block->content.len - at)) > 0) {
        at += k;
        any = true;
    }
    if (at > 0) {
        memmove(block->content.items, block->content.items + at, block->content.len - at);
        block->content.len -= at;
    }
    return any;
}

/* The length of `b` without its trailing (\n spaces)+ (and the \n before them). */
static size_t trim_blank_lines(const Buf *b) {
    size_t len = b->len;
    for (;;) {
        size_t k = len;
        while (k > 0 && b->items[k - 1] == ' ') {
            k--;
        }
        if (k > 0 && b->items[k - 1] == '\n') {
            len = k - 1;
        } else {
            return len;
        }
    }
}

static void finalize(Md *p, Node *block) {
    Node *above = block->parent;
    block->open = false;
    switch (block->kind) {
    case K_PARAGRAPH:
        if (take_references(p, block) && is_blank_text(&block->content)) {
            unlink_node(block);
        }
        break;
    case K_CODE_BLOCK:
        if (block->fenced) {
            /* the first line is the info string */
            const char *s = block->content.items != NULL ? block->content.items : "";
            const char *nl = memchr(s, '\n', block->content.len);
            size_t first = nl != NULL ? (size_t)(nl - s) : block->content.len;
            size_t a = 0, b = first;
            while (a < b && is_space_or_tab(s[a])) {
                a++;
            }
            while (b > a && is_space_or_tab(s[b - 1])) {
                b--;
            }
            unescape(s + a, b - a, &block->info);
            size_t rest = nl != NULL ? first + 1 : block->content.len;
            memmove(block->content.items, s + rest, block->content.len - rest);
            block->content.len -= rest;
        } else {
            /* trailing blank lines go, but for one line break */
            block->content.len = trim_blank_lines(&block->content);
            plum_array_push(&block->content, '\n');
        }
        break;
    case K_HTML_BLOCK:
        block->content.len = trim_blank_lines(&block->content);
        break;
    case K_LIST: {
        bool tight = true;
        for (Node *item = block->first; item != NULL && tight; item = item->next) {
            if (ends_with_blank_line(item) && item->next != NULL) {
                tight = false;
                break;
            }
            for (Node *sub = item->first; sub != NULL; sub = sub->next) {
                if (ends_with_blank_line(sub) && (item->next != NULL || sub->next != NULL)) {
                    tight = false;
                    break;
                }
            }
        }
        block->tight = tight;
        break;
    }
    default:
        break;
    }
    p->tip = above;
}

static Node *add_child(Md *p, Kind kind) {
    while (!can_contain(p->tip->kind, kind)) {
        finalize(p, p->tip);
    }
    Node *child = new_node(p, kind);
    child->start_line = p->line_number;
    append_child(p->tip, child);
    p->tip = child;
    return child;
}

static void close_unmatched_blocks(Md *p) {
    if (!p->all_closed) {
        while (p->oldtip != p->last_matched) {
            Node *parent = p->oldtip->parent;
            finalize(p, p->oldtip);
            p->oldtip = parent;
        }
        p->all_closed = true;
    }
}

static int nesting(const Node *node) {
    int depth = 0;
    for (; node != NULL; node = node->parent) {
        depth += node->kind == K_QUOTE || node->kind == K_ITEM;
    }
    return depth;
}

/* 0: no match, 1: matched a container, keep looking, 2: matched a leaf. */
typedef int (*BlockStart)(Md *p, Node *container);

static int start_quote(Md *p, Node *container) {
    if (p->indented || peek_at(p, p->next_nonspace) != '>' || nesting(container) >= MAX_NESTING) {
        return 0;
    }
    advance_next_nonspace(p);
    advance_offset(p, 1, false);
    if (is_space_or_tab(peek_at(p, p->offset))) {
        advance_offset(p, 1, true);
    }
    close_unmatched_blocks(p);
    add_child(p, K_QUOTE);
    return 1;
}

static int start_atx(Md *p, Node *container) {
    (void)container;
    const char *s = p->line + p->next_nonspace;
    size_t len = p->line_len - p->next_nonspace, level = 0;
    while (level < len && s[level] == '#') {
        level++;
    }
    if (p->indented || level == 0 || level > 6 || (level < len && !is_space_or_tab(s[level]))) {
        return 0;
    }
    advance_next_nonspace(p);
    advance_offset(p, (int)level, false);
    close_unmatched_blocks(p);
    Node *h = add_child(p, K_HEADING);
    h->level = (int)level;
    /* the text, without the closing #s */
    const char *t = p->line + p->offset;
    size_t a = 0, b = p->line_len - p->offset;
    while (a < b && is_space_or_tab(t[a])) {
        a++;
    }
    while (b > a && is_space_or_tab(t[b - 1])) {
        b--;
    }
    size_t c = b;
    while (c > a && t[c - 1] == '#') {
        c--;
    }
    if (c == a) {
        b = a; /* only #s */
    } else if (c < b && is_space_or_tab(t[c - 1])) {
        b = c;
        while (b > a && is_space_or_tab(t[b - 1])) {
            b--;
        }
    }
    put(&h->content, t + a, b - a);
    advance_offset(p, (int)(p->line_len - p->offset), false);
    return 2;
}

static int start_fence(Md *p, Node *container) {
    (void)container;
    const char *s = p->line + p->next_nonspace;
    size_t len = p->line_len - p->next_nonspace, n = 0;
    char c = len > 0 ? s[0] : '\0';
    if (p->indented || (c != '`' && c != '~')) {
        return 0;
    }
    while (n < len && s[n] == c) {
        n++;
    }
    if (n < 3 || (c == '`' && memchr(s + n, '`', len - n) != NULL)) {
        return 0;
    }
    close_unmatched_blocks(p);
    Node *code = add_child(p, K_CODE_BLOCK);
    code->fenced = true;
    code->fence_len = (int)n;
    code->fence_char = c;
    code->fence_offset = p->indent;
    advance_next_nonspace(p);
    advance_offset(p, (int)n, false);
    return 2;
}

static int start_html(Md *p, Node *container) {
    if (p->indented || peek_at(p, p->next_nonspace) != '<') {
        return 0;
    }
    bool in_paragraph = container->kind == K_PARAGRAPH ||
                        (!p->all_closed && !p->blank && p->tip->kind == K_PARAGRAPH);
    int type =
        html_block_start(p->line + p->next_nonspace, p->line_len - p->next_nonspace, in_paragraph);
    if (type == 0) {
        return 0;
    }
    close_unmatched_blocks(p);
    Node *b = add_child(p, K_HTML_BLOCK);
    b->html_type = type;
    return 2;
}

static int start_setext(Md *p, Node *container) {
    if (p->indented || container->kind != K_PARAGRAPH) {
        return 0;
    }
    const char *s = p->line + p->next_nonspace;
    size_t len = p->line_len - p->next_nonspace, n = 0;
    char c = len > 0 ? s[0] : '\0';
    if (c != '=' && c != '-') {
        return 0;
    }
    while (n < len && s[n] == c) {
        n++;
    }
    size_t k = n;
    while (k < len && is_space_or_tab(s[k])) {
        k++;
    }
    if (k != len) {
        return 0;
    }
    close_unmatched_blocks(p);
    take_references(p, container);
    if (container->content.len == 0 || is_blank_text(&container->content)) {
        return 0;
    }
    Node *h = new_node(p, K_HEADING);
    h->start_line = container->start_line;
    h->level = c == '=' ? 1 : 2;
    h->content = container->content;
    container->content = (Buf){0};
    insert_after(container, h);
    unlink_node(container);
    p->tip = h;
    advance_offset(p, (int)(p->line_len - p->offset), false);
    return 2;
}

static bool thematic_break(const char *s, size_t len) {
    char c = len > 0 ? s[0] : '\0';
    if (c != '*' && c != '-' && c != '_') {
        return false;
    }
    size_t count = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == c) {
            count++;
        } else if (!is_space_or_tab(s[i])) {
            return false;
        }
    }
    return count >= 3;
}

static int start_thematic(Md *p, Node *container) {
    (void)container;
    if (p->indented ||
        !thematic_break(p->line + p->next_nonspace, p->line_len - p->next_nonspace)) {
        return 0;
    }
    close_unmatched_blocks(p);
    add_child(p, K_THEMATIC);
    advance_offset(p, (int)(p->line_len - p->offset), false);
    return 2;
}

static int start_item(Md *p, Node *container) {
    if ((p->indented && container->kind != K_LIST) || p->indent >= 4 ||
        nesting(container) >= MAX_NESTING) {
        return 0;
    }
    const char *s = p->line + p->next_nonspace;
    size_t len = p->line_len - p->next_nonspace, mlen;
    bool ordered;
    char marker;
    int start = 0;
    if (len > 0 && (s[0] == '*' || s[0] == '+' || s[0] == '-')) {
        ordered = false;
        marker = s[0];
        mlen = 1;
    } else {
        size_t d = 0;
        while (d < len && d < 10 && s[d] >= '0' && s[d] <= '9') {
            if (d < 9) { /* a tenth digit makes it no list item */
                start = start * 10 + (s[d] - '0');
            }
            d++;
        }
        if (d == 0 || d > 9 || d >= len || (s[d] != '.' && s[d] != ')') ||
            (container->kind == K_PARAGRAPH && start != 1)) {
            return 0;
        }
        ordered = true;
        marker = s[d];
        mlen = d + 1;
    }
    if (mlen < len && !is_space_or_tab(s[mlen])) {
        return 0;
    }
    if (container->kind == K_PARAGRAPH) {
        size_t k = mlen;
        while (k < len && is_space_or_tab(s[k])) {
            k++;
        }
        if (k == len) {
            return 0; /* an empty item can't interrupt a paragraph */
        }
    }
    int marker_offset = p->indent;
    advance_next_nonspace(p);
    advance_offset(p, (int)mlen, true);
    int spaces_col = p->column;
    size_t spaces_offset = p->offset;
    do {
        advance_offset(p, 1, true);
    } while (p->column - spaces_col < 5 && is_space_or_tab(peek_at(p, p->offset)));
    bool blank_item = p->offset >= p->line_len;
    int spaces = p->column - spaces_col;
    int padding;
    if (spaces >= 5 || spaces < 1 || blank_item) {
        padding = (int)mlen + 1;
        p->column = spaces_col;
        p->offset = spaces_offset;
        p->partially_consumed_tab = false;
        if (is_space_or_tab(peek_at(p, p->offset))) {
            advance_offset(p, 1, true);
        }
    } else {
        padding = (int)mlen + spaces;
    }
    close_unmatched_blocks(p);
    if (p->tip->kind != K_LIST || p->tip->ordered != ordered || p->tip->marker != marker) {
        Node *list = add_child(p, K_LIST);
        list->ordered = ordered;
        list->marker = marker;
        list->start = start;
        list->tight = true;
    }
    Node *item = add_child(p, K_ITEM);
    item->ordered = ordered;
    item->marker = marker;
    item->marker_offset = marker_offset;
    item->padding = padding;
    return 1;
}

static int start_indented_code(Md *p, Node *container) {
    (void)container;
    if (!p->indented || p->tip->kind == K_PARAGRAPH || p->blank) {
        return 0;
    }
    advance_offset(p, 4, true);
    close_unmatched_blocks(p);
    add_child(p, K_CODE_BLOCK);
    return 2;
}

static const BlockStart block_starts[] = {
    start_quote,  start_atx,      start_fence, start_html,
    start_setext, start_thematic, start_item,  start_indented_code,
};

/* 0: matched, 1: didn't, 2: the line is used up (a closing fence). */
static int continue_block(Md *p, Node *c) {
    switch (c->kind) {
    case K_QUOTE:
        if (!p->indented && peek_at(p, p->next_nonspace) == '>') {
            advance_next_nonspace(p);
            advance_offset(p, 1, false);
            if (is_space_or_tab(peek_at(p, p->offset))) {
                advance_offset(p, 1, true);
            }
            return 0;
        }
        return 1;
    case K_ITEM:
        if (p->blank) {
            if (c->first == NULL) {
                return 1; /* a blank line after an empty item ends it */
            }
            advance_next_nonspace(p);
        } else if (p->indent >= c->marker_offset + c->padding) {
            advance_offset(p, c->marker_offset + c->padding, true);
        } else {
            return 1;
        }
        return 0;
    case K_HEADING:
    case K_THEMATIC:
        return 1;
    case K_CODE_BLOCK:
        if (c->fenced) {
            const char *s = p->line + p->next_nonspace;
            size_t len = p->line_len - p->next_nonspace, n = 0;
            if (p->indent <= 3 && len > 0 && s[0] == c->fence_char) {
                while (n < len && s[n] == c->fence_char) {
                    n++;
                }
                size_t k = n;
                while (k < len && is_space_or_tab(s[k])) {
                    k++;
                }
                if (n >= (size_t)c->fence_len && k == len) {
                    p->last_line_length = p->line_len;
                    finalize(p, c);
                    return 2;
                }
            }
            for (int i = c->fence_offset; i > 0 && is_space_or_tab(peek_at(p, p->offset)); i--) {
                advance_offset(p, 1, true);
            }
        } else if (p->indent >= 4) {
            advance_offset(p, 4, true);
        } else if (p->blank) {
            advance_next_nonspace(p);
        } else {
            return 1;
        }
        return 0;
    case K_HTML_BLOCK:
        return p->blank && (c->html_type == 6 || c->html_type == 7) ? 1 : 0;
    case K_PARAGRAPH:
        return p->blank ? 1 : 0;
    default:
        return 0;
    }
}

static bool maybe_special(char c) {
    return c == '#' || c == '`' || c == '~' || c == '*' || c == '+' || c == '_' || c == '=' ||
           c == '<' || c == '>' || c == '-' || (c >= '0' && c <= '9');
}

static void incorporate_line(Md *p, const char *line, size_t len) {
    Node *container = p->doc;
    p->oldtip = p->tip;
    p->offset = 0;
    p->column = 0;
    p->blank = false;
    p->partially_consumed_tab = false;
    p->line = line;
    p->line_len = len;
    p->line_number++;

    /* which open blocks does the line continue? */
    Node *last;
    while ((last = container->last) != NULL && last->open) {
        container = last;
        find_next_nonspace(p);
        int r = continue_block(p, container);
        if (r == 2) {
            return;
        }
        if (r == 1) {
            container = container->parent;
            break;
        }
    }
    p->all_closed = container == p->oldtip;
    p->last_matched = container;

    /* new blocks */
    bool matched_leaf = container->kind != K_PARAGRAPH && accepts_lines(container->kind);
    while (!matched_leaf) {
        find_next_nonspace(p);
        if (!p->indented && !maybe_special(peek_at(p, p->next_nonspace))) {
            advance_next_nonspace(p);
            break;
        }
        size_t i = 0;
        int r = 0;
        for (; i < sizeof block_starts / sizeof block_starts[0]; i++) {
            r = block_starts[i](p, container);
            if (r != 0) {
                break;
            }
        }
        if (r == 0) {
            advance_next_nonspace(p);
            break;
        }
        container = p->tip;
        if (r == 2) {
            matched_leaf = true;
        }
    }

    /* what is left is text */
    if (!p->all_closed && !p->blank && p->tip->kind == K_PARAGRAPH) {
        add_line(p); /* a lazy continuation line */
    } else {
        close_unmatched_blocks(p);
        if (p->blank && container->last != NULL) {
            container->last->last_line_blank = true;
        }
        Kind t = container->kind;
        bool last_line_blank =
            p->blank &&
            !(t == K_QUOTE || (t == K_CODE_BLOCK && container->fenced) ||
              (t == K_ITEM && container->first == NULL && container->start_line == p->line_number));
        for (Node *c = container; c != NULL; c = c->parent) {
            c->last_line_blank = last_line_blank;
        }
        if (accepts_lines(t)) {
            add_line(p);
            if (t == K_HTML_BLOCK && container->html_type >= 1 && container->html_type <= 5 &&
                html_block_ends(container->html_type, p->line + p->offset,
                                p->line_len - p->offset)) {
                p->last_line_length = len;
                finalize(p, container);
            }
        } else if (p->offset < len && !p->blank) {
            add_child(p, K_PARAGRAPH);
            advance_next_nonspace(p);
            add_line(p);
        }
    }
    p->last_line_length = len;
}

/* ------------------------------------------------------------------ */
/* Inlines                                                             */
/* ------------------------------------------------------------------ */

typedef struct Delim {
    char c;
    int count, orig;
    Node *node;
    struct Delim *prev, *next;
    bool can_open, can_close;
} Delim;

typedef struct Bracket {
    Node *node;
    struct Bracket *prev;
    Delim *prev_delim;
    size_t index;
    bool image, active, bracket_after;
} Bracket;

typedef struct Inl {
    Md *p;
    const char *s;
    size_t len, at;
    Delim *delims;
    Bracket *brackets;
    /* for code spans: where the last run of each length of backticks starts */
    size_t *ticks_last;
    bool ticks_scanned;
} Inl;

#define MAX_TICKS 256

static void add_text(Inl *in, Node *block, const char *s, size_t len) {
    append_child(block, text_node(in->p, s, len));
}

static void remove_delim(Inl *in, Delim *d) {
    if (d->prev != NULL) {
        d->prev->next = d->next;
    }
    if (d->next != NULL) {
        d->next->prev = d->prev;
    } else {
        in->delims = d->prev;
    }
    plum_free(d);
}

static void process_emphasis(Inl *in, Delim *bottom) {
    Delim *openers_bottom[12];
    for (int i = 0; i < 12; i++) {
        openers_bottom[i] = bottom;
    }
    Delim *closer = in->delims;
    while (closer != NULL && closer->prev != bottom) {
        closer = closer->prev;
    }
    while (closer != NULL) {
        if (!closer->can_close) {
            closer = closer->next;
            continue;
        }
        int index = (closer->c == '_' ? 0 : 6) + (closer->can_open ? 3 : 0) + closer->orig % 3;
        Delim *opener = closer->prev;
        bool found = false;
        while (opener != NULL && opener != bottom && opener != openers_bottom[index]) {
            bool odd = (closer->can_open || opener->can_close) && closer->orig % 3 != 0 &&
                       (opener->orig + closer->orig) % 3 == 0;
            if (opener->c == closer->c && opener->can_open && !odd) {
                found = true;
                break;
            }
            opener = opener->prev;
        }
        Delim *old_closer = closer;
        if (found) {
            int use = closer->count >= 2 && opener->count >= 2 ? 2 : 1;
            Node *o = opener->node, *c = closer->node;
            opener->count -= use;
            closer->count -= use;
            o->content.len -= (size_t)use;
            c->content.len -= (size_t)use;
            Node *emph = new_node(in->p, use == 1 ? K_EMPH : K_STRONG);
            for (Node *t = o->next; t != NULL && t != c;) {
                Node *next = t->next;
                unlink_node(t);
                append_child(emph, t);
                t = next;
            }
            insert_after(o, emph);
            /* the delimiters between them are spent */
            while (closer->prev != opener) {
                remove_delim(in, closer->prev);
            }
            if (opener->count == 0) {
                unlink_node(o);
                remove_delim(in, opener);
            }
            if (closer->count == 0) {
                unlink_node(c);
                Delim *next = closer->next;
                remove_delim(in, closer);
                closer = next;
            }
        } else {
            closer = closer->next;
            openers_bottom[index] = old_closer->prev;
            if (!old_closer->can_open) {
                remove_delim(in, old_closer);
            }
        }
    }
    while (in->delims != NULL && in->delims != bottom) {
        remove_delim(in, in->delims);
    }
}

static void parse_delims(Inl *in, Node *block, char c) {
    size_t start = in->at;
    while (in->at < in->len && in->s[in->at] == c) {
        in->at++;
    }
    int count = (int)(in->at - start);
    uint32_t before = start == 0 ? '\n' : utf8_before(in->s, start);
    size_t k = in->at;
    uint32_t after = in->at >= in->len ? '\n' : utf8_next(in->s, in->len, &k);
    bool after_space = is_unicode_space(after), after_punct = is_punct(after);
    bool before_space = is_unicode_space(before), before_punct = is_punct(before);
    bool left = !after_space && (!after_punct || before_space || before_punct);
    bool right = !before_space && (!before_punct || after_space || after_punct);
    bool can_open, can_close;
    if (c == '_') {
        can_open = left && (!right || before_punct);
        can_close = right && (!left || after_punct);
    } else {
        can_open = left;
        can_close = right;
    }
    Node *t = text_node(in->p, in->s + start, (size_t)count);
    append_child(block, t);
    if (can_open || can_close) {
        Delim *d = plum_alloc(sizeof *d);
        *d = (Delim){c, count, count, t, in->delims, NULL, can_open, can_close};
        if (d->prev != NULL) {
            d->prev->next = d;
        }
        in->delims = d;
    }
}

static void add_bracket(Inl *in, Node *node, size_t index, bool image) {
    if (in->brackets != NULL) {
        in->brackets->bracket_after = true;
    }
    Bracket *b = plum_alloc(sizeof *b);
    *b = (Bracket){node, in->brackets, in->delims, index, image, true, false};
    in->brackets = b;
}

static void remove_bracket(Inl *in) {
    Bracket *b = in->brackets;
    in->brackets = b->prev;
    plum_free(b);
}

static void close_bracket(Inl *in, Node *block) {
    in->at++;
    size_t start = in->at;
    Bracket *opener = in->brackets;
    if (opener == NULL) {
        add_text(in, block, "]", 1);
        return;
    }
    if (!opener->active) {
        add_text(in, block, "]", 1);
        remove_bracket(in);
        return;
    }
    bool image = opener->image, matched = false;
    Buf dest = {0}, title = {0};
    size_t save = in->at;
    /* an inline link: (dest "title") */
    if (in->at < in->len && in->s[in->at] == '(') {
        size_t i = spnl(in->s, in->len, in->at + 1);
        if (link_dest(in->s, in->len, &i, &dest)) {
            size_t before_title = i;
            i = spnl(in->s, in->len, i);
            if (i > before_title && !link_title(in->s, in->len, &i, &title)) {
                title.len = 0;
            }
            i = spnl(in->s, in->len, i);
            if (i < in->len && in->s[i] == ')') {
                in->at = i + 1;
                matched = true;
            }
        }
        if (!matched) {
            dest.len = 0;
            title.len = 0;
            in->at = save;
        }
    }
    if (!matched) {
        /* a reference: [text][label], [label][] or [label] */
        size_t n = link_label(in->s + in->at, in->len - in->at);
        const char *label = NULL;
        size_t label_len = 0;
        if (n > 2) {
            label = in->s + in->at;
            label_len = n;
        } else if (!opener->bracket_after) {
            label = in->s + opener->index;
            label_len = start - opener->index;
            if (image) {
                label++; /* past the '!' */
                label_len--;
            }
        }
        if (n > 0) {
            in->at += n;
        }
        const Ref *ref =
            label != NULL && label_len <= MAX_LABEL + 2 ? find_ref(in->p, label, label_len) : NULL;
        if (ref != NULL) {
            put(&dest, ref->dest.items, ref->dest.len);
            put(&title, ref->title.items, ref->title.len);
            matched = true;
        } else {
            in->at = save;
        }
    }
    if (!matched) {
        plum_array_free(&dest);
        plum_array_free(&title);
        remove_bracket(in);
        in->at = start;
        add_text(in, block, "]", 1);
        return;
    }
    Node *link = new_node(in->p, image ? K_IMAGE : K_LINK);
    link->dest = dest;
    link->title = title;
    for (Node *t = opener->node->next; t != NULL;) {
        Node *next = t->next;
        unlink_node(t);
        append_child(link, t);
        t = next;
    }
    append_child(block, link);
    process_emphasis(in, opener->prev_delim);
    Node *opener_node = opener->node;
    remove_bracket(in);
    unlink_node(opener_node);
    if (!image) {
        /* no links in links */
        for (Bracket *b = in->brackets; b != NULL; b = b->prev) {
            if (!b->image) {
                b->active = false;
            }
        }
    }
}

/* Does a run of exactly `count` backticks start after `from`? */
static bool ticks_ahead(Inl *in, size_t from, size_t count) {
    if (!in->ticks_scanned) {
        in->ticks_last = plum_alloc(sizeof(size_t) * (MAX_TICKS + 1));
        for (size_t i = 0; i <= MAX_TICKS; i++) {
            in->ticks_last[i] = 0;
        }
        for (size_t i = from; i < in->len;) {
            if (in->s[i] != '`') {
                i++;
                continue;
            }
            size_t s = i;
            while (i < in->len && in->s[i] == '`') {
                i++;
            }
            size_t run = i - s;
            in->ticks_last[run > MAX_TICKS ? MAX_TICKS : run] = s + 1; /* + 1: 0 is none */
        }
        in->ticks_scanned = true;
    }
    return count >= MAX_TICKS || in->ticks_last[count] > from;
}

static void code_span(Inl *in, Node *block) {
    size_t start = in->at;
    while (in->at < in->len && in->s[in->at] == '`') {
        in->at++;
    }
    size_t count = in->at - start, after = in->at;
    if (ticks_ahead(in, after, count)) {
        for (size_t i = after; i < in->len;) {
            if (in->s[i] != '`') {
                i++;
                continue;
            }
            size_t s = i;
            while (i < in->len && in->s[i] == '`') {
                i++;
            }
            if (i - s == count) {
                Node *code = new_node(in->p, K_CODE);
                for (size_t k = after; k < s; k++) {
                    plum_array_push(&code->content, in->s[k] == '\n' ? ' ' : in->s[k]);
                }
                Buf *b = &code->content;
                bool all_space = true;
                for (size_t k = 0; k < b->len && all_space; k++) {
                    all_space = b->items[k] == ' ';
                }
                if (b->len >= 2 && !all_space && b->items[0] == ' ' &&
                    b->items[b->len - 1] == ' ') {
                    memmove(b->items, b->items + 1, b->len - 2);
                    b->len -= 2;
                }
                append_child(block, code);
                in->at = i;
                return;
            }
        }
    }
    add_text(in, block, in->s + start, count);
}

static bool email_char(char c) {
    return is_alnum(c) || (c != '\0' && strchr(".!#$%&'*+/=?^_`{|}~-", c) != NULL);
}

/* <scheme:...> or <user@host>: its length, or 0. */
static size_t autolink(const char *s, size_t len, bool *email) {
    if (len < 3 || s[0] != '<') {
        return 0;
    }
    /* a URI */
    size_t i = 1;
    if (is_letter(s[1])) {
        while (i < len && (is_alnum(s[i]) || s[i] == '+' || s[i] == '.' || s[i] == '-')) {
            i++;
        }
        if (i - 1 >= 2 && i - 1 <= 32 && i < len && s[i] == ':') {
            i++;
            while (i < len && (unsigned char)s[i] > 0x20 && s[i] != '<' && s[i] != '>') {
                i++;
            }
            if (i < len && s[i] == '>') {
                *email = false;
                return i + 1;
            }
        }
    }
    /* an email address */
    i = 1;
    while (i < len && email_char(s[i])) {
        i++;
    }
    if (i == 1 || i >= len || s[i] != '@') {
        return 0;
    }
    i++;
    for (;;) {
        size_t label = i;
        while (i < len && (is_alnum(s[i]) || s[i] == '-') && i - label < 63) {
            i++;
        }
        if (i == label || s[label] == '-' || s[i - 1] == '-') {
            return 0;
        }
        if (i < len && s[i] == '.') {
            i++;
            continue;
        }
        break;
    }
    if (i < len && s[i] == '>') {
        *email = true;
        return i + 1;
    }
    return 0;
}

static bool special_char(char c) {
    return c == '\n' || c == '`' || c == '[' || c == ']' || c == '\\' || c == '!' || c == '<' ||
           c == '&' || c == '*' || c == '_';
}

static void parse_inlines(Md *p, Node *block) {
    /* the text, trimmed */
    const char *s = block->content.items != NULL ? block->content.items : "";
    size_t a = 0, b = block->content.len;
    while (a < b && (is_space_or_tab(s[a]) || s[a] == '\n')) {
        a++;
    }
    while (b > a && (is_space_or_tab(s[b - 1]) || s[b - 1] == '\n')) {
        b--;
    }
    Inl in = {p, s + a, b - a, 0, NULL, NULL, NULL, false};
    while (in.at < in.len) {
        char c = in.s[in.at];
        switch (c) {
        case '\n': {
            in.at++;
            Node *last = block->last;
            bool hard = false;
            if (last != NULL && last->kind == K_TEXT && last->content.len > 0 &&
                last->content.items[last->content.len - 1] == ' ') {
                hard = last->content.len >= 2 && last->content.items[last->content.len - 2] == ' ';
                while (last->content.len > 0 && last->content.items[last->content.len - 1] == ' ') {
                    last->content.len--;
                }
            }
            append_child(block, new_node(p, hard ? K_LINEBREAK : K_SOFTBREAK));
            while (in.at < in.len && is_space_or_tab(in.s[in.at])) {
                in.at++;
            }
            break;
        }
        case '\\':
            in.at++;
            if (in.at < in.len && in.s[in.at] == '\n') {
                in.at++;
                append_child(block, new_node(p, K_LINEBREAK));
                while (in.at < in.len && is_space_or_tab(in.s[in.at])) {
                    in.at++;
                }
            } else if (in.at < in.len && is_escapable(in.s[in.at])) {
                add_text(&in, block, in.s + in.at, 1);
                in.at++;
            } else {
                add_text(&in, block, "\\", 1);
            }
            break;
        case '`':
            code_span(&in, block);
            break;
        case '*':
        case '_':
            parse_delims(&in, block, c);
            break;
        case '[': {
            Node *t = text_node(p, "[", 1);
            append_child(block, t);
            add_bracket(&in, t, in.at, false);
            in.at++;
            break;
        }
        case '!':
            if (in.at + 1 < in.len && in.s[in.at + 1] == '[') {
                Node *t = text_node(p, "![", 2);
                append_child(block, t);
                add_bracket(&in, t, in.at, true);
                in.at += 2;
            } else {
                add_text(&in, block, "!", 1);
                in.at++;
            }
            break;
        case ']':
            close_bracket(&in, block);
            break;
        case '<': {
            bool email = false;
            size_t k = autolink(in.s + in.at, in.len - in.at, &email);
            if (k > 0) {
                Node *link = new_node(p, K_LINK);
                if (email) {
                    put_str(&link->dest, "mailto:");
                }
                normalize_url(in.s + in.at + 1, k - 2, &link->dest);
                append_child(link, text_node(p, in.s + in.at + 1, k - 2));
                append_child(block, link);
                in.at += k;
            } else if ((k = html_tag(in.s + in.at, in.len - in.at)) > 0) {
                Node *h = new_node(p, K_HTML_INLINE);
                put(&h->content, in.s + in.at, k);
                append_child(block, h);
                in.at += k;
            } else {
                add_text(&in, block, "<", 1);
                in.at++;
            }
            break;
        }
        case '&': {
            Buf decoded = {0};
            size_t k = entity(in.s + in.at, in.len - in.at, &decoded);
            if (k > 0) {
                add_text(&in, block, decoded.items, decoded.len);
                in.at += k;
            } else {
                add_text(&in, block, "&", 1);
                in.at++;
            }
            plum_array_free(&decoded);
            break;
        }
        default: {
            size_t start = in.at;
            while (in.at < in.len && !special_char(in.s[in.at])) {
                in.at++;
            }
            add_text(&in, block, in.s + start, in.at - start);
        }
        }
    }
    process_emphasis(&in, NULL);
    while (in.brackets != NULL) {
        remove_bracket(&in);
    }
    plum_free(in.ticks_last);
}

/* ------------------------------------------------------------------ */
/* HTML output                                                         */
/* ------------------------------------------------------------------ */

static void escape_html(Buf *b, const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        switch (s[i]) {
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
            put_str(b, "&quot;");
            break;
        default:
            plum_array_push(b, s[i]);
        }
    }
}

static void cr(Buf *b) {
    if (b->len > 0 && b->items[b->len - 1] != '\n') {
        plum_array_push(b, '\n');
    }
}

/* Is a URL one a safe page shouldn't link to (javascript: and the like)? */
static bool unsafe_url(const Buf *url) {
    const char *s = url->items != NULL ? url->items : "";
    size_t len = url->len;
    if (starts_ci(s, len, "data:")) {
        return !(starts_ci(s + 5, len - 5, "image/png") || starts_ci(s + 5, len - 5, "image/gif") ||
                 starts_ci(s + 5, len - 5, "image/jpeg") ||
                 starts_ci(s + 5, len - 5, "image/webp"));
    }
    return starts_ci(s, len, "javascript:") || starts_ci(s, len, "vbscript:") ||
           starts_ci(s, len, "file:");
}

static bool is_container(Kind k) {
    return k == K_DOCUMENT || k == K_QUOTE || k == K_LIST || k == K_ITEM || k == K_PARAGRAPH ||
           k == K_HEADING || k == K_EMPH || k == K_STRONG || k == K_LINK || k == K_IMAGE;
}

static void render(Md *p, Node *root, Buf *out) {
    Node *node = root;
    bool entering = true;
    int alt = 0; /* inside an image: only the text, for its alt */
    while (node != NULL) {
        Node *cur = node;
        bool enter = entering;
        /* the next step of the walk */
        if (enter && is_container(cur->kind) && cur->first != NULL) {
            node = cur->first;
            entering = true;
        } else if (enter && is_container(cur->kind)) {
            entering = false;
        } else if (cur == root) {
            node = NULL;
        } else if (cur->next == NULL) {
            node = cur->parent;
            entering = false;
        } else {
            node = cur->next;
            entering = true;
        }
        if (alt > 0 && cur->kind != K_IMAGE) {
            if (cur->kind == K_TEXT || cur->kind == K_CODE || cur->kind == K_HTML_INLINE) {
                escape_html(out, cur->content.items, cur->content.len);
            } else if (cur->kind == K_SOFTBREAK || cur->kind == K_LINEBREAK) {
                plum_array_push(out, '\n');
            }
            continue;
        }
        bool tight = cur->parent != NULL && cur->parent->parent != NULL &&
                     cur->parent->parent->kind == K_LIST && cur->parent->parent->tight;
        char tmp[32];
        switch (cur->kind) {
        case K_DOCUMENT:
            break;
        case K_TEXT:
            escape_html(out, cur->content.items, cur->content.len);
            break;
        case K_SOFTBREAK:
            plum_array_push(out, '\n');
            break;
        case K_LINEBREAK:
            put_str(out, "<br />\n");
            break;
        case K_CODE:
            put_str(out, "<code>");
            escape_html(out, cur->content.items, cur->content.len);
            put_str(out, "</code>");
            break;
        case K_HTML_INLINE:
            if (p->unsafe) {
                put(out, cur->content.items, cur->content.len);
            } else {
                escape_html(out, cur->content.items, cur->content.len);
            }
            break;
        case K_EMPH:
            put_str(out, enter ? "<em>" : "</em>");
            break;
        case K_STRONG:
            put_str(out, enter ? "<strong>" : "</strong>");
            break;
        case K_LINK:
            if (enter) {
                put_str(out, "<a href=\"");
                if (p->unsafe || !unsafe_url(&cur->dest)) {
                    escape_html(out, cur->dest.items, cur->dest.len);
                }
                plum_array_push(out, '"');
                if (cur->title.len > 0) {
                    put_str(out, " title=\"");
                    escape_html(out, cur->title.items, cur->title.len);
                    plum_array_push(out, '"');
                }
                plum_array_push(out, '>');
            } else {
                put_str(out, "</a>");
            }
            break;
        case K_IMAGE:
            if (enter) {
                if (alt++ == 0) {
                    put_str(out, "<img src=\"");
                    if (p->unsafe || !unsafe_url(&cur->dest)) {
                        escape_html(out, cur->dest.items, cur->dest.len);
                    }
                    put_str(out, "\" alt=\"");
                }
            } else if (--alt == 0) {
                if (cur->title.len > 0) {
                    put_str(out, "\" title=\"");
                    escape_html(out, cur->title.items, cur->title.len);
                }
                put_str(out, "\" />");
            }
            break;
        case K_PARAGRAPH:
            if (!tight) {
                if (enter) {
                    cr(out);
                    put_str(out, "<p>");
                } else {
                    put_str(out, "</p>");
                    cr(out);
                }
            }
            break;
        case K_HEADING:
            snprintf(tmp, sizeof tmp, enter ? "<h%d>" : "</h%d>", cur->level);
            if (enter) {
                cr(out);
            }
            put_str(out, tmp);
            if (!enter) {
                cr(out);
            }
            break;
        case K_THEMATIC:
            cr(out);
            put_str(out, "<hr />");
            cr(out);
            break;
        case K_CODE_BLOCK: {
            cr(out);
            put_str(out, "<pre><code");
            if (cur->info.len > 0) {
                size_t w = 0;
                while (w < cur->info.len && !is_space_or_tab(cur->info.items[w]) &&
                       cur->info.items[w] != '\n') {
                    w++;
                }
                put_str(out, " class=\"language-");
                escape_html(out, cur->info.items, w);
                plum_array_push(out, '"');
            }
            plum_array_push(out, '>');
            escape_html(out, cur->content.items, cur->content.len);
            put_str(out, "</code></pre>");
            cr(out);
            break;
        }
        case K_HTML_BLOCK:
            cr(out);
            if (p->unsafe) {
                put(out, cur->content.items, cur->content.len);
            } else {
                escape_html(out, cur->content.items, cur->content.len);
            }
            cr(out);
            break;
        case K_QUOTE:
            cr(out);
            put_str(out, enter ? "<blockquote>" : "</blockquote>");
            cr(out);
            break;
        case K_LIST:
            cr(out);
            if (enter && cur->ordered && cur->start != 1) {
                snprintf(tmp, sizeof tmp, "<ol start=\"%d\">", cur->start);
                put_str(out, tmp);
            } else {
                put_str(out, enter ? (cur->ordered ? "<ol>" : "<ul>")
                                   : (cur->ordered ? "</ol>" : "</ul>"));
            }
            cr(out);
            break;
        case K_ITEM:
            if (enter) {
                put_str(out, "<li>");
            } else {
                put_str(out, "</li>");
                cr(out);
            }
            break;
        }
    }
}

/* ------------------------------------------------------------------ */
/* to_html                                                             */
/* ------------------------------------------------------------------ */

static void md_free(Md *p) {
    for (size_t i = 0; i < p->nodes.len; i++) {
        Node *node = p->nodes.items[i];
        plum_array_free(&node->content);
        plum_array_free(&node->info);
        plum_array_free(&node->dest);
        plum_array_free(&node->title);
        plum_free(node);
    }
    plum_array_free(&p->nodes);
    for (size_t i = 0; i < p->refs.len; i++) {
        plum_array_free(&p->refs.items[i].dest);
        plum_array_free(&p->refs.items[i].title);
    }
    plum_array_free(&p->refs);
    plum_release(p->ref_index_value);
}

static bool m_to_html(ARGS) {
    const PlumString *text = plum_as_string(args[0]);
    Md p;
    memset(&p, 0, sizeof p);
    p.n = n;
    p.unsafe = argc > 1 && plum_is_bool(args[1]) && plum_as_bool(args[1]);
    p.ref_index = plum_native_new_map(n);
    p.ref_index_value = plum_obj(&p.ref_index->obj);
    p.doc = new_node(&p, K_DOCUMENT);
    p.tip = p.doc;
    p.oldtip = p.doc;
    /* a zero byte is U+FFFD (the specification says so) */
    Buf src = {0};
    for (size_t i = 0; i < text->len; i++) {
        if (text->chars[i] == '\0') {
            put_str(&src, "\xEF\xBF\xBD");
        } else {
            plum_array_push(&src, text->chars[i]);
        }
    }
    const char *s = src.items != NULL ? src.items : "";
    for (size_t at = 0; at < src.len;) {
        size_t end = at;
        while (end < src.len && s[end] != '\n' && s[end] != '\r') {
            end++;
        }
        incorporate_line(&p, s + at, end - at);
        if (end < src.len && s[end] == '\r' && end + 1 < src.len && s[end + 1] == '\n') {
            end++;
        }
        at = end + 1;
    }
    while (p.tip != NULL) {
        finalize(&p, p.tip);
    }
    /* inlines, in every paragraph and heading */
    size_t count = p.nodes.len;
    for (size_t i = 0; i < count; i++) {
        Node *node = p.nodes.items[i];
        if ((node->kind == K_PARAGRAPH || node->kind == K_HEADING) &&
            (node->parent != NULL || node == p.doc)) {
            parse_inlines(&p, node);
        }
    }
    Buf out = {0};
    render(&p, p.doc, &out);
    *result = plum_str_value(out.items != NULL ? out.items : "", out.len);
    plum_array_free(&out);
    plum_array_free(&src);
    md_free(&p);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"to_html", "(text: str, html: bool = bad) -> str", m_to_html,
     "CommonMark text as HTML; raw HTML in it is escaped, and javascript: links dropped, unless "
     "html is good"},
};

const PlumNativeModule plum_module_markdown = {
    "markdown", "CommonMark Markdown to HTML, safe by default",
    functions,  sizeof functions / sizeof functions[0],
    NULL,       0,
};
