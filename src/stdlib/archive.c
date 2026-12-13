/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The archive module: tar (ustar, with pax and GNU long names read; and
 * gzip around it) and zip (stored and deflate), in memory and to and from
 * files, through the codec in deflate.c.
 *
 * Unpacking checks the whole archive before it writes anything, as
 * Orchard does with a package bundle: every name is a relative path
 * without "..", drive letters, backslashes or device names; no two
 * entries share a name (even but for case); nothing is inside a file or a
 * link; a symbolic link points inside the directory, not through another
 * link; a hard link points to a file earlier in the archive; and nothing
 * would be written through a link already on disk. The data is checked
 * too (zip CRCs, gzip), so a damaged archive fails before the first file.
 */
#include "stdlib/native.h"

#include "stdlib/deflate.h"
#include "stdlib/platform.h"
#include "util/alloc.h"
#include "util/array.h"
#include "vm/table.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#define LIMIT          ((int64_t)64 << 20) /* unpacked in memory: 64 MiB */
#define FILE_LIMIT     ((int64_t)1 << 30)  /* extracted: 1 GiB */
#define MAX_ENTRIES    1000000
#define MAX_NAME_BYTES ((size_t)64 << 20) /* of all the names and link targets */
#define MAX_PATH       1024
#define MAX_PART       255
#define MAX_META       ((size_t)1 << 20) /* a pax header or a GNU long name */
#define MAX_DEPTH      64                /* directories deep, when creating */
#define MTIME          315532800         /* 1980-01-01 00:00 UTC: every entry's time */

typedef enum Kind { K_FILE, K_DIR, K_SYMLINK, K_HARDLINK, K_OTHER } Kind;

static const char *const kind_names[] = {"file", "dir", "symlink", "hardlink", "other"};

typedef struct Entry {
    char *name; /* as the archive has it */
    char *path; /* checked: "a/b", "" for the top directory itself; NULL before */
    char *link; /* a link's target as the archive has it, else NULL */
    Kind kind;
    char type; /* the tar type, for messages */
    uint64_t size;
    bool exec;
    size_t link_to; /* a hard link: the entry it copies */
    /* zip */
    uint16_t method;
    uint32_t crc;
    uint64_t csize, offset;
    /* unpacking in memory */
    PlumZBuffer data;
    /* packing: the file on disk, or the bytes of a map's value */
    char *disk;
    const unsigned char *bytes;
    size_t nbytes;
} Entry;

typedef struct Archive {
    const char *fn;
    PLUM_ARRAY(Entry) entries;
    size_t name_bytes;
    uint64_t total; /* bytes of the files */
    uint64_t limit;
    PlumErrorKind error;
    char why[400];
} Archive;

PLUM_PRINTF(3, 4)
static bool bad(Archive *a, PlumErrorKind kind, const char *fmt, ...) {
    if (a->why[0] == '\0') {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(a->why, sizeof a->why, fmt, ap);
        va_end(ap);
        a->error = kind;
    }
    return false;
}

static void entry_free(Entry *e) {
    plum_free(e->name);
    plum_free(e->path);
    plum_free(e->link);
    plum_free(e->disk);
    plum_z_buffer_free(&e->data);
    e->name = e->path = e->link = e->disk = NULL;
}

static void archive_free(Archive *a) {
    for (size_t i = 0; i < a->entries.len; i++) {
        entry_free(&a->entries.items[i]);
    }
    plum_array_free(&a->entries);
}

static bool archive_throw(PlumNative *n, Archive *a) {
    plum_native_throw(n, a->error, "%s: %s", a->fn, a->why[0] != '\0' ? a->why : "failed");
    archive_free(a);
    return false;
}

static void buf_put(PlumZBuffer *b, const void *p, size_t len) {
    if (len > b->cap - b->len) {
        size_t cap = b->cap < 4096 ? 4096 : b->cap;
        while (len > cap - b->len) {
            cap = plum_mul_size(cap, 2);
        }
        b->data = plum_realloc(b->data, cap);
        b->cap = cap;
    }
    if (len > 0) {
        memcpy(b->data + b->len, p, len);
    }
    b->len += len;
}

static bool buf_write(void *ctx, const unsigned char *p, size_t len) {
    buf_put(ctx, p, len);
    return true;
}

/* Text for a message: at most 120 bytes of a name, control bytes as '?'. */
static const char *shown(const char *name, char *buf, size_t size) {
    size_t i = 0;
    for (; name[i] != '\0' && i + 4 < size && i < 120; i++) {
        unsigned char c = (unsigned char)name[i];
        buf[i] = c < 0x20 || c == 0x7f ? '?' : (char)c;
    }
    if (name[i] != '\0') {
        buf[i++] = '.';
        buf[i++] = '.';
        buf[i++] = '.';
    }
    buf[i] = '\0';
    return buf;
}

/* ------------------------------------------------------------------ */
/* Names                                                               */
/* ------------------------------------------------------------------ */

static bool device_name(const char *part, size_t len) {
    /* CON, PRN, AUX, NUL, COM1-9, LPT1-9, with or without an extension */
    size_t stem = 0;
    while (stem < len && part[stem] != '.') {
        stem++;
    }
    if (stem < 3 || stem > 4) {
        return false;
    }
    char low[5];
    for (size_t i = 0; i < stem; i++) {
        char c = part[i];
        low[i] = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
    }
    low[stem] = '\0';
    if (stem == 3) {
        return strcmp(low, "con") == 0 || strcmp(low, "prn") == 0 || strcmp(low, "aux") == 0 ||
               strcmp(low, "nul") == 0;
    }
    return (strncmp(low, "com", 3) == 0 || strncmp(low, "lpt", 3) == 0) && low[3] >= '1' &&
           low[3] <= '9';
}

/* Characters no name or link target may hold. */
static const char *bad_char(const char *s) {
    for (const char *p = s; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c == 0x7f) {
            return "a control character";
        }
        if (c == '\\') {
            return "a backslash, which Windows reads as a separator";
        }
        if (c == ':') {
            return "a ':', which Windows reads as a drive or a stream";
        }
    }
    return NULL;
}

/*
 * The safe relative path of an entry's name, with '/' between parts and
 * "." parts dropped ("" for the top directory), or NULL and `why`.
 */
static char *safe_path(const char *name, const char **why) {
    size_t len = strlen(name);
    if (len == 0) {
        *why = "the name is empty";
        return NULL;
    }
    if (len > MAX_PATH) {
        *why = "the name is over 1024 bytes";
        return NULL;
    }
    if (name[0] == '/') {
        *why = "it is an absolute path";
        return NULL;
    }
    if ((*why = bad_char(name)) != NULL) {
        return NULL;
    }
    char *out = plum_alloc(len + 1);
    size_t o = 0;
    for (const char *p = name; *p != '\0';) {
        const char *end = strchr(p, '/');
        size_t n = end != NULL ? (size_t)(end - p) : strlen(p);
        const char *problem = NULL;
        if (n == 0) {
            problem = "it has an empty part (\"//\")";
        } else if (n == 2 && p[0] == '.' && p[1] == '.') {
            problem = "it has a \"..\" part, which would leave the directory";
        } else if (n > MAX_PART) {
            problem = "a part of it is over 255 bytes";
        } else if (!(n == 1 && p[0] == '.') && (p[n - 1] == '.' || p[n - 1] == ' ')) {
            problem = "a part of it ends with '.' or a space, which Windows drops";
        } else if (device_name(p, n)) {
            problem = "it uses a device name like CON or NUL";
        }
        if (problem != NULL) {
            *why = problem;
            plum_free(out);
            return NULL;
        }
        if (!(n == 1 && p[0] == '.')) {
            if (o > 0) {
                out[o++] = '/';
            }
            memcpy(out + o, p, n);
            o += n;
        }
        p += n;
        if (*p == '/') {
            p++;
        }
    }
    out[o] = '\0';
    return out;
}

/* ------------------------------------------------------------------ */
/* Checking a whole archive before anything is unpacked                */
/* ------------------------------------------------------------------ */

typedef struct Key {
    char *key; /* the path in lower case */
    size_t index;
} Key;

static int by_key_only(const void *x, const void *y) {
    return strcmp(((const Key *)x)->key, ((const Key *)y)->key);
}

/* Ties go by position, so the report names the later entry on every platform
   (qsort isn't stable). */
static int by_key(const void *x, const void *y) {
    const Key *a = x;
    const Key *b = y;
    int c = strcmp(a->key, b->key);
    if (c != 0) {
        return c;
    }
    return (a->index > b->index) - (a->index < b->index);
}

static char *lower(const char *s) {
    char *out = plum_strdup(s);
    for (char *p = out; *p != '\0'; p++) {
        if (*p >= 'A' && *p <= 'Z') {
            *p = (char)(*p - 'A' + 'a');
        }
    }
    return out;
}

/* The entry at `path` (any case), or -1. */
static ptrdiff_t find(const Key *keys, size_t count, const char *path) {
    char *k = lower(path);
    Key probe = {k, 0};
    const Key *hit = count > 0 ? bsearch(&probe, keys, count, sizeof *keys, by_key_only) : NULL;
    plum_free(k);
    return hit != NULL ? (ptrdiff_t)hit->index : -1;
}

/* Is there a symbolic link entry at `path`? */
static bool is_link_entry(const Archive *a, const Key *keys, size_t count, const char *path) {
    ptrdiff_t i = find(keys, count, path);
    return i >= 0 && a->entries.items[i].kind == K_SYMLINK;
}

/* Does the symbolic link `e` point inside the directory, and not through
 * another link? */
static bool check_symlink(Archive *a, const Entry *e, const Key *keys, size_t count) {
    char shown_name[128];
    const char *t = e->link != NULL ? e->link : "";
    const char *why = NULL;
    if (t[0] == '\0') {
        why = "its target is empty";
    } else if (t[0] == '/') {
        why = "its target is an absolute path";
    } else if (strlen(t) > MAX_PATH) {
        why = "its target is over 1024 bytes";
    } else {
        why = bad_char(t);
    }
    if (why != NULL) {
        return bad(a, PLUM_ERROR_VALUE, "the link '%s' is unsafe: %s; nothing was unpacked",
                   shown(e->name, shown_name, sizeof shown_name), why);
    }
    /* Walk from the link's directory. */
    size_t plen = strlen(e->path);
    char *cur = plum_alloc(plen + strlen(t) + 2);
    memcpy(cur, e->path, plen + 1);
    char *slash = strrchr(cur, '/');
    size_t c = slash != NULL ? (size_t)(slash - cur) : 0;
    cur[c] = '\0';
    bool ok = true;
    for (const char *p = t; *p != '\0' && ok;) {
        const char *end = strchr(p, '/');
        size_t len = end != NULL ? (size_t)(end - p) : strlen(p);
        if (len == 0 || (len == 1 && p[0] == '.')) {
            /* nothing */
        } else if (len == 2 && p[0] == '.' && p[1] == '.') {
            if (c == 0) {
                ok = bad(a, PLUM_ERROR_VALUE,
                         "the link '%s' points outside the directory (to '%s'); nothing was "
                         "unpacked",
                         shown(e->name, shown_name, sizeof shown_name), t);
                break;
            }
            while (c > 0 && cur[c - 1] != '/') {
                c--;
            }
            c = c > 0 ? c - 1 : 0;
            cur[c] = '\0';
        } else {
            if (c > 0) {
                cur[c++] = '/';
            }
            memcpy(cur + c, p, len);
            c += len;
            cur[c] = '\0';
            /* Going on past a link would follow it, wherever it points. */
            const char *rest = p + len;
            while (*rest == '/' || (rest[0] == '.' && (rest[1] == '/' || rest[1] == '\0'))) {
                rest++;
            }
            if (*rest != '\0' && is_link_entry(a, keys, count, cur)) {
                ok = bad(a, PLUM_ERROR_VALUE,
                         "the link '%s' points through another link ('%s'); nothing was unpacked",
                         shown(e->name, shown_name, sizeof shown_name), cur);
            }
        }
        p += len;
        if (*p == '/') {
            p++;
        }
    }
    plum_free(cur);
    return ok;
}

/* Every check that needs only the archive: see the top of the file. */
static bool check_entries(Archive *a) {
    char s1[128], s2[128];
    size_t count = a->entries.len;
    Key *keys = plum_alloc_zeroed(count > 0 ? count : 1, sizeof *keys);
    size_t nkeys = 0;
    bool ok = true;
    for (size_t i = 0; i < count && ok; i++) {
        Entry *e = &a->entries.items[i];
        if (e->kind == K_OTHER) {
            ok = bad(a, PLUM_ERROR_VALUE,
                     "'%s' is an entry of tar type '%c' (a device, a FIFO or another kind), "
                     "which isn't unpacked; nothing was unpacked",
                     shown(e->name, s1, sizeof s1), e->type);
            break;
        }
        const char *why = NULL;
        e->path = safe_path(e->name, &why);
        if (e->path == NULL) {
            ok = bad(a, PLUM_ERROR_VALUE, "'%s' is an unsafe name: %s; nothing was unpacked",
                     shown(e->name, s1, sizeof s1), why);
            break;
        }
        if (e->path[0] == '\0') {
            if (e->kind != K_DIR) {
                ok = bad(a, PLUM_ERROR_VALUE, "'%s' names the directory itself",
                         shown(e->name, s1, sizeof s1));
            }
            continue;
        }
        keys[nkeys].key = lower(e->path);
        keys[nkeys].index = i;
        nkeys++;
    }
    if (ok && nkeys > 1) {
        qsort(keys, nkeys, sizeof *keys, by_key);
        for (size_t k = 1; k < nkeys && ok; k++) {
            const Entry *x = &a->entries.items[keys[k - 1].index];
            const Entry *y = &a->entries.items[keys[k].index];
            if (strcmp(keys[k - 1].key, keys[k].key) == 0 &&
                !(x->kind == K_DIR && y->kind == K_DIR)) {
                ok = bad(a, PLUM_ERROR_VALUE,
                         "two entries are named '%s' (or the same but for case); nothing was "
                         "unpacked",
                         shown(y->path, s1, sizeof s1));
            }
        }
    }
    /* Nothing inside a file or a link. */
    for (size_t i = 0; i < count && ok; i++) {
        const Entry *e = &a->entries.items[i];
        if (e->path == NULL || e->path[0] == '\0') {
            continue;
        }
        char *prefix = plum_strdup(e->path);
        for (char *p = strchr(prefix, '/'); p != NULL && ok; p = strchr(p + 1, '/')) {
            *p = '\0';
            ptrdiff_t at = find(keys, nkeys, prefix);
            if (at >= 0 && a->entries.items[at].kind != K_DIR) {
                ok = bad(a, PLUM_ERROR_VALUE,
                         "'%s' is inside '%s', which is a %s, not a directory; nothing was "
                         "unpacked",
                         shown(e->path, s1, sizeof s1), shown(prefix, s2, sizeof s2),
                         a->entries.items[at].kind == K_SYMLINK ? "link" : "file");
            }
            *p = '/';
        }
        plum_free(prefix);
    }
    /* Links. */
    for (size_t i = 0; i < count && ok; i++) {
        Entry *e = &a->entries.items[i];
        if (e->kind == K_SYMLINK) {
            ok = check_symlink(a, e, keys, nkeys);
        } else if (e->kind == K_HARDLINK) {
            const char *why = NULL;
            char *target = safe_path(e->link != NULL ? e->link : "", &why);
            ptrdiff_t at = target != NULL && target[0] != '\0' ? find(keys, nkeys, target) : -1;
            if (at < 0 || (size_t)at >= i ||
                (a->entries.items[at].kind != K_FILE && a->entries.items[at].kind != K_HARDLINK)) {
                ok = bad(a, PLUM_ERROR_VALUE,
                         "the hard link '%s' points to '%s', which isn't a file earlier in the "
                         "archive; nothing was unpacked",
                         shown(e->name, s1, sizeof s1),
                         shown(e->link != NULL ? e->link : "", s2, sizeof s2));
            } else {
                e->link_to = (size_t)at;
            }
            plum_free(target);
        }
    }
    for (size_t k = 0; k < nkeys; k++) {
        plum_free(keys[k].key);
    }
    plum_free(keys);
    return ok;
}

/* Add an entry; the strings are copied. */
static Entry *add_entry(Archive *a, const char *name, const char *link, Kind kind, char type,
                        uint64_t size, bool exec) {
    char s1[128];
    if (a->entries.len >= MAX_ENTRIES) {
        bad(a, PLUM_ERROR_VALUE, "the archive has over %d entries", MAX_ENTRIES);
        return NULL;
    }
    a->name_bytes += strlen(name) + (link != NULL ? strlen(link) : 0);
    if (a->name_bytes > MAX_NAME_BYTES) {
        bad(a, PLUM_ERROR_VALUE, "the archive's names take over 64 MiB");
        return NULL;
    }
    if (kind == K_FILE) {
        if (size > a->limit - a->total || a->total > a->limit) {
            bad(a, PLUM_ERROR_VALUE,
                "the files are over the limit of %llu bytes (at '%s'); pass a larger limit if the "
                "archive is trusted",
                (unsigned long long)a->limit, shown(name, s1, sizeof s1));
            return NULL;
        }
        a->total += size;
    }
    Entry e;
    memset(&e, 0, sizeof e);
    e.name = plum_strdup(name);
    e.link = link != NULL ? plum_strdup(link) : NULL;
    e.kind = kind;
    e.type = type;
    e.size = size;
    e.exec = exec;
    plum_array_push(&a->entries, e);
    return &a->entries.items[a->entries.len - 1];
}

/* ------------------------------------------------------------------ */
/* Reading tar, as a stream of bytes                                   */
/* ------------------------------------------------------------------ */

typedef struct Tar Tar;
struct Tar {
    Archive *a;
    unsigned char hdr[512];
    size_t have;
    enum { T_HEADER, T_DATA, T_PAD, T_END } state;
    uint64_t left, pad;
    char meta; /* collecting a pax header ('x', 'g') or a GNU long name ('L', 'K'), or 0 */
    PlumZBuffer meta_buf;
    char *next_path, *next_link;
    bool has_next_size;
    uint64_t next_size;
    size_t count; /* entries seen */
    uint64_t fed; /* bytes of tar seen */
    /* What becomes of each entry: its header, its data, its end. */
    bool (*on_entry)(Tar *t, const char *name, const char *link, Kind kind, char type,
                     uint64_t size, bool exec);
    bool (*on_data)(Tar *t, const unsigned char *p, size_t len);
    bool (*on_end)(Tar *t);
    void *ctx;
};

static void tar_free(Tar *t) {
    plum_z_buffer_free(&t->meta_buf);
    plum_free(t->next_path);
    plum_free(t->next_link);
}

/* A NUL-ended (or full) header field. */
static char *field(const unsigned char *h, size_t at, size_t len) {
    size_t n = 0;
    while (n < len && h[at + n] != 0) {
        n++;
    }
    return plum_strndup((const char *)h + at, n);
}

/* An octal number field (or GNU base-256). */
static bool number(const unsigned char *h, size_t at, size_t len, uint64_t *out) {
    const unsigned char *p = h + at;
    if (p[0] & 0x80) {
        if (p[0] != 0x80) {
            return false; /* negative */
        }
        uint64_t v = 0;
        for (size_t i = 1; i < len; i++) {
            if (v >> 55) {
                return false;
            }
            v = v << 8 | p[i];
        }
        *out = v;
        return true;
    }
    size_t i = 0;
    while (i < len && (p[i] == ' ' || p[i] == 0)) {
        i++;
    }
    uint64_t v = 0;
    bool digits = false;
    for (; i < len && p[i] >= '0' && p[i] <= '7'; i++) {
        if (v >> 60) {
            return false;
        }
        v = v * 8 + (uint64_t)(p[i] - '0');
        digits = true;
    }
    for (; i < len; i++) {
        if (p[i] != ' ' && p[i] != 0) {
            return false;
        }
    }
    *out = digits ? v : 0;
    return true;
}

/* The records of a pax extended header: "LEN key=value\n". */
static bool apply_pax(Tar *t) {
    const char *s = (const char *)t->meta_buf.data;
    size_t len = t->meta_buf.len, pos = 0;
    while (pos < len) {
        size_t rec = 0, i = pos;
        while (i < len && s[i] >= '0' && s[i] <= '9' && rec < MAX_META) {
            rec = rec * 10 + (size_t)(s[i] - '0');
            i++;
        }
        if (i == pos || i >= len || s[i] != ' ' || rec <= i - pos + 1 || rec > len - pos ||
            s[pos + rec - 1] != '\n') {
            return bad(t->a, PLUM_ERROR_VALUE, "a pax header is damaged");
        }
        const char *kv = s + i + 1, *end = s + pos + rec - 1;
        const char *eq = memchr(kv, '=', (size_t)(end - kv));
        if (eq == NULL) {
            return bad(t->a, PLUM_ERROR_VALUE, "a pax header is damaged");
        }
        size_t klen = (size_t)(eq - kv), vlen = (size_t)(end - eq - 1);
        const char *v = eq + 1;
        if (memchr(v, 0, vlen) != NULL) {
            return bad(t->a, PLUM_ERROR_VALUE, "a pax header holds a zero byte");
        }
        if (klen == 4 && memcmp(kv, "path", 4) == 0) {
            plum_free(t->next_path);
            t->next_path = plum_strndup(v, vlen);
        } else if (klen == 8 && memcmp(kv, "linkpath", 8) == 0) {
            plum_free(t->next_link);
            t->next_link = plum_strndup(v, vlen);
        } else if (klen == 4 && memcmp(kv, "size", 4) == 0) {
            uint64_t size = 0;
            if (vlen == 0 || vlen > 18) {
                return bad(t->a, PLUM_ERROR_VALUE, "a pax header has a bad size");
            }
            for (size_t k = 0; k < vlen; k++) {
                if (v[k] < '0' || v[k] > '9') {
                    return bad(t->a, PLUM_ERROR_VALUE, "a pax header has a bad size");
                }
                size = size * 10 + (uint64_t)(v[k] - '0');
            }
            t->next_size = size;
            t->has_next_size = true;
        }
        pos += rec;
    }
    return true;
}

/* The end of an entry's data. */
static bool end_entry(Tar *t) {
    if (t->meta != 0) {
        char kind = t->meta;
        t->meta = 0;
        if (kind == 'x') {
            return apply_pax(t);
        }
        if (kind == 'L' || kind == 'K') {
            size_t n = 0;
            while (n < t->meta_buf.len && t->meta_buf.data[n] != 0) {
                n++;
            }
            char **slot = kind == 'L' ? &t->next_path : &t->next_link;
            plum_free(*slot);
            *slot = plum_strndup((const char *)t->meta_buf.data, n);
        }
        return true; /* 'g': global pax records aren't used */
    }
    return t->on_end == NULL || t->on_end(t);
}

static bool tar_header(Tar *t) {
    const unsigned char *h = t->hdr;
    bool zero = true;
    for (size_t i = 0; i < 512 && zero; i++) {
        zero = h[i] == 0;
    }
    if (zero) {
        t->state = T_END;
        return true;
    }
    uint64_t want = 0;
    unsigned sum = 0;
    int ssum = 0;
    for (size_t i = 0; i < 512; i++) {
        unsigned char c = i >= 148 && i < 156 ? ' ' : h[i];
        sum += c;
        ssum += (signed char)c;
    }
    if (!number(h, 148, 8, &want) || (want != sum && (int64_t)want != ssum)) {
        return bad(t->a, PLUM_ERROR_VALUE,
                   "a header's checksum doesn't match: this isn't a tar archive, or it is "
                   "damaged");
    }
    uint64_t size = 0, mode = 0;
    if (!number(h, 124, 12, &size) || !number(h, 100, 8, &mode)) {
        return bad(t->a, PLUM_ERROR_VALUE, "a header has a damaged number");
    }
    char type = (char)h[156];
    t->pad = (512 - size % 512) % 512;
    t->left = size;
    if (type == 'x' || type == 'g' || type == 'L' || type == 'K') {
        if (size > MAX_META) {
            return bad(t->a, PLUM_ERROR_VALUE, "a pax header or long name is over 1 MiB");
        }
        t->meta = type;
        t->meta_buf.len = 0;
        if (size == 0) {
            t->state = T_HEADER;
            return end_entry(t);
        }
        t->state = T_DATA;
        return true;
    }
    char *name = field(h, 0, 100);
    if (memcmp(h + 257, "ustar\0", 6) == 0 && h[345] != 0) {
        char *prefix = field(h, 345, 155);
        size_t pl = strlen(prefix), nl = strlen(name);
        char *full = plum_alloc(pl + nl + 2);
        memcpy(full, prefix, pl);
        full[pl] = '/';
        memcpy(full + pl + 1, name, nl + 1);
        plum_free(prefix);
        plum_free(name);
        name = full;
    }
    char *link = field(h, 157, 100);
    if (t->next_path != NULL) {
        plum_free(name);
        name = t->next_path;
        t->next_path = NULL;
    }
    if (t->next_link != NULL) {
        plum_free(link);
        link = t->next_link;
        t->next_link = NULL;
    }
    if (t->has_next_size) {
        size = t->next_size;
        t->has_next_size = false;
        t->pad = (512 - size % 512) % 512;
        t->left = size;
    }
    size_t nl = strlen(name);
    Kind kind = type == '0' || type == '\0' || type == '7'
                    ? (nl > 0 && name[nl - 1] == '/' ? K_DIR : K_FILE)
                : type == '1' ? K_HARDLINK
                : type == '2' ? K_SYMLINK
                : type == '5' ? K_DIR
                              : K_OTHER;
    bool ok = t->on_entry(t, name, kind == K_SYMLINK || kind == K_HARDLINK ? link : NULL, kind,
                          type, kind == K_FILE ? size : 0, (mode & 0111) != 0);
    plum_free(name);
    plum_free(link);
    t->count++;
    if (!ok) {
        return false;
    }
    if (size == 0) {
        t->state = T_HEADER;
        return end_entry(t);
    }
    t->state = T_DATA;
    return true;
}

static bool tar_feed(Tar *t, const unsigned char *p, size_t len) {
    t->fed += len;
    while (len > 0) {
        if (t->state == T_END) {
            return true; /* what follows the end is padding */
        }
        if (t->state == T_HEADER) {
            size_t k = 512 - t->have < len ? 512 - t->have : len;
            memcpy(t->hdr + t->have, p, k);
            t->have += k;
            p += k;
            len -= k;
            if (t->have == 512) {
                t->have = 0;
                if (!tar_header(t)) {
                    return false;
                }
            }
        } else if (t->state == T_DATA) {
            size_t k = t->left < len ? (size_t)t->left : len;
            if (t->meta != 0) {
                buf_put(&t->meta_buf, p, k);
            } else if (t->on_data != NULL && !t->on_data(t, p, k)) {
                return false;
            }
            t->left -= k;
            p += k;
            len -= k;
            if (t->left == 0) {
                t->state = t->pad > 0 ? T_PAD : T_HEADER;
                if (!end_entry(t)) {
                    return false;
                }
            }
        } else {
            size_t k = t->pad < len ? (size_t)t->pad : len;
            t->pad -= k;
            p += k;
            len -= k;
            if (t->pad == 0) {
                t->state = T_HEADER;
            }
        }
    }
    return true;
}

static bool tar_finish(Tar *t) {
    if (t->count == 0 && t->state != T_END && t->fed < 512) {
        return bad(t->a, PLUM_ERROR_VALUE,
                   t->fed == 0 ? "the archive is empty"
                               : "this isn't a tar archive: it is shorter than one header");
    }
    if (t->state == T_DATA || t->state == T_PAD || (t->state == T_HEADER && t->have > 0)) {
        return bad(t->a, PLUM_ERROR_VALUE, "the archive ends inside an entry: it is cut short");
    }
    return true;
}

static bool tar_sink(void *ctx, const unsigned char *p, size_t len) {
    return tar_feed(ctx, p, len);
}

/* Feed `len` bytes of a tar, or of a gzip-compressed tar, to `t`. */
static bool tar_read_bytes(Tar *t, const unsigned char *data, size_t len) {
    if (len >= 2 && data[0] == 0x1f && data[1] == 0x8b) {
        PlumZStream z = {0};
        z.write = tar_sink;
        z.write_ctx = t;
        /* the files, and room for a header for every entry */
        z.limit = t->a->limit + (uint64_t)1024 * MAX_ENTRIES + MAX_META;
        PlumZStatus status = plum_z_inflate_bytes(&z, PLUM_Z_GZIP, data, len, true, NULL);
        if (status != PLUM_Z_OK) {
            /* the tar's own complaint, if it was the tar that stopped */
            return t->a->why[0] != '\0'
                       ? false
                       : bad(t->a, PLUM_ERROR_VALUE, "the gzip data: %s", z.message);
        }
    } else if (!tar_feed(t, data, len)) {
        return false;
    }
    return tar_finish(t);
}

/* Collecting entries as a tar is read (their data too, with `keep`). */
static bool collect_entry(Tar *t, const char *name, const char *link, Kind kind, char type,
                          uint64_t size, bool exec) {
    return add_entry(t->a, name, link, kind, type, size, exec) != NULL;
}

static bool collect_data(Tar *t, const unsigned char *p, size_t len) {
    Entry *e = &t->a->entries.items[t->a->entries.len - 1];
    if (e->kind == K_FILE) {
        buf_put(&e->data, p, len);
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Reading zip                                                         */
/* ------------------------------------------------------------------ */

static uint16_t rd16(const unsigned char *p) {
    return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t rd32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t rd64(const unsigned char *p) {
    return rd32(p) | (uint64_t)rd32(p + 4) << 32;
}

static bool is_zip(const unsigned char *d, size_t len) {
    return len >= 4 && d[0] == 'P' && d[1] == 'K' &&
           ((d[2] == 3 && d[3] == 4) || (d[2] == 5 && d[3] == 6));
}

/* Hands a zip entry's bytes on, counting them and taking their CRC. */
typedef struct Checked {
    Archive *a;
    PlumZWrite write;
    void *ctx;
    uint32_t crc;
    uint64_t n;
} Checked;

static bool checked_write(void *ctx, const unsigned char *p, size_t len) {
    Checked *c = ctx;
    c->crc = plum_crc32(c->crc, p, len);
    c->n += len;
    return c->write == NULL || c->write(c->ctx, p, len);
}

/* The data of zip entry `e`, checked against its size and CRC, through
 * `write` (NULL: only checked). */
static bool zip_data(Archive *a, const unsigned char *d, size_t len, const Entry *e,
                     PlumZWrite write, void *ctx) {
    char s1[128];
    const char *name = shown(e->name, s1, sizeof s1);
    if (e->offset > len || len - e->offset < 30 || rd32(d + e->offset) != 0x04034b50) {
        return bad(a, PLUM_ERROR_VALUE, "the local header of '%s' is damaged", name);
    }
    uint64_t start = e->offset + 30 + rd16(d + e->offset + 26) + rd16(d + e->offset + 28);
    if (start > len || e->csize > len - start) {
        return bad(a, PLUM_ERROR_VALUE, "the data of '%s' runs past the end of the archive", name);
    }
    const unsigned char *data = d + start;
    Checked c = {a, write, ctx, 0, 0};
    if (e->method == 0) {
        if (e->csize != e->size) {
            return bad(a, PLUM_ERROR_VALUE, "the sizes of the stored entry '%s' don't match", name);
        }
        if (!checked_write(&c, data, (size_t)e->csize)) {
            return bad(a, PLUM_ERROR_IO, "'%s' couldn't be written", name);
        }
    } else {
        PlumZStream z = {0};
        z.write = checked_write;
        z.write_ctx = &c;
        z.limit = e->size + 1;
        PlumZStatus status =
            plum_z_inflate_bytes(&z, PLUM_Z_RAW, data, (size_t)e->csize, false, NULL);
        if (status == PLUM_Z_IO) {
            return a->why[0] != '\0' ? false
                                     : bad(a, PLUM_ERROR_IO, "'%s' couldn't be written", name);
        }
        if (status == PLUM_Z_BAD) {
            return bad(a, PLUM_ERROR_VALUE, "the data of '%s' is damaged: %s", name, z.message);
        }
    }
    if (c.n != e->size) {
        return bad(a, PLUM_ERROR_VALUE,
                   "'%s' holds a different number of bytes than its header says", name);
    }
    if (c.crc != e->crc) {
        return bad(a, PLUM_ERROR_VALUE, "the CRC-32 of '%s' doesn't match: the archive is damaged",
                   name);
    }
    return true;
}

/* The entries of the zip in d[0..len), from its central directory, and
 * the targets of its symbolic links. */
static bool zip_read(Archive *a, const unsigned char *d, size_t len) {
    char s1[128];
    if (len < 22) {
        return bad(a, PLUM_ERROR_VALUE, "this isn't a zip archive: it is too short");
    }
    size_t eocd = 0;
    bool found = false;
    size_t lowest = len - 22 > 65535 ? len - 22 - 65535 : 0;
    for (size_t i = len - 22;; i--) {
        if (rd32(d + i) == 0x06054b50 && i + 22 + rd16(d + i + 20) <= len) {
            eocd = i;
            found = true;
            break;
        }
        if (i == lowest) {
            break;
        }
    }
    if (!found) {
        return bad(a, PLUM_ERROR_VALUE,
                   "this isn't a zip archive: it has no end of central directory record");
    }
    uint64_t count = rd16(d + eocd + 10), cd_size = rd32(d + eocd + 12),
             cd_off = rd32(d + eocd + 16);
    if (rd16(d + eocd + 4) != 0 || rd16(d + eocd + 6) != 0 || rd16(d + eocd + 8) != count) {
        return bad(a, PLUM_ERROR_VALUE, "a zip archive split across disks isn't supported");
    }
    if (count == 0xFFFF || cd_size == 0xFFFFFFFF || cd_off == 0xFFFFFFFF) {
        if (eocd < 20 || rd32(d + eocd - 20) != 0x07064b50) {
            return bad(a, PLUM_ERROR_VALUE,
                       "the zip64 end of central directory locator is missing");
        }
        uint64_t at = rd64(d + eocd - 20 + 8);
        if (at > len || len - at < 56 || rd32(d + at) != 0x06064b50) {
            return bad(a, PLUM_ERROR_VALUE, "the zip64 end of central directory record is damaged");
        }
        count = rd64(d + at + 32);
        cd_size = rd64(d + at + 40);
        cd_off = rd64(d + at + 48);
    }
    if (cd_off > len || cd_size > len - cd_off) {
        return bad(a, PLUM_ERROR_VALUE, "the central directory is outside the archive");
    }
    size_t p = (size_t)cd_off, end = (size_t)(cd_off + cd_size);
    for (uint64_t i = 0; i < count; i++) {
        if (end - p < 46 || rd32(d + p) != 0x02014b50) {
            return bad(a, PLUM_ERROR_VALUE, "the central directory is damaged");
        }
        unsigned made_by = rd16(d + p + 4), flags = rd16(d + p + 8), method = rd16(d + p + 10);
        uint32_t crc = rd32(d + p + 16), ext = rd32(d + p + 38);
        uint64_t csize = rd32(d + p + 20), usize = rd32(d + p + 24), off = rd32(d + p + 42);
        size_t nlen = rd16(d + p + 28), xlen = rd16(d + p + 30), clen = rd16(d + p + 32);
        if (46 + nlen + xlen + clen > end - p) {
            return bad(a, PLUM_ERROR_VALUE, "the central directory is damaged");
        }
        const unsigned char *name = d + p + 46;
        if (memchr(name, 0, nlen) != NULL) {
            return bad(a, PLUM_ERROR_VALUE, "a name in the zip holds a zero byte");
        }
        /* the zip64 extra field: the sizes and offset that didn't fit */
        const unsigned char *x = name + nlen, *xend = x + xlen;
        while (xend - x >= 4) {
            size_t id = rd16(x), sz = rd16(x + 2);
            if (sz > (size_t)(xend - x - 4)) {
                return bad(a, PLUM_ERROR_VALUE, "the central directory is damaged");
            }
            if (id == 1) {
                const unsigned char *q = x + 4, *qend = q + sz;
                uint64_t *fields[3] = {&usize, &csize, &off};
                for (int f = 0; f < 3; f++) {
                    if (*fields[f] == 0xFFFFFFFF) {
                        if (qend - q < 8) {
                            return bad(a, PLUM_ERROR_VALUE, "a zip64 extra field is damaged");
                        }
                        *fields[f] = rd64(q);
                        q += 8;
                    }
                }
            }
            x += 4 + sz;
        }
        char *text = plum_strndup((const char *)name, nlen);
        p += 46 + nlen + xlen + clen;
        if (flags & 1) {
            bad(a, PLUM_ERROR_VALUE, "'%s' is encrypted, which isn't supported",
                shown(text, s1, sizeof s1));
            plum_free(text);
            return false;
        }
        if (method != 0 && method != 8) {
            bad(a, PLUM_ERROR_VALUE,
                "'%s' uses compression method %u; only stored (0) and deflate (8) are supported",
                shown(text, s1, sizeof s1), method);
            plum_free(text);
            return false;
        }
        unsigned mode = ext >> 16;
        bool unix_mode = (made_by >> 8) == 3;
        Kind kind = nlen > 0 && text[nlen - 1] == '/' ? K_DIR : K_FILE;
        if (unix_mode && (mode & 0170000) == 0120000) {
            kind = K_SYMLINK;
        } else if (unix_mode && (mode & 0170000) == 0040000) {
            kind = K_DIR;
        }
        Entry *e = add_entry(a, text, NULL, kind, kind == K_SYMLINK ? '2' : '0',
                             kind == K_FILE ? usize : 0,
                             kind == K_FILE && unix_mode && (mode & 0111) != 0);
        plum_free(text);
        if (e == NULL) {
            return false;
        }
        e->size = usize;
        e->method = (uint16_t)method;
        e->crc = crc;
        e->csize = csize;
        e->offset = off;
        if (kind == K_SYMLINK) {
            if (usize > MAX_PATH) {
                return bad(a, PLUM_ERROR_VALUE, "the target of the link '%s' is over 1024 bytes",
                           shown(e->name, s1, sizeof s1));
            }
            PlumZBuffer target = {0};
            size_t at = a->entries.len - 1;
            if (!zip_data(a, d, len, e, buf_write, &target)) {
                plum_z_buffer_free(&target);
                return false;
            }
            e = &a->entries.items[at];
            if (target.len > 0 && memchr(target.data, 0, target.len) != NULL) {
                plum_z_buffer_free(&target);
                return bad(a, PLUM_ERROR_VALUE, "the target of the link '%s' holds a zero byte",
                           shown(e->name, s1, sizeof s1));
            }
            e->link =
                plum_strndup(target.data != NULL ? (const char *)target.data : "", target.len);
            plum_z_buffer_free(&target);
            e->size = 0; /* a link has no data of its own */
        }
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Writing tar and zip                                                 */
/* ------------------------------------------------------------------ */

static void octal(unsigned char *f, size_t width, uint64_t v) {
    for (size_t i = width - 1; i-- > 0;) {
        f[i] = (unsigned char)('0' + (v & 7));
        v >>= 3;
    }
    f[width - 1] = 0;
}

static const unsigned char zeros[1024] = {0};

static void tar_pad(PlumZBuffer *out, uint64_t size) {
    buf_put(out, zeros, (size_t)((512 - size % 512) % 512));
}

static void tar_block(PlumZBuffer *out, const char *name, const char *prefix, size_t prefix_len,
                      char type, uint64_t size, unsigned mode, const char *link) {
    unsigned char h[512];
    memset(h, 0, sizeof h);
    size_t nl = strlen(name);
    memcpy(h, name, nl < 100 ? nl : 100);
    octal(h + 100, 8, mode);
    octal(h + 108, 8, 0);
    octal(h + 116, 8, 0);
    octal(h + 124, 12, size);
    octal(h + 136, 12, MTIME);
    memset(h + 148, ' ', 8);
    h[156] = (unsigned char)type;
    if (link != NULL) {
        size_t ll = strlen(link);
        memcpy(h + 157, link, ll < 100 ? ll : 100);
    }
    memcpy(h + 257,
           "ustar\0"
           "00",
           8);
    if (prefix_len > 0) {
        memcpy(h + 345, prefix, prefix_len);
    }
    unsigned sum = 0;
    for (size_t i = 0; i < 512; i++) {
        sum += h[i];
    }
    octal(h + 148, 7, sum);
    h[155] = ' ';
    buf_put(out, h, sizeof h);
}

static size_t digits(size_t v) {
    size_t d = 1;
    for (; v >= 10; v /= 10) {
        d++;
    }
    return d;
}

/* "LEN key=value\n", LEN counting itself. */
static void pax_record(PlumZBuffer *out, const char *key, const char *value) {
    size_t base = 1 + strlen(key) + 1 + strlen(value) + 1, d = 1;
    while (digits(base + d) != d) {
        d++;
    }
    size_t total = base + d;
    char head[24];
    int n = snprintf(head, sizeof head, "%zu ", total);
    buf_put(out, head, (size_t)n);
    buf_put(out, key, strlen(key));
    buf_put(out, "=", 1);
    buf_put(out, value, strlen(value));
    buf_put(out, "\n", 1);
}

/* An entry: its header (and a pax header for a long name or link), its
 * data, and the padding to the next 512 bytes. */
static void tar_put(PlumZBuffer *out, const char *name, Kind kind, const char *link,
                    const unsigned char *data, size_t size, bool exec) {
    size_t nl = strlen(name), ll = link != NULL ? strlen(link) : 0;
    size_t split = 0;
    bool pax = ll > 100;
    if (nl > 100) {
        bool found = false;
        for (size_t i = 1; i < nl && i <= 155; i++) {
            if (name[i] == '/' && nl - i - 1 <= 100 && nl - i - 1 > 0) {
                split = i;
                found = true;
                break;
            }
        }
        pax = pax || !found;
    }
    if (pax) {
        PlumZBuffer rec = {0};
        if (nl > 100) {
            pax_record(&rec, "path", name);
        }
        if (ll > 100) {
            pax_record(&rec, "linkpath", link);
        }
        tar_block(out, "././@PaxHeader", NULL, 0, 'x', rec.len, 0644, NULL);
        buf_put(out, rec.data, rec.len);
        tar_pad(out, rec.len);
        plum_z_buffer_free(&rec);
        split = 0;
    }
    char type = kind == K_DIR ? '5' : kind == K_SYMLINK ? '2' : '0';
    unsigned mode = kind == K_SYMLINK ? 0777 : (kind == K_DIR || exec) ? 0755 : 0644;
    uint64_t data_size = kind == K_FILE ? size : 0;
    if (split > 0) {
        tar_block(out, name + split + 1, name, split, type, data_size, mode, link);
    } else {
        tar_block(out, name, NULL, 0, type, data_size, mode, link);
    }
    if (data_size > 0) {
        buf_put(out, data, size);
        tar_pad(out, size);
    }
}

static void w16(unsigned char *p, unsigned v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void w32(unsigned char *p, uint32_t v) {
    w16(p, v & 0xffff);
    w16(p + 2, v >> 16);
}

/* Where zip output goes: memory or a file, and how much is there. */
typedef struct Out {
    PlumZBuffer *buf;
    FILE *file;
    uint64_t pos;
    bool failed;
} Out;

static void out_put(Out *o, const void *p, size_t len) {
    if (o->buf != NULL) {
        buf_put(o->buf, p, len);
    } else if (!o->failed && len > 0 && fwrite(p, 1, len, o->file) != len) {
        o->failed = true;
    }
    o->pos += len;
}

typedef struct Zip {
    Out out;
    PlumZBuffer cd;
    size_t count;
} Zip;

static bool zip_put(Archive *a, Zip *z, const char *name, Kind kind, const char *link,
                    const unsigned char *data, size_t size, bool exec, int level) {
    const unsigned char *content = kind == K_FILE      ? data
                                   : kind == K_SYMLINK ? (const unsigned char *)link
                                                       : (const unsigned char *)"";
    size_t clen = kind == K_FILE ? size : kind == K_SYMLINK ? strlen(link) : 0;
    size_t nl = strlen(name);
    uint32_t crc = plum_crc32(0, content, clen);
    unsigned method = 0;
    const unsigned char *body = content;
    size_t blen = clen;
    PlumZBuffer packed = {0};
    if (kind == K_FILE && clen > 0 && level > 0) {
        PlumZStream s = {0};
        if (plum_z_deflate_bytes(&s, PLUM_Z_RAW, level, content, clen, &packed) == PLUM_Z_OK &&
            packed.len < clen) {
            method = 8;
            body = packed.data;
            blen = packed.len;
        }
    }
    if (z->out.pos > 0xFFFFFFFE || clen > 0xFFFFFFFE || z->count >= 0xFFFF || nl > 0xFFFF) {
        plum_z_buffer_free(&packed);
        return bad(a, PLUM_ERROR_VALUE,
                   "the zip would be over 4 GiB or 65535 entries, which needs zip64 (not "
                   "supported); use tar");
    }
    unsigned flags = 0;
    for (size_t i = 0; i < nl; i++) {
        if ((unsigned char)name[i] >= 0x80) {
            flags = 0x800; /* the name is UTF-8 */
        }
    }
    uint32_t mode = kind == K_DIR ? 040755 : kind == K_SYMLINK ? 0120777 : exec ? 0100755 : 0100644;
    unsigned char h[46];
    memset(h, 0, sizeof h);
    w32(h, 0x04034b50);
    w16(h + 4, 20);
    w16(h + 6, flags);
    w16(h + 8, method);
    w16(h + 10, 0);    /* 00:00 */
    w16(h + 12, 0x21); /* 1980-01-01 */
    w32(h + 14, crc);
    w32(h + 18, (uint32_t)blen);
    w32(h + 22, (uint32_t)clen);
    w16(h + 26, (unsigned)nl);
    w16(h + 28, 0);
    uint32_t offset = (uint32_t)z->out.pos;
    out_put(&z->out, h, 30);
    out_put(&z->out, name, nl);
    out_put(&z->out, body, blen);
    plum_z_buffer_free(&packed);
    memset(h, 0, sizeof h);
    w32(h, 0x02014b50);
    w16(h + 4, 0x031e); /* made by Unix, version 3.0 */
    w16(h + 6, 20);
    w16(h + 8, flags);
    w16(h + 10, method);
    w16(h + 12, 0);
    w16(h + 14, 0x21);
    w32(h + 16, crc);
    w32(h + 20, (uint32_t)blen);
    w32(h + 24, (uint32_t)clen);
    w16(h + 28, (unsigned)nl);
    w32(h + 38, mode << 16 | (kind == K_DIR ? 0x10u : 0u));
    w32(h + 42, offset);
    buf_put(&z->cd, h, 46);
    buf_put(&z->cd, name, nl);
    z->count++;
    return true;
}

static bool zip_end(Archive *a, Zip *z) {
    uint64_t at = z->out.pos;
    if (at > 0xFFFFFFFE) {
        return bad(a, PLUM_ERROR_VALUE,
                   "the zip would be over 4 GiB, which needs zip64 (not supported); use tar");
    }
    out_put(&z->out, z->cd.data, z->cd.len);
    unsigned char e[22];
    memset(e, 0, sizeof e);
    w32(e, 0x06054b50);
    w16(e + 8, (unsigned)z->count);
    w16(e + 10, (unsigned)z->count);
    w32(e + 12, (uint32_t)z->cd.len);
    w32(e + 16, (uint32_t)at);
    out_put(&z->out, e, sizeof e);
    return true;
}

/* An entry's name in a new archive: its checked path, with a '/' after a directory. */
static char *entry_name(const Entry *e) {
    size_t n = strlen(e->path);
    char *out = plum_alloc(n + 2);
    memcpy(out, e->path, n);
    if (e->kind == K_DIR) {
        out[n++] = '/';
    }
    out[n] = '\0';
    return out;
}

/* ------------------------------------------------------------------ */
/* Files                                                               */
/* ------------------------------------------------------------------ */

static char *join(const char *dir, const char *name) {
    size_t d = strlen(dir), n = strlen(name);
    while (d > 1 && (dir[d - 1] == '/' || dir[d - 1] == '\\')) {
        d--;
    }
    char *out = plum_alloc(d + n + 2);
    memcpy(out, dir, d);
    out[d] = '/';
    memcpy(out + d + 1, name, n + 1);
    return out;
}

/* A whole file into `out`, at most a str's worth. */
static bool read_file(Archive *a, const char *path, PlumZBuffer *out) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return bad(a, PLUM_ERROR_IO, "\"%s\": %s", path, strerror(errno));
    }
    unsigned char chunk[16384];
    size_t got;
    bool ok = true;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) {
        if (out->len + got > PLUM_MAX_STRING) {
            ok = bad(a, PLUM_ERROR_IO, "\"%s\" is over 1 GiB, more than an archive here can hold",
                     path);
            break;
        }
        buf_put(out, chunk, got);
    }
    if (ok && ferror(f)) {
        ok = bad(a, PLUM_ERROR_IO, "\"%s\" couldn't be read", path);
    }
    fclose(f);
    return ok;
}

/* Make `path` and the directories above it. 0 or an errno-style code. */
static int make_dirs(const char *path) {
    int err = plum_os_make_dir(path);
    if (err == 0 || (err == EEXIST && plum_os_is_dir(path))) {
        return 0;
    }
    if (err != ENOENT) {
        return err;
    }
    char *parent = plum_strdup(path);
    char *cut = NULL;
    for (char *p = parent; *p != '\0'; p++) {
        if ((*p == '/' || *p == '\\') && p[1] != '\0' && p != parent) {
            cut = p;
        }
    }
    if (cut == NULL) {
        plum_free(parent);
        return err;
    }
    *cut = '\0';
    err = make_dirs(parent);
    plum_free(parent);
    if (err != 0) {
        return err;
    }
    err = plum_os_make_dir(path);
    return err == 0 || (err == EEXIST && plum_os_is_dir(path)) ? 0 : err;
}

static bool file_write(void *ctx, const unsigned char *p, size_t len) {
    return fwrite(p, 1, len, (FILE *)ctx) == len;
}

/* ------------------------------------------------------------------ */
/* The functions                                                       */
/* ------------------------------------------------------------------ */

static bool get_limit(PlumNative *n, const char *fn, const PlumValue *args, int argc, int at,
                      int64_t fallback, uint64_t *out) {
    int64_t v = argc <= at || plum_is_none(args[at]) ? fallback : plum_as_int(args[at]);
    if (v < 1) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the limit must be at least 1 byte, not %lld", fn,
                                 (long long)v);
    }
    *out = (uint64_t)v;
    return true;
}

static bool get_level(PlumNative *n, const char *fn, const PlumValue *args, int argc, int at,
                      int *out) {
    int64_t v = argc <= at || plum_is_none(args[at]) ? 6 : plum_as_int(args[at]);
    if (v < 0 || v > 9) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the level must be 0 (none) to 9 (smallest), not %lld", fn,
                                 (long long)v);
    }
    *out = (int)v;
    return true;
}

/* A path argument, refusing empty paths and zero bytes. */
static const char *path_of(PlumNative *n, const char *fn, PlumValue v) {
    const PlumString *s = plum_as_string(v);
    if (s->len == 0) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s: a path is empty", fn);
        return NULL;
    }
    if (memchr(s->chars, '\0', s->len) != NULL) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s: a path contains a zero byte", fn);
        return NULL;
    }
    return s->chars;
}

/* The entries of a map of names to contents, checked, for tar and zip. */
static bool from_map(Archive *a, PlumValue map) {
    const PlumTable *t = plum_as_table(map);
    int64_t pos = 0;
    const PlumTableEntry *te;
    char s1[128];
    while ((te = plum_table_next(t, &pos)) != NULL) {
        const PlumString *k = plum_as_string(te->key), *v = plum_as_string(te->value);
        if (memchr(k->chars, 0, k->len) != NULL) {
            return bad(a, PLUM_ERROR_VALUE, "a name holds a zero byte");
        }
        bool dir = k->len > 0 && k->chars[k->len - 1] == '/';
        if (dir && v->len > 0) {
            return bad(a, PLUM_ERROR_VALUE,
                       "'%s' is a directory (it ends with '/'), so its "
                       "content must be \"\"",
                       shown(k->chars, s1, sizeof s1));
        }
        Entry *e =
            add_entry(a, k->chars, NULL, dir ? K_DIR : K_FILE, dir ? '5' : '0', v->len, false);
        if (e == NULL) {
            return false;
        }
        e->bytes = (const unsigned char *)v->chars;
        e->nbytes = v->len;
    }
    if (!check_entries(a)) {
        /* say it as a problem with the name given, not with an archive */
        char *at = strstr(a->why, "; nothing was unpacked");
        if (at != NULL) {
            *at = '\0';
        }
        return false;
    }
    return true;
}

/* tar(files) */
static bool a_tar(ARGS) {
    (void)argc;
    Archive a = {.fn = "archive.tar", .limit = PLUM_MAX_STRING};
    if (!from_map(&a, args[0])) {
        return archive_throw(n, &a);
    }
    PlumZBuffer out = {0};
    for (size_t i = 0; i < a.entries.len; i++) {
        const Entry *e = &a.entries.items[i];
        if (e->path[0] == '\0') {
            continue;
        }
        char *name = entry_name(e);
        tar_put(&out, name, e->kind, NULL, e->bytes, e->nbytes, false);
        plum_free(name);
        if (out.len > PLUM_MAX_STRING) {
            plum_z_buffer_free(&out);
            bad(&a, PLUM_ERROR_VALUE, "the archive is longer than a str can be");
            return archive_throw(n, &a);
        }
    }
    buf_put(&out, zeros, sizeof zeros);
    archive_free(&a);
    *result = plum_str_value((const char *)out.data, out.len);
    plum_z_buffer_free(&out);
    return true;
}

/* zip(files, level = 6) */
static bool a_zip(ARGS) {
    int level = 6;
    if (!get_level(n, "archive.zip", args, argc, 1, &level)) {
        return false;
    }
    Archive a = {.fn = "archive.zip", .limit = PLUM_MAX_STRING};
    if (!from_map(&a, args[0])) {
        return archive_throw(n, &a);
    }
    PlumZBuffer out = {0};
    Zip z = {{&out, NULL, 0, false}, {0}, 0};
    bool ok = true;
    for (size_t i = 0; i < a.entries.len && ok; i++) {
        const Entry *e = &a.entries.items[i];
        if (e->path[0] == '\0') {
            continue;
        }
        char *name = entry_name(e);
        ok = zip_put(&a, &z, name, e->kind, NULL, e->bytes, e->nbytes, false, level);
        plum_free(name);
    }
    ok = ok && zip_end(&a, &z);
    plum_z_buffer_free(&z.cd);
    if (ok && out.len > PLUM_MAX_STRING) {
        ok = bad(&a, PLUM_ERROR_VALUE, "the archive is longer than a str can be");
    }
    if (!ok) {
        plum_z_buffer_free(&out);
        return archive_throw(n, &a);
    }
    archive_free(&a);
    *result = plum_str_value((const char *)out.data, out.len);
    plum_z_buffer_free(&out);
    return true;
}

/* Read the entries of a tar, tar.gz or zip in memory (with their data, for
 * `keep`); a zip's data is left where it is. */
static bool read_any(Archive *a, const unsigned char *d, size_t len, bool keep) {
    if (is_zip(d, len)) {
        return zip_read(a, d, len);
    }
    Tar t;
    memset(&t, 0, sizeof t);
    t.a = a;
    t.on_entry = collect_entry;
    t.on_data = keep ? collect_data : NULL;
    bool ok = tar_read_bytes(&t, d, len);
    tar_free(&t);
    return ok;
}

/* The hard links' copies count against the limit too. */
static bool count_links(Archive *a) {
    for (size_t i = 0; i < a->entries.len; i++) {
        const Entry *e = &a->entries.items[i];
        if (e->kind == K_HARDLINK) {
            uint64_t size = a->entries.items[e->link_to].size;
            if (size > a->limit - a->total) {
                return bad(a, PLUM_ERROR_VALUE,
                           "the files are over the limit of %llu bytes (with the copies hard "
                           "links make); pass a larger limit if the archive is trusted",
                           (unsigned long long)a->limit);
            }
            a->total += size;
            a->entries.items[i].size = size;
        }
    }
    return true;
}

/* untar(data) and unzip(data): the files as a map. */
static bool unpack(PlumNative *n, const char *fn, const PlumValue *args, int argc, bool zip,
                   PlumValue *result) {
    uint64_t limit = 0;
    if (!get_limit(n, fn, args, argc, 1, LIMIT, &limit)) {
        return false;
    }
    const PlumString *s = plum_as_string(args[0]);
    const unsigned char *d = (const unsigned char *)s->chars;
    Archive a = {.fn = fn, .limit = limit < PLUM_MAX_STRING ? limit : PLUM_MAX_STRING};
    if (zip != is_zip(d, s->len)) {
        bad(&a, PLUM_ERROR_VALUE,
            zip ? "this isn't a zip archive: it doesn't start with a zip header"
                : "this is a zip archive; use unzip");
        return archive_throw(n, &a);
    }
    if (!read_any(&a, d, s->len, true) || !check_entries(&a) || !count_links(&a)) {
        return archive_throw(n, &a);
    }
    if (zip) {
        for (size_t i = 0; i < a.entries.len; i++) {
            Entry *e = &a.entries.items[i];
            if (e->kind == K_FILE && !zip_data(&a, d, s->len, e, buf_write, &e->data)) {
                return archive_throw(n, &a);
            }
        }
    }
    PlumTable *t = plum_native_new_map(n);
    for (size_t i = 0; i < a.entries.len; i++) {
        Entry *e = &a.entries.items[i];
        if (e->kind == K_HARDLINK) {
            const Entry *src = &a.entries.items[e->link_to];
            buf_put(&e->data, src->data.data, src->data.len);
        }
        if (e->kind == K_FILE || e->kind == K_HARDLINK) {
            plum_table_put(t, plum_str_value(e->path, strlen(e->path)),
                           plum_str_value(e->data.data != NULL ? (const char *)e->data.data : "",
                                          e->data.len));
        }
    }
    archive_free(&a);
    *result = plum_obj(&t->obj);
    return true;
}

static bool a_untar(ARGS) {
    return unpack(n, "archive.untar", args, argc, false, result);
}

static bool a_unzip(ARGS) {
    return unpack(n, "archive.unzip", args, argc, true, result);
}

/* entries(data): what an archive holds, unchecked. */
static bool a_entries(ARGS) {
    const char *fn = "archive.entries";
    uint64_t limit = 0;
    if (!get_limit(n, fn, args, argc, 1, FILE_LIMIT, &limit)) {
        return false;
    }
    const PlumString *s = plum_as_string(args[0]);
    Archive a = {.fn = fn, .limit = limit};
    if (!read_any(&a, (const unsigned char *)s->chars, s->len, false)) {
        return archive_throw(n, &a);
    }
    PlumList *list = plum_list_new(a.entries.len);
    for (size_t i = 0; i < a.entries.len; i++) {
        const Entry *e = &a.entries.items[i];
        PlumTable *m = plum_native_new_map(n);
        char size[24];
        snprintf(size, sizeof size, "%llu", (unsigned long long)e->size);
        const char *link = e->link != NULL ? e->link : "";
        plum_table_put(m, plum_str_value("name", 4), plum_str_value(e->name, strlen(e->name)));
        plum_table_put(m, plum_str_value("kind", 4),
                       plum_str_value(kind_names[e->kind], strlen(kind_names[e->kind])));
        plum_table_put(m, plum_str_value("size", 4), plum_str_value(size, strlen(size)));
        plum_table_put(m, plum_str_value("link", 4), plum_str_value(link, strlen(link)));
        plum_list_push(list, plum_obj(&m->obj));
    }
    archive_free(&a);
    *result = plum_obj(&list->obj);
    return true;
}

/* ---- extract ---------------------------------------------------------- */

typedef struct Extract {
    Archive *a;
    const char *dir;
    size_t index; /* the entry being written */
    FILE *file;
    char *path;
} Extract;

/* Copy the file at `from` to `to` (a hard link). */
static bool copy_file(Archive *a, const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (in == NULL) {
        return bad(a, PLUM_ERROR_IO, "\"%s\": %s", from, strerror(errno));
    }
    FILE *out = fopen(to, "wb");
    if (out == NULL) {
        int err = errno;
        fclose(in);
        return bad(a, PLUM_ERROR_IO, "\"%s\": %s", to, strerror(err));
    }
    unsigned char chunk[16384];
    size_t got;
    bool ok = true;
    while (ok && (got = fread(chunk, 1, sizeof chunk, in)) > 0) {
        ok = fwrite(chunk, 1, got, out) == got;
    }
    ok = ok && !ferror(in);
    fclose(in);
    ok = fclose(out) == 0 && ok;
    return ok || bad(a, PLUM_ERROR_IO, "\"%s\" couldn't be written", to);
}

/* Start writing entry `i` (its directory, its file, or its hard link). */
static bool start_entry(Extract *x, size_t i) {
    Archive *a = x->a;
    const Entry *e = &a->entries.items[i];
    x->index = i;
    if (e->path[0] == '\0' || e->kind == K_SYMLINK) {
        return true; /* the top directory; links come last */
    }
    char *path = join(x->dir, e->path);
    int err = 0;
    if (e->kind == K_DIR) {
        err = make_dirs(path);
    } else {
        char *slash = strrchr(path, '/');
        *slash = '\0';
        err = make_dirs(path);
        *slash = '/';
    }
    if (err != 0) {
        bool r = bad(a, PLUM_ERROR_IO, "\"%s\": %s", path, strerror(err));
        plum_free(path);
        return r;
    }
    if (plum_os_is_link(path)) {
        remove(path); /* replaced, not written through */
    }
    if (e->kind == K_HARDLINK) {
        char *from = join(x->dir, a->entries.items[e->link_to].path);
        bool ok = copy_file(a, from, path);
        plum_free(from);
        plum_free(path);
        return ok;
    }
    if (e->kind == K_FILE) {
        x->file = fopen(path, "wb");
        if (x->file == NULL) {
            bool r = bad(a, PLUM_ERROR_IO, "\"%s\": %s", path, strerror(errno));
            plum_free(path);
            return r;
        }
        x->path = path;
        return true;
    }
    plum_free(path);
    return true;
}

static bool end_file(Extract *x) {
    if (x->file == NULL) {
        return true;
    }
    bool ok = fclose(x->file) == 0;
    x->file = NULL;
    const Entry *e = &x->a->entries.items[x->index];
    if (ok && e->exec) {
        plum_os_set_executable(x->path);
    }
    if (!ok) {
        bad(x->a, PLUM_ERROR_IO, "\"%s\" couldn't be written", x->path);
    }
    plum_free(x->path);
    x->path = NULL;
    return ok;
}

/* The tar again, writing as it goes: every entry must be the one read
 * the first time. */
static bool write_entry(Tar *t, const char *name, const char *link, Kind kind, char type,
                        uint64_t size, bool exec) {
    (void)link;
    (void)type;
    (void)size;
    (void)exec;
    Extract *x = t->ctx;
    if (t->count >= x->a->entries.len || strcmp(x->a->entries.items[t->count].name, name) != 0 ||
        x->a->entries.items[t->count].kind != kind) {
        return bad(x->a, PLUM_ERROR_IO, "the archive changed while it was being extracted");
    }
    return start_entry(x, t->count);
}

static bool write_data(Tar *t, const unsigned char *p, size_t len) {
    Extract *x = t->ctx;
    if (x->file != NULL && fwrite(p, 1, len, x->file) != len) {
        return bad(x->a, PLUM_ERROR_IO, "\"%s\" couldn't be written", x->path);
    }
    return true;
}

static bool write_end(Tar *t) {
    return end_file(t->ctx);
}

/* Would anything be written through a link already on disk, or over a
 * directory there? A link where an entry goes is removed first instead. */
static bool check_disk(Archive *a, const char *dir) {
    char s1[128];
    for (size_t i = 0; i < a->entries.len; i++) {
        const Entry *e = &a->entries.items[i];
        if (e->path[0] == '\0') {
            continue;
        }
        char *full = join(dir, e->path);
        size_t base = strlen(full) - strlen(e->path);
        bool ok = true;
        /* the directories on the way (a link at the end is replaced, not followed) */
        for (char *p = full + base;; p++) {
            if (*p == '/' || *p == '\0') {
                char keep = *p;
                *p = '\0';
                if (keep == '/' && plum_os_is_link(full)) {
                    ok = bad(a, PLUM_ERROR_IO,
                             "'%s' is a symbolic link already in the directory, which the archive "
                             "would write through; nothing was unpacked",
                             shown(full + base, s1, sizeof s1));
                }
                *p = keep;
                if (!ok || keep == '\0') {
                    break;
                }
            }
        }
        if (ok && e->kind != K_DIR && plum_os_is_dir(full)) {
            ok = bad(a, PLUM_ERROR_IO,
                     "'%s' is a directory already there, and the archive has a file in its place; "
                     "nothing was unpacked",
                     shown(e->path, s1, sizeof s1));
        }
        plum_free(full);
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool a_extract(ARGS) {
    const char *fn = "archive.extract";
    uint64_t limit = 0;
    const char *path = path_of(n, fn, args[0]);
    const char *dir = path != NULL ? path_of(n, fn, args[1]) : NULL;
    if (dir == NULL || !get_limit(n, fn, args, argc, 2, FILE_LIMIT, &limit)) {
        return false;
    }
    Archive a = {.fn = fn, .limit = limit};
    PlumZBuffer data = {0};
    bool ok = read_file(&a, path, &data) && read_any(&a, data.data, data.len, false) &&
              check_entries(&a) && count_links(&a);
    bool zip = is_zip(data.data, data.len);
    /* A zip's data is checked (CRCs) before anything is written; a tar's
     * gzip was checked as it was read. */
    for (size_t i = 0; ok && zip && i < a.entries.len; i++) {
        if (a.entries.items[i].kind == K_FILE) {
            ok = zip_data(&a, data.data, data.len, &a.entries.items[i], NULL, NULL);
        }
    }
    if (ok && strcmp(plum_os_name(), "windows") == 0) {
        for (size_t i = 0; i < a.entries.len && ok; i++) {
            if (a.entries.items[i].kind == K_SYMLINK) {
                ok = bad(&a, PLUM_ERROR_IO,
                         "the archive holds symbolic links, which aren't made on Windows; nothing "
                         "was unpacked");
            }
        }
    }
    ok = ok && check_disk(&a, dir);
    if (ok) {
        int err = make_dirs(dir);
        if (err != 0) {
            ok = bad(&a, PLUM_ERROR_IO, "\"%s\": %s", dir, strerror(err));
        }
    }
    Extract x = {&a, dir, 0, NULL, NULL};
    if (ok && zip) {
        for (size_t i = 0; i < a.entries.len && ok; i++) {
            ok = start_entry(&x, i);
            if (ok && x.file != NULL) {
                ok = zip_data(&a, data.data, data.len, &a.entries.items[i], file_write, x.file);
                ok = end_file(&x) && ok;
            }
        }
    } else if (ok) {
        Tar t;
        memset(&t, 0, sizeof t);
        t.a = &a;
        t.ctx = &x;
        t.on_entry = write_entry;
        t.on_data = write_data;
        t.on_end = write_end;
        ok = tar_read_bytes(&t, data.data, data.len);
        tar_free(&t);
    }
    if (x.file != NULL) {
        fclose(x.file);
        plum_free(x.path);
    }
    /* the symbolic links, last, so nothing is written through them */
    for (size_t i = 0; i < a.entries.len && ok; i++) {
        const Entry *e = &a.entries.items[i];
        if (e->kind == K_SYMLINK) {
            char *at = join(dir, e->path);
            remove(at);
            int err = plum_os_make_link(e->link, at);
            if (err != 0) {
                ok = bad(&a, PLUM_ERROR_IO, "\"%s\": %s", at, strerror(err));
            }
            plum_free(at);
        }
    }
    plum_z_buffer_free(&data);
    if (!ok) {
        return archive_throw(n, &a);
    }
    PlumList *list = plum_list_new(a.entries.len);
    for (size_t i = 0; i < a.entries.len; i++) {
        const Entry *e = &a.entries.items[i];
        if (e->path[0] != '\0') {
            char *name = entry_name(e);
            plum_list_push(list, plum_str_value(name, strlen(name)));
            plum_free(name);
        }
    }
    archive_free(&a);
    *result = plum_obj(&list->obj);
    return true;
}

/* ---- create ----------------------------------------------------------- */

typedef struct Names {
    PLUM_ARRAY(char *) items;
} Names;

static void add_name(void *ctx, const char *name) {
    Names *names = ctx;
    plum_array_push(&names->items, plum_strdup(name));
}

static int by_name(const void *x, const void *y) {
    return strcmp(*(char *const *)x, *(char *const *)y);
}

/* The entries under `dir` (named from `prefix`), sorted, depth first. */
static bool walk(Archive *a, const char *dir, const char *prefix, const char *skip, int depth) {
    if (depth > MAX_DEPTH) {
        return bad(a, PLUM_ERROR_IO, "\"%s\" is over %d directories deep (a link loop?)", dir,
                   MAX_DEPTH);
    }
    Names names = {{0}};
    int err = plum_os_list_dir(dir, add_name, &names);
    if (err != 0) {
        plum_array_free(&names.items);
        return bad(a, PLUM_ERROR_IO, "\"%s\": %s", dir, strerror(err));
    }
    if (names.items.len > 1) {
        qsort(names.items.items, names.items.len, sizeof(char *), by_name);
    }
    bool ok = true;
    for (size_t i = 0; i < names.items.len; i++) {
        const char *name = names.items.items[i];
        if (!ok) {
            plum_free(names.items.items[i]);
            continue;
        }
        char *full = join(dir, name);
        char *rel = prefix[0] != '\0' ? join(prefix, name) : plum_strdup(name);
        Entry *e = NULL;
        if (strcmp(full, skip) == 0 ||
            (strncmp(full, "./", 2) == 0 && strcmp(full + 2, skip) == 0)) {
            /* the archive being made, from an earlier run */
        } else if (plum_os_is_link(full)) {
            char target[MAX_PATH + 1];
            err = plum_os_read_link(full, target, sizeof target);
            if (err != 0) {
                ok = bad(a, PLUM_ERROR_IO, "\"%s\": %s", full, strerror(err));
            } else {
                e = add_entry(a, rel, target, K_SYMLINK, '2', 0, false);
                ok = e != NULL;
            }
        } else if (plum_os_is_dir(full)) {
            ok = add_entry(a, rel, NULL, K_DIR, '5', 0, false) != NULL &&
                 walk(a, full, rel, skip, depth + 1);
        } else {
            e = add_entry(a, rel, NULL, K_FILE, '0', 0, plum_os_is_executable(full));
            ok = e != NULL;
        }
        if (e != NULL) {
            e->disk = plum_strdup(full);
        }
        plum_free(full);
        plum_free(rel);
        plum_free(names.items.items[i]);
    }
    plum_array_free(&names.items);
    return ok;
}

/* Hands a tar to deflate an entry at a time, reading each file as it comes. */
typedef struct Gen {
    Archive *a;
    size_t next;
    PlumZBuffer chunk;
    size_t pos;
    bool ended, failed;
} Gen;

static bool gen_fill(Gen *g) {
    Archive *a = g->a;
    g->chunk.len = 0;
    g->pos = 0;
    while (g->next < a->entries.len) {
        const Entry *e = &a->entries.items[g->next++];
        if (e->path[0] == '\0') {
            continue;
        }
        PlumZBuffer content = {0};
        if (e->kind == K_FILE && !read_file(a, e->disk, &content)) {
            g->failed = true;
            return false;
        }
        char *name = entry_name(e);
        tar_put(&g->chunk, name, e->kind, e->link, content.data, content.len, e->exec);
        plum_free(name);
        plum_z_buffer_free(&content);
        return true;
    }
    if (!g->ended) {
        g->ended = true;
        buf_put(&g->chunk, zeros, sizeof zeros);
        return true;
    }
    return false;
}

static ptrdiff_t gen_read(void *ctx, unsigned char *buf, size_t size) {
    Gen *g = ctx;
    while (g->pos == g->chunk.len) {
        if (!gen_fill(g)) {
            return g->failed ? -1 : 0;
        }
    }
    size_t k = g->chunk.len - g->pos < size ? g->chunk.len - g->pos : size;
    memcpy(buf, g->chunk.data + g->pos, k);
    g->pos += k;
    return (ptrdiff_t)k;
}

static bool ends_with(const char *s, const char *tail) {
    size_t n = strlen(s), t = strlen(tail);
    if (n < t) {
        return false;
    }
    for (size_t i = 0; i < t; i++) {
        char c = s[n - t + i];
        if ((c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c) != tail[i]) {
            return false;
        }
    }
    return true;
}

static bool a_create(ARGS) {
    const char *fn = "archive.create";
    int level = 6;
    const char *path = path_of(n, fn, args[0]);
    const char *dir = path != NULL ? path_of(n, fn, args[1]) : NULL;
    if (dir == NULL || !get_level(n, fn, args, argc, 2, &level)) {
        return false;
    }
    int format = ends_with(path, ".zip")                                 ? 'z'
                 : ends_with(path, ".tar.gz") || ends_with(path, ".tgz") ? 'g'
                 : ends_with(path, ".tar")                               ? 't'
                                                                         : 0;
    if (format == 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the archive's name ends with .tar, .tar.gz, .tgz or .zip, "
                                 "which says its format",
                                 fn);
    }
    if (!plum_os_is_dir(dir)) {
        return plum_native_throw(n, PLUM_ERROR_IO, "%s: \"%s\" isn't a directory", fn, dir);
    }
    Archive a = {.fn = fn, .limit = UINT64_MAX};
    /* The archive itself is left out if it is already there, when its path
     * is written as the walk writes it (dir/name). */
    bool ok = walk(&a, dir, "", path, 0) && check_entries(&a);
    if (!ok) {
        /* say it as a problem with the directory, not with an archive */
        char *at = strstr(a.why, "; nothing was unpacked");
        if (at != NULL) {
            memcpy(at, "; nothing was written", sizeof "; nothing was written");
        }
        return archive_throw(n, &a);
    }
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s(\"%s\"): %s", fn, path, strerror(errno));
        archive_free(&a);
        return false;
    }
    Gen g = {&a, 0, {0}, 0, false, false};
    if (format == 't') {
        while (ok && gen_fill(&g)) {
            ok = fwrite(g.chunk.data, 1, g.chunk.len, f) == g.chunk.len ||
                 bad(&a, PLUM_ERROR_IO, "\"%s\" couldn't be written", path);
        }
        ok = ok && !g.failed;
    } else if (format == 'g') {
        PlumZStream z = {0};
        z.read = gen_read;
        z.read_ctx = &g;
        z.write = file_write;
        z.write_ctx = f;
        if (plum_z_deflate(&z, PLUM_Z_GZIP, level) != PLUM_Z_OK) {
            ok = a.why[0] != '\0' ? false : bad(&a, PLUM_ERROR_IO, "\"%s\": %s", path, z.message);
        }
    } else {
        Zip z = {{NULL, f, 0, false}, {0}, 0};
        for (size_t i = 0; i < a.entries.len && ok; i++) {
            const Entry *e = &a.entries.items[i];
            if (e->path[0] == '\0') {
                continue;
            }
            PlumZBuffer content = {0};
            ok = e->kind != K_FILE || read_file(&a, e->disk, &content);
            char *name = entry_name(e);
            ok = ok &&
                 zip_put(&a, &z, name, e->kind, e->link, content.data, content.len, e->exec, level);
            plum_free(name);
            plum_z_buffer_free(&content);
        }
        ok = ok && zip_end(&a, &z);
        if (ok && z.out.failed) {
            ok = bad(&a, PLUM_ERROR_IO, "\"%s\" couldn't be written", path);
        }
        plum_z_buffer_free(&z.cd);
    }
    plum_z_buffer_free(&g.chunk);
    if (fclose(f) != 0 && ok) {
        ok = bad(&a, PLUM_ERROR_IO, "\"%s\" couldn't be written", path);
    }
    if (!ok) {
        remove(path);
        return archive_throw(n, &a);
    }
    archive_free(&a);
    *result = plum_none();
    return true;
}

static const PlumNativeFunction functions[] = {
    {"tar", "(files: map[str, str]) -> str", a_tar,
     "a tar archive of the files, name to content (a name ending in '/' is a directory)"},
    {"untar", "(data: str, limit: int = 67108864) -> map[str, str]", a_untar,
     "the files of a tar or tar.gz archive, checked, as name to content"},
    {"zip", "(files: map[str, str], level: int = 6) -> str", a_zip,
     "a zip archive of the files, each deflated (or stored, when that is smaller)"},
    {"unzip", "(data: str, limit: int = 67108864) -> map[str, str]", a_unzip,
     "the files of a zip archive, checked, as name to content"},
    {"entries", "(data: str, limit: int = 1073741824) -> list[map[str, str]]", a_entries,
     "what a tar, tar.gz or zip archive holds: each entry's name, kind, size and link, unchecked"},
    {"create", "(archive: str, dir: str, level: int = 6)", a_create,
     "pack everything in dir into a .tar, .tar.gz (.tgz) or .zip file"},
    {"extract", "(archive: str, dir: str, limit: int = 1073741824) -> list[str]", a_extract,
     "unpack a tar, tar.gz or zip file into dir, after checking all of it; the names written"},
};

const PlumNativeModule plum_module_archive = {
    "archive", "tar and zip archives: pack, unpack, list, create and extract safely",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
