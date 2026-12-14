/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The mime module: media types from file extensions and back, and
 * multipart/form-data bodies (RFC 7578, on RFC 2046's multipart syntax),
 * the way browsers upload files.
 *
 * A form part is a map: "name" (the field), "data" (its bytes), and for a
 * file "filename" and "content_type". Parsing is strict about the syntax
 * (CRLF line ends, the boundary from the Content-Type header, a closing
 * delimiter) so that a body is read one way only; text before the first
 * delimiter and after the last is ignored, as RFC 2046 says.
 */
#include "stdlib/native.h"

#include "psa/crypto.h"
#include "util/array.h"
#include "vm/table.h"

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

static char lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static bool same_ci(const char *a, size_t a_len, const char *b) {
    size_t b_len = strlen(b);
    if (a_len != b_len) {
        return false;
    }
    for (size_t i = 0; i < a_len; i++) {
        if (lower(a[i]) != lower(b[i])) {
            return false;
        }
    }
    return true;
}

/* ---- Types and extensions -------------------------------------------- */

/*
 * The common types of the web, from the IANA media types registry
 * (https://www.iana.org/assignments/media-types) and the WHATWG MIME
 * Sniffing standard's usual names. A type's first extension here is the
 * one `extension` gives.
 */
static const struct {
    const char *ext;
    const char *type;
} types[] = {
    /* text */
    {"html", "text/html"},
    {"htm", "text/html"},
    {"css", "text/css"},
    {"js", "text/javascript"},
    {"mjs", "text/javascript"},
    {"txt", "text/plain"},
    {"text", "text/plain"},
    {"log", "text/plain"},
    {"csv", "text/csv"},
    {"tsv", "text/tab-separated-values"},
    {"md", "text/markdown"},
    {"markdown", "text/markdown"},
    {"xml", "application/xml"},
    {"ics", "text/calendar"},
    {"vcf", "text/vcard"},
    {"rtf", "application/rtf"},
    {"plum", "text/x-plumlang"},
    /* data */
    {"json", "application/json"},
    {"map", "application/json"},
    {"jsonld", "application/ld+json"},
    {"geojson", "application/geo+json"},
    {"toml", "application/toml"},
    {"yaml", "application/yaml"},
    {"yml", "application/yaml"},
    {"wasm", "application/wasm"},
    {"webmanifest", "application/manifest+json"},
    {"atom", "application/atom+xml"},
    {"rss", "application/rss+xml"},
    {"xhtml", "application/xhtml+xml"},
    {"sql", "application/sql"},
    /* images */
    {"png", "image/png"},
    {"jpg", "image/jpeg"},
    {"jpeg", "image/jpeg"},
    {"jpe", "image/jpeg"},
    {"gif", "image/gif"},
    {"webp", "image/webp"},
    {"avif", "image/avif"},
    {"svg", "image/svg+xml"},
    {"svgz", "image/svg+xml"},
    {"ico", "image/vnd.microsoft.icon"},
    {"bmp", "image/bmp"},
    {"tif", "image/tiff"},
    {"tiff", "image/tiff"},
    {"heic", "image/heic"},
    {"heif", "image/heif"},
    {"jxl", "image/jxl"},
    /* audio */
    {"mp3", "audio/mpeg"},
    {"wav", "audio/wav"},
    {"ogg", "audio/ogg"},
    {"oga", "audio/ogg"},
    {"opus", "audio/ogg"},
    {"flac", "audio/flac"},
    {"aac", "audio/aac"},
    {"m4a", "audio/mp4"},
    {"weba", "audio/webm"},
    {"mid", "audio/midi"},
    {"midi", "audio/midi"},
    /* video */
    {"mp4", "video/mp4"},
    {"m4v", "video/mp4"},
    {"webm", "video/webm"},
    {"ogv", "video/ogg"},
    {"mov", "video/quicktime"},
    {"avi", "video/x-msvideo"},
    {"mkv", "video/x-matroska"},
    {"mpeg", "video/mpeg"},
    {"mpg", "video/mpeg"},
    {"ts", "video/mp2t"},
    /* fonts */
    {"woff", "font/woff"},
    {"woff2", "font/woff2"},
    {"ttf", "font/ttf"},
    {"otf", "font/otf"},
    {"eot", "application/vnd.ms-fontobject"},
    /* documents */
    {"pdf", "application/pdf"},
    {"epub", "application/epub+zip"},
    {"doc", "application/msword"},
    {"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
    {"xls", "application/vnd.ms-excel"},
    {"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
    {"ppt", "application/vnd.ms-powerpoint"},
    {"pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
    {"odt", "application/vnd.oasis.opendocument.text"},
    {"ods", "application/vnd.oasis.opendocument.spreadsheet"},
    {"odp", "application/vnd.oasis.opendocument.presentation"},
    /* archives and binaries */
    {"zip", "application/zip"},
    {"gz", "application/gzip"},
    {"tgz", "application/gzip"},
    {"tar", "application/x-tar"},
    {"bz2", "application/x-bzip2"},
    {"xz", "application/x-xz"},
    {"zst", "application/zstd"},
    {"7z", "application/x-7z-compressed"},
    {"rar", "application/vnd.rar"},
    {"jar", "application/java-archive"},
    {"apk", "application/vnd.android.package-archive"},
    {"deb", "application/vnd.debian.binary-package"},
    {"rpm", "application/x-rpm"},
    {"dmg", "application/x-apple-diskimage"},
    {"iso", "application/x-iso9660-image"},
    {"exe", "application/vnd.microsoft.portable-executable"},
    {"bin", "application/octet-stream"},
    {"pem", "application/x-pem-file"},
    {"crt", "application/x-x509-ca-cert"},
    {"der", "application/x-x509-ca-cert"},
    {"sh", "application/x-sh"},
    {"plumpkg", "application/gzip"},
};

#define TYPE_COUNT (sizeof types / sizeof types[0])

/* The type of a file name, path or extension, or NULL. */
static const char *guess_type(const char *s, size_t len) {
    /* the extension: after the last '.' of the last path segment, or all
     * of a name with no '.' at all ("png") */
    size_t start = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '/' || s[i] == '\\') {
            start = i + 1;
        }
    }
    const char *dot = NULL;
    for (size_t i = start; i < len; i++) {
        if (s[i] == '.') {
            dot = s + i;
        }
    }
    if (dot == s + start && start > 0) {
        return NULL; /* "dir/.bashrc": a hidden file with no extension */
    }
    const char *ext = dot != NULL ? dot + 1 : s + start;
    size_t ext_len = (size_t)(s + len - ext);
    for (size_t i = 0; ext_len > 0 && i < TYPE_COUNT; i++) {
        if (same_ci(ext, ext_len, types[i].ext)) {
            return types[i].type;
        }
    }
    return NULL;
}

/* type_of(name): the type of a file name, path, or extension. */
static bool m_type_of(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    const char *type = guess_type(s->chars, s->len);
    *result = type != NULL ? plum_str_value(type, strlen(type)) : plum_none();
    return true;
}

/* The bare type of a header value: "Text/HTML; charset=utf-8" -> "text/html". */
static size_t bare_type(const PlumString *s, const char **start) {
    size_t i = 0, end;
    while (i < s->len && (s->chars[i] == ' ' || s->chars[i] == '\t')) {
        i++;
    }
    end = i;
    while (end < s->len && s->chars[end] != ';') {
        end++;
    }
    while (end > i && (s->chars[end - 1] == ' ' || s->chars[end - 1] == '\t')) {
        end--;
    }
    *start = s->chars + i;
    return end - i;
}

/* extension(type): the usual extension of a type, with its dot. */
static bool m_extension(ARGS) {
    (void)n;
    (void)argc;
    const char *t;
    size_t len = bare_type(plum_as_string(args[0]), &t);
    for (size_t i = 0; i < TYPE_COUNT; i++) {
        if (same_ci(t, len, types[i].type)) {
            size_t ext_len = strlen(types[i].ext);
            PlumString *out = plum_string_alloc(ext_len + 1);
            out->chars[0] = '.';
            memcpy(out->chars + 1, types[i].ext, ext_len);
            *result = plum_obj(&out->obj);
            return true;
        }
    }
    *result = plum_none();
    return true;
}

/* ---- Header parameters ------------------------------------------------ */

static bool is_ws(char c) {
    return c == ' ' || c == '\t';
}

static bool is_tchar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           (c != '\0' && strchr("!#$%&'*+-.^_`|~", c) != NULL);
}

static int hex_digit(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

/*
 * The parameter `want` of a header value like `form-data; name="a"`:
 * a token or a quoted string (with \ escapes), into out. A `want*`
 * parameter (RFC 8187: UTF-8''percent%20encoded) is taken in its place
 * when there is one. Returns false if the value has no such parameter.
 */
static bool header_param(const char *v, size_t len, const char *want, Buf *out) {
    size_t want_len = strlen(want);
    bool found = false;
    size_t i = 0;
    bool quoted = false;
    while (i < len && (quoted || v[i] != ';')) { /* the value itself */
        if (v[i] == '"') {
            quoted = !quoted;
        } else if (quoted && v[i] == '\\') {
            i++;
        }
        i++;
    }
    while (i < len) {
        i++; /* the ';' */
        while (i < len && is_ws(v[i])) {
            i++;
        }
        size_t name = i;
        while (i < len && is_tchar(v[i]) && v[i] != '*') {
            i++;
        }
        size_t name_len = i - name;
        bool extended = i < len && v[i] == '*';
        i += extended ? 1 : 0;
        while (i < len && is_ws(v[i])) {
            i++;
        }
        if (i >= len || v[i] != '=') {
            while (i < len && v[i] != ';') {
                i++;
            }
            continue;
        }
        i++;
        while (i < len && is_ws(v[i])) {
            i++;
        }
        Buf value = {0};
        if (i < len && v[i] == '"') {
            for (i++; i < len && v[i] != '"'; i++) {
                if (v[i] == '\\' && i + 1 < len) {
                    i++;
                }
                put(&value, v + i, 1);
            }
            i++;
        } else {
            size_t from = i;
            while (i < len && v[i] != ';' && !is_ws(v[i])) {
                i++;
            }
            put(&value, v + from, i - from);
        }
        while (i < len && v[i] != ';') {
            i++;
        }
        bool match = name_len == want_len && same_ci(v + name, name_len, want);
        if (match && extended) {
            /* charset'language'percent-encoded; plum's strings are UTF-8 */
            const char *q1 = value.len > 0 ? memchr(value.items, '\'', value.len) : NULL;
            const char *q2 = q1 != NULL
                                 ? memchr(q1 + 1, '\'', value.len - (size_t)(q1 + 1 - value.items))
                                 : NULL;
            if (q2 != NULL && same_ci(value.items, (size_t)(q1 - value.items), "utf-8")) {
                const char *p = q2 + 1, *end = value.items + value.len;
                out->len = 0;
                while (p < end) {
                    if (*p == '%' && end - p >= 3 && hex_digit(p[1]) >= 0 && hex_digit(p[2]) >= 0) {
                        char c = (char)(hex_digit(p[1]) * 16 + hex_digit(p[2]));
                        put(out, &c, 1);
                        p += 3;
                    } else {
                        put(out, p++, 1);
                    }
                }
                plum_array_free(&value);
                return true; /* the extended form wins */
            }
        } else if (match && !found) {
            out->len = 0;
            put(out, value.items, value.len);
            found = true;
        }
        plum_array_free(&value);
    }
    return found;
}

/* ---- Boundaries ---------------------------------------------------------- */

/* RFC 2046 5.1.1: 1 to 70 of these, not ending in a space. */
static bool is_bchar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           (c != '\0' && strchr("'()+_,-./:=? ", c) != NULL);
}

static bool check_boundary(PlumNative *n, const char *fn, const char *b, size_t len) {
    bool ok = len >= 1 && len <= 70 && b[len - 1] != ' ';
    for (size_t i = 0; ok && i < len; i++) {
        ok = is_bchar(b[i]);
    }
    if (!ok) {
        bool printable = true;
        for (size_t i = 0; i < len; i++) {
            printable = printable && b[i] >= 0x20 && b[i] < 0x7F;
        }
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: %s%.*s%s isn't a multipart boundary: 1 to 70 letters, "
                                 "digits and '()+_,-./:=? (no space at the end)",
                                 fn, printable ? "\"" : "",
                                 printable ? (int)(len > 80 ? 80 : len) : 0, b,
                                 printable ? "\"" : "the text");
    }
    return true;
}

/* new_boundary(): a random boundary no data is likely to hold. */
static bool m_new_boundary(ARGS) {
    (void)args;
    (void)argc;
    uint8_t bytes[18];
    psa_status_t status = psa_crypto_init();
    if (status == PSA_SUCCESS) {
        status = psa_generate_random(bytes, sizeof bytes);
    }
    if (status != PSA_SUCCESS) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "mime.new_boundary: the system's secure random source failed (%d)",
                                 (int)status);
    }
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    char out[16 + 24];
    memcpy(out, "PlumFormBoundary", 16);
    for (size_t i = 0; i < 18; i += 3) {
        uint32_t v = (uint32_t)bytes[i] << 16 | (uint32_t)bytes[i + 1] << 8 | bytes[i + 2];
        for (size_t k = 0; k < 4; k++) {
            out[16 + i / 3 * 4 + k] = alphabet[(v >> (18 - 6 * k)) & 0x3F];
        }
    }
    *result = plum_str_value(out, sizeof out);
    return true;
}

/* ---- build_multipart(parts, boundary) ------------------------------------- */

static const PlumString *part_field(const PlumTable *part, const char *key) {
    PlumValue k = plum_str_value(key, strlen(key));
    const PlumValue *v = plum_table_find(part, k);
    plum_release(k);
    return v != NULL ? plum_as_string(*v) : NULL;
}

/* A name or file name in quotes, as browsers write them (the HTML
 * standard's multipart/form-data encoding): " CR LF as %22 %0D %0A. */
static void put_quoted(Buf *b, const PlumString *s) {
    put(b, "\"", 1);
    for (size_t i = 0; i < s->len; i++) {
        char c = s->chars[i];
        const char *with = c == '"' ? "%22" : c == '\r' ? "%0D" : c == '\n' ? "%0A" : NULL;
        if (with != NULL) {
            puts_(b, with);
        } else {
            put(b, &c, 1);
        }
    }
    put(b, "\"", 1);
}

static bool contains(const char *hay, size_t hay_len, const char *needle, size_t needle_len) {
    if (needle_len > hay_len) {
        return false;
    }
    for (size_t i = 0; i + needle_len <= hay_len; i++) {
        if (hay[i] == needle[0] && memcmp(hay + i, needle, needle_len) == 0) {
            return true;
        }
    }
    return false;
}

static bool m_build(ARGS) {
    (void)argc;
    const char *fn = "mime.build_multipart";
    const PlumList *parts = plum_as_list(args[0]);
    const PlumString *boundary = plum_as_string(args[1]);
    if (!check_boundary(n, fn, boundary->chars, boundary->len)) {
        return false;
    }
    static const char *const keys[] = {"name", "data", "filename", "content_type"};
    Buf out = {0};
    for (size_t p = 0; p < parts->len; p++) {
        const PlumTable *part = plum_as_table(parts->items[p]);
        int64_t pos = 0;
        const PlumTableEntry *e;
        while ((e = plum_table_next(part, &pos)) != NULL) {
            const PlumString *key = plum_as_string(e->key);
            bool known = false;
            for (size_t k = 0; k < 4; k++) {
                known = known ||
                        (key->len == strlen(keys[k]) && memcmp(key->chars, keys[k], key->len) == 0);
            }
            if (!known) {
                plum_array_free(&out);
                return plum_native_throw(n, PLUM_ERROR_VALUE,
                                         "%s: part %zu has \"%.*s\"; a part has name, data, "
                                         "filename and content_type",
                                         fn, p, (int)(key->len > 40 ? 40 : key->len), key->chars);
            }
        }
        const PlumString *name = part_field(part, "name");
        const PlumString *data = part_field(part, "data");
        const PlumString *filename = part_field(part, "filename");
        const PlumString *type = part_field(part, "content_type");
        if (name == NULL) {
            plum_array_free(&out);
            return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: part %zu has no \"name\"", fn, p);
        }
        if (type != NULL && (memchr(type->chars, '\r', type->len) != NULL ||
                             memchr(type->chars, '\n', type->len) != NULL)) {
            plum_array_free(&out);
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "%s: part %zu's content_type holds a line break", fn, p);
        }
        if (data != NULL && contains(data->chars, data->len, boundary->chars, boundary->len)) {
            plum_array_free(&out);
            return plum_native_throw(n, PLUM_ERROR_VALUE,
                                     "%s: part %zu's data holds the boundary; make another "
                                     "with mime.new_boundary()",
                                     fn, p);
        }
        puts_(&out, "--");
        put(&out, boundary->chars, boundary->len);
        puts_(&out, "\r\nContent-Disposition: form-data; name=");
        put_quoted(&out, name);
        if (filename != NULL) {
            puts_(&out, "; filename=");
            put_quoted(&out, filename);
        }
        puts_(&out, "\r\n");
        if (type != NULL || filename != NULL) {
            puts_(&out, "Content-Type: ");
            if (type != NULL) {
                put(&out, type->chars, type->len);
            } else {
                const char *guessed = guess_type(filename->chars, filename->len);
                puts_(&out, guessed != NULL ? guessed : "application/octet-stream");
            }
            puts_(&out, "\r\n");
        }
        puts_(&out, "\r\n");
        if (data != NULL) {
            put(&out, data->chars, data->len);
        }
        puts_(&out, "\r\n");
        if (out.len > PLUM_MAX_STRING) {
            break;
        }
    }
    puts_(&out, "--");
    put(&out, boundary->chars, boundary->len);
    puts_(&out, "--\r\n");
    if (out.len > PLUM_MAX_STRING) {
        plum_array_free(&out);
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the body would be longer than %zu bytes, the most a str "
                                 "can hold",
                                 fn, PLUM_MAX_STRING);
    }
    *result = plum_str_value(out.items, out.len);
    plum_array_free(&out);
    return true;
}

/* ---- parse_multipart(body, content_type) ---------------------------------- */

static void put_entry(PlumTable *map, const char *key, const char *v, size_t len) {
    plum_table_put(map, plum_str_value(key, strlen(key)), plum_str_value(v != NULL ? v : "", len));
}

/* The index of the next "\r\n--boundary" in s[from..len), or len. */
static size_t find_delimiter(const char *s, size_t len, size_t from, const Buf *delim) {
    for (size_t i = from; i + delim->len <= len; i++) {
        if (s[i] == '\r' && memcmp(s + i, delim->items, delim->len) == 0) {
            return i;
        }
    }
    return len;
}

static bool m_parse(ARGS) {
    (void)argc;
    const char *fn = "mime.parse_multipart";
    const PlumString *body = plum_as_string(args[0]);
    const PlumString *ctype = plum_as_string(args[1]);
    const char *t;
    size_t t_len = bare_type(ctype, &t);
    if (t_len < 10 || !same_ci(t, 10, "multipart/")) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: \"%.*s\" isn't a multipart type; a form upload's is "
                                 "multipart/form-data; boundary=...",
                                 fn, (int)(t_len > 60 ? 60 : t_len), t);
    }
    Buf boundary = {0};
    if (!header_param(ctype->chars, ctype->len, "boundary", &boundary)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the content type has no boundary parameter", fn);
    }
    if (!check_boundary(n, fn, boundary.items, boundary.len)) {
        plum_array_free(&boundary);
        return false;
    }
    /* "\r\n--boundary": the first may come at the very start, without the CRLF */
    Buf delim = {0};
    puts_(&delim, "\r\n--");
    put(&delim, boundary.items, boundary.len);
    plum_array_free(&boundary);
    const char *s = body->chars;
    size_t len = body->len;
    size_t at;
    if (len >= delim.len - 2 && memcmp(s, delim.items + 2, delim.len - 2) == 0) {
        at = delim.len - 2;
    } else {
        at = find_delimiter(s, len, 0, &delim);
        if (at == len) {
            plum_array_free(&delim);
            return plum_native_throw(n, PLUM_ERROR_PARSE,
                                     "%s: the body never has the boundary the content type "
                                     "names",
                                     fn);
        }
        at += delim.len;
    }
    PlumList *parts = plum_list_new(0);
    const char *error = NULL;
    size_t error_part = 0;
    while (error == NULL) {
        /* just after a delimiter: "--" ends the body, else padding, CRLF */
        if (len - at >= 2 && s[at] == '-' && s[at + 1] == '-') {
            break;
        }
        while (at < len && is_ws(s[at])) {
            at++;
        }
        if (len - at < 2 || s[at] != '\r' || s[at + 1] != '\n') {
            error = at >= len ? "ends without its closing boundary (--boundary--)"
                              : "has something other than CRLF after a boundary (multipart lines "
                                "end with \\r\\n)";
            break;
        }
        at += 2;
        /* the headers, up to an empty line */
        Buf name = {0}, filename = {0}, type = {0};
        bool has_name = false, has_filename = false, has_type = false, disposition = false;
        while (error == NULL) {
            const char *eol = NULL;
            for (size_t i = at; i + 1 < len; i++) {
                if (s[i] == '\r' && s[i + 1] == '\n') {
                    eol = s + i;
                    break;
                }
            }
            if (eol == NULL) {
                error = "ends inside a part's headers";
                break;
            }
            size_t line_len = (size_t)(eol - (s + at));
            const char *line = s + at;
            at += line_len + 2;
            if (line_len == 0) {
                break;
            }
            const char *colon = memchr(line, ':', line_len);
            if (colon == NULL) {
                error = "has a part header line without a ':'";
                break;
            }
            size_t key_len = (size_t)(colon - line);
            const char *v = colon + 1;
            size_t v_len = line_len - key_len - 1;
            while (v_len > 0 && is_ws(*v)) {
                v++;
                v_len--;
            }
            while (v_len > 0 && is_ws(v[v_len - 1])) {
                v_len--;
            }
            if (same_ci(line, key_len, "content-disposition")) {
                PlumString *vs = plum_string_new(v, v_len);
                const char *kind;
                size_t kind_len = bare_type(vs, &kind);
                disposition = same_ci(kind, kind_len, "form-data");
                plum_release(plum_obj(&vs->obj));
                has_name = header_param(v, v_len, "name", &name);
                has_filename = header_param(v, v_len, "filename", &filename);
            } else if (same_ci(line, key_len, "content-type")) {
                type.len = 0;
                put(&type, v, v_len);
                has_type = true;
            }
        }
        if (error == NULL && (!disposition || !has_name)) {
            error = "has a part without Content-Disposition: form-data; name=\"...\"";
        }
        size_t end = error == NULL ? find_delimiter(s, len, at, &delim) : len;
        if (error == NULL && end == len) {
            error = "ends without its closing boundary (--boundary--)";
        }
        if (error == NULL && parts->len >= PLUM_MAX_LIST) {
            error = "has more parts than a list can hold";
        }
        if (error == NULL) {
            PlumTable *map = plum_native_new_map(n);
            put_entry(map, "name", name.items, name.len);
            if (has_filename) {
                put_entry(map, "filename", filename.items, filename.len);
            }
            if (has_type) {
                put_entry(map, "content_type", type.items, type.len);
            }
            put_entry(map, "data", s + at, end - at);
            plum_list_push(parts, plum_obj(&map->obj));
            at = end + delim.len;
        }
        error_part = parts->len;
        plum_array_free(&name);
        plum_array_free(&filename);
        plum_array_free(&type);
    }
    plum_array_free(&delim);
    if (error != NULL) {
        plum_release(plum_obj(&parts->obj));
        return plum_native_throw(n, PLUM_ERROR_PARSE, "%s: the body %s (part %zu)", fn, error,
                                 error_part);
    }
    *result = plum_obj(&parts->obj);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"type_of", "(name: str) -> str?", m_type_of,
     "the media type of a file name, path or extension (\"photo.JPG\" is \"image/jpeg\"); none "
     "if unknown"},
    {"extension", "(type: str) -> str?", m_extension,
     "the usual extension of a media type, with its dot (\"image/jpeg\" is \".jpg\"); none if "
     "unknown"},
    {"new_boundary", "() -> str", m_new_boundary,
     "a random boundary for build_multipart, from the system's secure random source"},
    {"build_multipart", "(parts: list[map[str, str]], boundary: str) -> str", m_build,
     "a multipart/form-data body from parts with name, data, and for files filename and "
     "content_type"},
    {"parse_multipart", "(body: str, content_type: str) -> list[map[str, str]]", m_parse,
     "the parts of a multipart/form-data body, given its Content-Type header: maps with name, "
     "data, and filename and content_type when sent"},
};

const PlumNativeModule plum_module_mime = {
    "mime",    "media types and file extensions; multipart/form-data bodies",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
