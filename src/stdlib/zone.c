/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * plum.zone: the time zones under the datetime module (internal; the
 * datetime module is written in Plumlang, src/stdlib/plum/datetime.plum).
 *
 * A zone is named by text:
 *   ""                  the system's local time, through the C library
 *   "UTC", "Z"          UTC
 *   "+05:30", "-08"     a fixed offset from UTC
 *   "Europe/Paris"      a file of the system's time zone database (TZif,
 *                       RFC 8536), from TZDIR or /usr/share/zoneinfo
 *   "EST5EDT,M3.2.0,M11.1.0"  a POSIX TZ rule, the same on every system
 *
 * Zones read from files are kept for the rest of the run. Times are whole
 * seconds since 1970-01-01 00:00 UTC; offsets are seconds east of UTC.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "stdlib/native.h"

#include "util/alloc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if !defined(_WIN32)
#include <unistd.h>
#endif

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#define ABBR_SIZE 16
#define MAX_FILE  (1024 * 1024)

/* ------------------------------------------------------------------ */
/* Calendar arithmetic (proleptic Gregorian)                           */
/* ------------------------------------------------------------------ */

static int64_t floor_div(int64_t a, int64_t b) {
    int64_t q = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

/* Days since 1970-01-01 of a date. */
static int64_t days_from_civil(int64_t y, int m, int d) {
    y -= m <= 2;
    int64_t era = floor_div(y, 400);
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static int64_t year_of_days(int64_t z) {
    z += 719468;
    int64_t era = floor_div(z, 146097);
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t m = mp < 10 ? mp + 3 : mp - 9;
    return yoe + era * 400 + (m <= 2);
}

static bool is_leap(int64_t y) {
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static int days_in_month(int64_t y, int m) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && is_leap(y) ? 29 : days[m - 1];
}

/* ------------------------------------------------------------------ */
/* POSIX TZ rules: "CET-1CEST,M3.5.0,M10.5.0/3"                        */
/* ------------------------------------------------------------------ */

typedef struct RuleDate {
    char kind; /* 'J' (1 to 365, no Feb 29), 'N' (0 to 365), 'M' (month.week.day) */
    int n, month, week, weekday;
    int32_t time; /* seconds after local midnight; may be negative or past a day */
} RuleDate;

typedef struct Rule {
    char std_abbr[ABBR_SIZE];
    char dst_abbr[ABBR_SIZE];
    int32_t std_off; /* seconds east of UTC */
    int32_t dst_off;
    bool has_dst;
    RuleDate start, end;
} Rule;

static bool parse_abbr(const char **p, char *out) {
    const char *s = *p;
    size_t len = 0;
    if (*s == '<') {
        s++;
        while (s[len] != '>' && s[len] != '\0') {
            char c = s[len];
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '+' || c == '-')) {
                return false;
            }
            len++;
        }
        if (s[len] != '>' || len < 3 || len >= ABBR_SIZE) {
            return false;
        }
        memcpy(out, s, len);
        out[len] = '\0';
        *p = s + len + 1;
        return true;
    }
    while ((s[len] >= 'A' && s[len] <= 'Z') || (s[len] >= 'a' && s[len] <= 'z')) {
        len++;
    }
    if (len < 3 || len >= ABBR_SIZE) {
        return false;
    }
    memcpy(out, s, len);
    out[len] = '\0';
    *p = s + len;
    return true;
}

/* [+-]hh[:mm[:ss]], hours up to `max_hours`, as seconds. */
static bool parse_hms(const char **p, int max_hours, int32_t *out) {
    const char *s = *p;
    int sign = 1;
    if (*s == '+' || *s == '-') {
        sign = *s == '-' ? -1 : 1;
        s++;
    }
    int32_t parts[3] = {0, 0, 0};
    for (int i = 0; i < 3; i++) {
        if (i > 0) {
            if (*s != ':') {
                break;
            }
            s++;
        }
        int digits = 0;
        int32_t v = 0;
        while (*s >= '0' && *s <= '9' && digits < 3) {
            v = v * 10 + (*s - '0');
            s++;
            digits++;
        }
        if (digits == 0 || (i > 0 && (digits != 2 || v > 59))) {
            return false;
        }
        parts[i] = v;
    }
    if (parts[0] > max_hours) {
        return false;
    }
    *out = sign * (parts[0] * 3600 + parts[1] * 60 + parts[2]);
    *p = s;
    return true;
}

static bool parse_number(const char **p, int low, int high, int *out) {
    const char *s = *p;
    int v = 0, digits = 0;
    while (*s >= '0' && *s <= '9' && digits < 4) {
        v = v * 10 + (*s - '0');
        s++;
        digits++;
    }
    if (digits == 0 || v < low || v > high) {
        return false;
    }
    *out = v;
    *p = s;
    return true;
}

static bool parse_rule_date(const char **p, RuleDate *d) {
    const char *s = *p;
    memset(d, 0, sizeof *d);
    d->time = 2 * 3600;
    if (*s == 'J') {
        s++;
        d->kind = 'J';
        if (!parse_number(&s, 1, 365, &d->n)) {
            return false;
        }
    } else if (*s == 'M') {
        s++;
        d->kind = 'M';
        if (!parse_number(&s, 1, 12, &d->month) || *s++ != '.' ||
            !parse_number(&s, 1, 5, &d->week) || *s++ != '.' ||
            !parse_number(&s, 0, 6, &d->weekday)) {
            return false;
        }
    } else {
        d->kind = 'N';
        if (!parse_number(&s, 0, 365, &d->n)) {
            return false;
        }
    }
    if (*s == '/' && (s++, !parse_hms(&s, 167, &d->time))) {
        return false;
    }
    *p = s;
    return true;
}

static bool parse_rule(const char *text, Rule *r) {
    const char *p = text;
    memset(r, 0, sizeof *r);
    int32_t off = 0;
    if (!parse_abbr(&p, r->std_abbr) || !parse_hms(&p, 24, &off)) {
        return false;
    }
    r->std_off = -off; /* POSIX counts west of UTC */
    if (*p == '\0') {
        return true;
    }
    if (!parse_abbr(&p, r->dst_abbr)) {
        return false;
    }
    r->has_dst = true;
    r->dst_off = r->std_off + 3600;
    if (*p != ',' && *p != '\0') {
        if (!parse_hms(&p, 24, &off)) {
            return false;
        }
        r->dst_off = -off;
    }
    if (*p == '\0') {
        /* no dates: the United States' rules, as most systems assume */
        const char *us = "M3.2.0,M11.1.0";
        return parse_rule_date(&us, &r->start) && *us++ == ',' && parse_rule_date(&us, &r->end);
    }
    if (*p++ != ',' || !parse_rule_date(&p, &r->start) || *p++ != ',' ||
        !parse_rule_date(&p, &r->end)) {
        return false;
    }
    return *p == '\0';
}

/* When a rule's date comes in `year`, in seconds of local time since 1970. */
static int64_t rule_date_local(const RuleDate *d, int64_t year) {
    int64_t days;
    if (d->kind == 'J') {
        days = days_from_civil(year, 1, 1) + d->n - 1 + (is_leap(year) && d->n >= 60 ? 1 : 0);
    } else if (d->kind == 'N') {
        days = days_from_civil(year, 1, 1) + d->n;
    } else {
        int64_t first = days_from_civil(year, d->month, 1);
        int first_weekday = (int)((first % 7 + 7 + 4) % 7); /* 1970-01-01 was a Thursday */
        int day = 1 + (d->weekday - first_weekday + 7) % 7 + (d->week - 1) * 7;
        if (day > days_in_month(year, d->month)) {
            day -= 7;
        }
        days = first + day - 1;
    }
    return days * 86400 + d->time;
}

/* Is daylight saving time in force at `t` under `r`? */
static bool rule_is_dst(const Rule *r, int64_t t) {
    if (!r->has_dst) {
        return false;
    }
    int64_t year = year_of_days(floor_div(t + r->std_off, 86400));
    int64_t start = rule_date_local(&r->start, year) - r->std_off;
    int64_t end = rule_date_local(&r->end, year) - r->dst_off;
    if (start < end) {
        return t >= start && t < end;
    }
    return !(t >= end && t < start); /* the southern hemisphere: over the new year */
}

/* ------------------------------------------------------------------ */
/* Zones                                                               */
/* ------------------------------------------------------------------ */

typedef struct ZoneType {
    int32_t off;
    char abbr[ABBR_SIZE];
} ZoneType;

typedef struct Zone {
    char *name;
    int64_t *times; /* transitions, oldest first */
    uint8_t *types; /* the type in force from each transition */
    size_t count;
    ZoneType *kinds;
    size_t kind_count;
    bool has_rule; /* after the last transition (or always, with none) */
    Rule rule;
} Zone;

typedef struct Zones {
    Zone *items;
    size_t len;
    size_t cap;
} Zones;

static const char zones_key = 0;

static void zone_clear(Zone *z) {
    plum_free(z->name);
    plum_free(z->times);
    plum_free(z->types);
    plum_free(z->kinds);
}

static void zones_free(void *p) {
    Zones *zs = p;
    for (size_t i = 0; i < zs->len; i++) {
        zone_clear(&zs->items[i]);
    }
    plum_free(zs->items);
    plum_free(zs);
}

static int64_t be(const unsigned char *b, int size) {
    uint64_t v = 0;
    for (int i = 0; i < size; i++) {
        v = v << 8 | b[i];
    }
    if (size == 4) {
        return (int64_t)(int32_t)(uint32_t)v;
    }
    return (int64_t)v;
}

typedef struct Counts {
    size_t isut, isstd, leap, time, type, chars;
} Counts;

static bool read_counts(const unsigned char *b, size_t len, size_t at, Counts *c) {
    if (at > len || len - at < 44 || memcmp(b + at, "TZif", 4) != 0) {
        return false;
    }
    const unsigned char *h = b + at + 20;
    c->isut = (size_t)(uint32_t)be(h, 4);
    c->isstd = (size_t)(uint32_t)be(h + 4, 4);
    c->leap = (size_t)(uint32_t)be(h + 8, 4);
    c->time = (size_t)(uint32_t)be(h + 12, 4);
    c->type = (size_t)(uint32_t)be(h + 16, 4);
    c->chars = (size_t)(uint32_t)be(h + 20, 4);
    /* the file is at most MAX_FILE bytes, so these can't overflow */
    return c->isut <= MAX_FILE && c->isstd <= MAX_FILE && c->leap <= MAX_FILE &&
           c->time <= MAX_FILE && c->type <= 256 && c->type >= 1 && c->chars <= MAX_FILE;
}

static size_t block_size(const Counts *c, int time_size) {
    return c->time * (size_t)time_size + c->time + c->type * 6 + c->chars +
           c->leap * (size_t)(time_size + 4) + c->isstd + c->isut;
}

/* A TZif file's contents into `z`. */
static bool parse_tzif(const unsigned char *b, size_t len, Zone *z) {
    Counts c;
    if (!read_counts(b, len, 0, &c)) {
        return false;
    }
    size_t at = 44;
    int time_size = 4;
    if (b[4] >= '2') {
        /* skip the 32-bit data to the 64-bit header and data */
        at += block_size(&c, 4);
        if (!read_counts(b, len, at, &c)) {
            return false;
        }
        at += 44;
        time_size = 8;
    }
    if (len - at < block_size(&c, time_size)) {
        return false;
    }
    const unsigned char *times = b + at;
    const unsigned char *idx = times + c.time * (size_t)time_size;
    const unsigned char *info = idx + c.time;
    const unsigned char *chars = info + c.type * 6;
    z->count = c.time;
    z->times = plum_alloc_zeroed(c.time > 0 ? c.time : 1, sizeof *z->times);
    z->types = plum_alloc_zeroed(c.time > 0 ? c.time : 1, 1);
    z->kind_count = c.type;
    z->kinds = plum_alloc_zeroed(c.type, sizeof *z->kinds);
    for (size_t i = 0; i < c.time; i++) {
        z->times[i] = be(times + i * (size_t)time_size, time_size);
        z->types[i] = idx[i];
        if (idx[i] >= c.type || (i > 0 && z->times[i] <= z->times[i - 1])) {
            return false;
        }
    }
    for (size_t i = 0; i < c.type; i++) {
        const unsigned char *t = info + i * 6;
        int64_t off = be(t, 4);
        size_t desig = t[5];
        if (off < -25 * 3600 || off > 26 * 3600 || desig >= c.chars) {
            return false;
        }
        z->kinds[i].off = (int32_t)off;
        size_t k = 0;
        while (desig + k < c.chars && chars[desig + k] != '\0' && k < ABBR_SIZE - 1) {
            z->kinds[i].abbr[k] = (char)chars[desig + k];
            k++;
        }
    }
    if (time_size == 8) {
        /* the footer: a POSIX rule for times after the last transition */
        size_t foot = at + block_size(&c, 8);
        if (foot < len && b[foot] == '\n') {
            size_t end = foot + 1;
            while (end < len && b[end] != '\n') {
                end++;
            }
            char text[128];
            size_t tlen = end - foot - 1;
            if (end < len && tlen > 0 && tlen < sizeof text) {
                memcpy(text, b + foot + 1, tlen);
                text[tlen] = '\0';
                z->has_rule = parse_rule(text, &z->rule);
            }
        }
    }
    return true;
}

/* A name a zone file may have: letters, digits, _ - + and / between
 * them, no "." or ".." to climb out of the database. */
static bool file_name_ok(const char *name, size_t len) {
    if (len == 0 || len > 200 || name[0] == '/' || name[len - 1] == '/') {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        char c = name[i];
        bool word = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '_' || c == '-' || c == '+';
        if (!word && !(c == '/' && name[i + 1] != '/')) {
            return false;
        }
    }
    return true;
}

/* The whole of a file of at most MAX_FILE bytes, or NULL. */
static unsigned char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    size_t cap = 4096, used = 0;
    unsigned char *buf = plum_alloc(cap);
    for (;;) {
        if (used == cap) {
            if (cap >= MAX_FILE) {
                plum_free(buf);
                fclose(f);
                return NULL;
            }
            cap *= 2;
            buf = plum_realloc(buf, cap);
        }
        size_t got = fread(buf + used, 1, cap - used, f);
        used += got;
        if (got == 0) {
            break;
        }
    }
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad) {
        plum_free(buf);
        return NULL;
    }
    *len = used;
    return buf;
}

static bool load_file(const char *name, size_t len, Zone *z) {
    if (!file_name_ok(name, len)) {
        return false;
    }
    const char *dirs[] = {NULL, "/usr/share/zoneinfo", "/usr/lib/zoneinfo",
                          "/usr/share/lib/zoneinfo", "/etc/zoneinfo"};
    dirs[0] = getenv("TZDIR");
#if defined(_WIN32)
    size_t dir_count = 1; /* Windows has no database of its own */
#else
    size_t dir_count = sizeof dirs / sizeof dirs[0];
#endif
    for (size_t i = 0; i < dir_count; i++) {
        if (dirs[i] == NULL || dirs[i][0] == '\0') {
            continue;
        }
        char path[512];
        if (snprintf(path, sizeof path, "%s/%s", dirs[i], name) >= (int)sizeof path) {
            continue;
        }
        size_t size;
        unsigned char *bytes = read_file(path, &size);
        if (bytes == NULL) {
            continue;
        }
        bool ok = parse_tzif(bytes, size, z);
        plum_free(bytes);
        if (ok) {
            return true;
        }
        zone_clear(z);
        memset(z, 0, sizeof *z);
    }
    return false;
}

/* "+05:30", "-0800", "+09": a fixed offset. */
static bool parse_fixed(const char *s, int32_t *off) {
    if (*s != '+' && *s != '-') {
        return false;
    }
    int sign = *s == '-' ? -1 : 1;
    s++;
    int digits[4], count = 0;
    for (; *s != '\0'; s++) {
        if (*s == ':' && count == 2) {
            continue;
        }
        if (*s < '0' || *s > '9' || count == 4) {
            return false;
        }
        digits[count++] = *s - '0';
    }
    if (count != 2 && count != 4) {
        return false;
    }
    int hours = digits[0] * 10 + digits[1];
    int minutes = count == 4 ? digits[2] * 10 + digits[3] : 0;
    if (hours > 23 || minutes > 59) {
        return false;
    }
    *off = sign * (hours * 3600 + minutes * 60);
    return true;
}

/* The zone named `name`, loading it the first time; NULL (having thrown)
 * if there is none. "" is local time and doesn't come here. */
static Zone *find_zone(PlumNative *n, const char *who, const PlumString *name) {
    void **slot = plum_native_program_data(n, &zones_key, zones_free);
    if (*slot == NULL) {
        *slot = plum_alloc_zeroed(1, sizeof(Zones));
    }
    Zones *zs = *slot;
    for (size_t i = 0; i < zs->len; i++) {
        if (strcmp(zs->items[i].name, name->chars) == 0) {
            return &zs->items[i];
        }
    }
    if (name->len > 200 || memchr(name->chars, '\0', name->len) != NULL) {
        plum_native_throw(n, PLUM_ERROR_VALUE, "%s: '%.40s...' isn't a time zone", who,
                          name->chars);
        return NULL;
    }
    Zone z;
    memset(&z, 0, sizeof z);
    int32_t off = 0;
    bool ok = true;
    if (strcmp(name->chars, "UTC") == 0 || strcmp(name->chars, "Z") == 0) {
        z.has_rule = true;
        snprintf(z.rule.std_abbr, ABBR_SIZE, "UTC");
    } else if (parse_fixed(name->chars, &off)) {
        z.has_rule = true;
        z.rule.std_off = off;
        snprintf(z.rule.std_abbr, ABBR_SIZE, "%s", name->chars);
    } else if (!load_file(name->chars, name->len, &z)) {
        ok = parse_rule(name->chars, &z.rule);
        z.has_rule = ok;
    }
    if (!ok) {
#if defined(_WIN32)
        const char *where = ": Windows has no time zone database, so set TZDIR to one, or use";
#else
        const char *where = " in the time zone database (TZDIR or /usr/share/zoneinfo); use a "
                            "name like Europe/Paris,";
#endif
        plum_native_throw(n, PLUM_ERROR_VALUE,
                          "%s: there is no time zone '%s'%s UTC, an offset like +05:30, or a "
                          "POSIX rule like EST5EDT,M3.2.0,M11.1.0",
                          who, name->chars, where);
        return NULL;
    }
    z.name = plum_strndup(name->chars, name->len);
    if (zs->len == zs->cap) {
        zs->cap = zs->cap < 8 ? 8 : zs->cap * 2;
        zs->items = plum_realloc_array(zs->items, zs->cap, sizeof *zs->items);
    }
    zs->items[zs->len++] = z;
    return &zs->items[zs->len - 1];
}

/* The offset and abbreviation of `z` at `t`. */
static void zone_at(const Zone *z, int64_t t, int32_t *off, const char **abbr) {
    if (z->count == 0 || t >= z->times[z->count - 1]) {
        if (z->has_rule) {
            bool dst = rule_is_dst(&z->rule, t);
            *off = dst ? z->rule.dst_off : z->rule.std_off;
            *abbr = dst ? z->rule.dst_abbr : z->rule.std_abbr;
            return;
        }
        if (z->count == 0) {
            *off = z->kinds[0].off;
            *abbr = z->kinds[0].abbr;
            return;
        }
    }
    const ZoneType *k = &z->kinds[0]; /* before the first transition */
    if (t >= z->times[0]) {
        size_t lo = 0, hi = z->count; /* the last transition at or before t */
        while (hi - lo > 1) {
            size_t mid = lo + (hi - lo) / 2;
            if (z->times[mid] <= t) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        k = &z->kinds[z->types[lo]];
    }
    *off = k->off;
    *abbr = k->abbr;
}

/* Local time, through the C library: false if it can't show `t`. */
static bool local_at(int64_t t, int32_t *off, char *abbr, size_t size) {
    /* some C libraries (Windows') can't go before 1970 or far ahead: use
     * the nearest time they can, which keeps the offsets of the day */
    if (t < 0) {
        t = 0;
    } else if (t > 32503680000LL) {
        t = 32503680000LL; /* the year 3000 */
    }
    time_t secs = (time_t)t;
    struct tm *tm = localtime(&secs);
    if (tm == NULL) {
        return false;
    }
    struct tm local = *tm;
    int64_t wall =
        days_from_civil((int64_t)local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) * 86400 +
        local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
    *off = (int32_t)(wall - t);
    if (strftime(abbr, size, "%Z", &local) == 0) {
        abbr[0] = '\0';
    }
    return true;
}

static bool zone_lookup(PlumNative *n, const char *who, const PlumValue *args, int32_t *off,
                        char *abbr, size_t size) {
    const PlumString *name = plum_as_string(args[0]);
    int64_t t = plum_as_int(args[1]);
    if (name->len == 0) {
        if (!local_at(t, off, abbr, size)) {
            return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: local time can't be shown here",
                                     who);
        }
        return true;
    }
    Zone *z = find_zone(n, who, name);
    if (z == NULL) {
        return false;
    }
    const char *a = "";
    zone_at(z, t, off, &a);
    snprintf(abbr, size, "%s", a);
    return true;
}

/* load(name): the name, if there is such a zone; else a ValueError. */
static bool z_load(ARGS) {
    (void)argc;
    const PlumString *name = plum_as_string(args[0]);
    if (name->len > 0 && find_zone(n, "zone", name) == NULL) {
        return false;
    }
    *result = plum_obj(&plum_string_new(name->chars, name->len)->obj);
    return true;
}

static bool z_offset(ARGS) {
    (void)argc;
    int32_t off = 0;
    char abbr[64];
    if (!zone_lookup(n, "offset", args, &off, abbr, sizeof abbr)) {
        return false;
    }
    *result = plum_int(off);
    return true;
}

static bool z_abbrev(ARGS) {
    (void)argc;
    int32_t off = 0;
    char abbr[64];
    if (!zone_lookup(n, "abbrev", args, &off, abbr, sizeof abbr)) {
        return false;
    }
    *result = plum_str_value(abbr, strlen(abbr));
    return true;
}

/* local_name(): the local zone's name in the database, if it can be told. */
static bool z_local_name(ARGS) {
    (void)n;
    (void)args;
    (void)argc;
    const char *tz = getenv("TZ");
    if (tz != NULL && tz[0] == ':') {
        tz++;
    }
    if (tz != NULL && tz[0] != '\0') {
        *result = plum_str_value(tz, strlen(tz));
        return true;
    }
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
    char link[512];
    ssize_t len = readlink("/etc/localtime", link, sizeof link - 1);
    if (len > 0) {
        link[len] = '\0';
        const char *at = strstr(link, "zoneinfo/");
        if (at != NULL && at[9] != '\0') {
            *result = plum_str_value(at + 9, strlen(at + 9));
            return true;
        }
    }
#endif
    *result = plum_str_value("local", 5);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"load", "(name: str) -> str", z_load, "the zone's name, or a ValueError if there's none"},
    {"offset", "(name: str, t: int) -> int", z_offset,
     "seconds east of UTC in the zone at t (\"\": local time)"},
    {"abbrev", "(name: str, t: int) -> str", z_abbrev, "the zone's abbreviation at t"},
    {"local_name", "() -> str", z_local_name, "the local zone's name, or \"local\""},
};

const PlumNativeModule plum_module_zone = {
    "plum.zone", "time zones for the datetime module (internal)",
    functions,   sizeof functions / sizeof functions[0],
    NULL,        0,
};
