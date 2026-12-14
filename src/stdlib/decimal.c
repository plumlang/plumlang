/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * plum.decimal: the arithmetic under the decimal module
 * (src/stdlib/plum/decimal.plum), which only modules built into plum may
 * seed.
 *
 * A decimal travels as its text, "-12.30": a sign, the digits and, when
 * it has places, a point. Inside, it is a coefficient of decimal digits
 * and a scale, the count of them after the point, so 12.30 is 1230 and 2:
 * exact, and it keeps the places it was written with. Every function
 * reads its arguments as text and checks them, so what isn't a number is
 * an error, never a wrong read.
 *
 * + - and * are exact. Division rounds, to a number of places or, for /,
 * to DIGITS significant digits; long division is Knuth's algorithm D on
 * limbs of nine decimal digits. A number has at most MAX_DIGITS digits
 * in its coefficient and after its point.
 */
#include "stdlib/native.h"

#include "util/alloc.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#define MAX_DIGITS 10000
#define BASE       1000000000u /* a limb: nine decimal digits */

typedef enum Mode { HALF_EVEN, HALF_UP, DOWN, UP } Mode;

typedef struct Dec {
    char *d;      /* the coefficient's digits, '0' to '9', no leading zero but in "0" */
    size_t len;   /* how many */
    size_t scale; /* how many of them are after the point */
    bool neg;
} Dec;

static void dec_free(Dec *x) {
    plum_free(x->d);
    x->d = NULL;
}

/* Take leading zeros off; zero is "0" and never negative. */
static void normalise(Dec *x) {
    size_t z = 0;
    while (z + 1 < x->len && x->d[z] == '0') {
        z++;
    }
    if (z > 0) {
        memmove(x->d, x->d + z, x->len - z);
        x->len -= z;
    }
    if (x->len == 1 && x->d[0] == '0') {
        x->neg = false;
    }
}

static bool is_zero(const Dec *x) {
    return x->len == 1 && x->d[0] == '0';
}

/* A Dec of `len` digits, all '0'. */
static Dec dec_zeros(size_t len, size_t scale, bool neg) {
    Dec x = {plum_alloc(len > 0 ? len : 1), len > 0 ? len : 1, scale, neg};
    memset(x.d, '0', x.len);
    return x;
}

/* x's coefficient with `more` zeros after it (its scale grows by them). */
static Dec widen(const Dec *x, size_t more) {
    Dec y = dec_zeros(x->len + more, x->scale + more, x->neg);
    memcpy(y.d, x->d, x->len);
    normalise(&y);
    return y;
}

/* ---- Text ------------------------------------------------------------- */

typedef enum Read { READ_OK, READ_SYNTAX, READ_SIZE } Read;

static bool digit(char c) {
    return c >= '0' && c <= '9';
}

/*
 * Read a number: a sign, digits with an optional point (and `_` between
 * digits), then an optional exponent, e or E with a sign and digits.
 */
static Read read_dec(const char *s, size_t n, Dec *out) {
    size_t i = 0;
    bool neg = false;
    if (i < n && (s[i] == '+' || s[i] == '-')) {
        neg = s[i] == '-';
        i++;
    }
    char *d = plum_alloc(n + 1);
    size_t len = 0, frac = 0;
    bool point = false;
    for (; i < n; i++) {
        if (digit(s[i])) {
            d[len++] = s[i];
            frac += point;
        } else if (s[i] == '_' && i > 0 && digit(s[i - 1]) && i + 1 < n && digit(s[i + 1])) {
            continue;
        } else if (s[i] == '.' && !point) {
            point = true;
        } else {
            break;
        }
    }
    long long exp = 0;
    if (len > 0 && i < n && (s[i] == 'e' || s[i] == 'E')) {
        i++;
        bool eneg = false;
        if (i < n && (s[i] == '+' || s[i] == '-')) {
            eneg = s[i] == '-';
            i++;
        }
        size_t start = i;
        for (; i < n && digit(s[i]); i++) {
            if (exp < 100000000) {
                exp = exp * 10 + (s[i] - '0');
            }
        }
        if (i == start) {
            plum_free(d);
            return READ_SYNTAX;
        }
        exp = eneg ? -exp : exp;
    }
    if (len == 0 || i != n) {
        plum_free(d);
        return READ_SYNTAX;
    }
    Dec x = {d, len, 0, neg};
    long long scale = (long long)frac - exp;
    normalise(&x);
    if (scale < 0) {
        if (is_zero(&x)) {
            scale = 0;
        } else if (-scale > MAX_DIGITS) {
            dec_free(&x);
            return READ_SIZE;
        } else {
            Dec y = widen(&x, (size_t)-scale);
            dec_free(&x);
            x = y;
            x.scale = 0;
            scale = 0;
        }
    }
    if (scale > MAX_DIGITS || x.len > MAX_DIGITS) {
        dec_free(&x);
        return READ_SIZE;
    }
    x.scale = (size_t)scale;
    *out = x;
    return READ_OK;
}

static bool too_large(PlumNative *n) {
    return plum_native_throw(n, PLUM_ERROR_VALUE,
                             "the Decimal would have more than %d digits, the most it can hold",
                             MAX_DIGITS);
}

/* Argument `i` as a Dec. */
static bool arg_dec(PlumNative *n, const PlumValue *args, int i, Dec *out) {
    const PlumString *s = plum_as_string(args[i]);
    Read r = read_dec(s->chars, s->len, out);
    if (r == READ_SIZE) {
        return too_large(n);
    }
    if (r != READ_OK) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "not a Decimal: make one with Decimal(text)");
    }
    return true;
}

static bool arg_decs(PlumNative *n, const PlumValue *args, Dec *a, Dec *b) {
    if (!arg_dec(n, args, 0, a)) {
        return false;
    }
    if (!arg_dec(n, args, 1, b)) {
        dec_free(a);
        return false;
    }
    return true;
}

/* `x` as text in *result, if it isn't too large; frees x. */
static bool give(PlumNative *n, Dec *x, PlumValue *result) {
    normalise(x);
    if (x->len > MAX_DIGITS || x->scale > MAX_DIGITS) {
        dec_free(x);
        return too_large(n);
    }
    size_t whole = x->len > x->scale ? x->len - x->scale : 0;
    size_t size = (x->neg ? 1 : 0) + (whole > 0 ? whole : 1) + (x->scale > 0 ? 1 + x->scale : 0);
    char *t = plum_alloc(size);
    size_t at = 0;
    if (x->neg) {
        t[at++] = '-';
    }
    if (whole > 0) {
        memcpy(t + at, x->d, whole);
        at += whole;
    } else {
        t[at++] = '0';
    }
    if (x->scale > 0) {
        t[at++] = '.';
        size_t lead = x->scale - (x->len - whole); /* zeros between the point and the digits */
        memset(t + at, '0', lead);
        at += lead;
        memcpy(t + at, x->d + whole, x->len - whole);
        at += x->len - whole;
    }
    *result = plum_str_value(t, at);
    plum_free(t);
    dec_free(x);
    return true;
}

/* ---- Magnitudes as digits ------------------------------------------------ */

/* Compare two coefficients of the same scale. */
static int cmp_digits(const char *a, size_t na, const char *b, size_t nb) {
    if (na != nb) {
        return na < nb ? -1 : 1;
    }
    int c = memcmp(a, b, na);
    return c < 0 ? -1 : c > 0 ? 1 : 0;
}

/* Bring a and b to the same scale (into new Decs). */
static void align(const Dec *a, const Dec *b, Dec *a2, Dec *b2) {
    size_t s = a->scale > b->scale ? a->scale : b->scale;
    *a2 = widen(a, s - a->scale);
    *b2 = widen(b, s - b->scale);
}

/* a + b or a - b (b negated), exact. */
static Dec dec_add(const Dec *a, const Dec *b, bool negate_b) {
    Dec x, y;
    align(a, b, &x, &y);
    bool yneg = !is_zero(&y) && (y.neg != negate_b);
    size_t len = (x.len > y.len ? x.len : y.len) + 1;
    Dec r = dec_zeros(len, x.scale, x.neg);
    if (x.neg == yneg) {
        int carry = 0;
        for (size_t i = 0; i < len; i++) {
            int s = carry;
            s += i < x.len ? x.d[x.len - 1 - i] - '0' : 0;
            s += i < y.len ? y.d[y.len - 1 - i] - '0' : 0;
            r.d[len - 1 - i] = (char)('0' + s % 10);
            carry = s / 10;
        }
    } else {
        int c = cmp_digits(x.d, x.len, y.d, y.len);
        const Dec *big = c >= 0 ? &x : &y, *small = c >= 0 ? &y : &x;
        r.neg = c >= 0 ? x.neg : yneg;
        int borrow = 0;
        for (size_t i = 0; i < len; i++) {
            int s = (i < big->len ? big->d[big->len - 1 - i] - '0' : 0) - borrow;
            s -= i < small->len ? small->d[small->len - 1 - i] - '0' : 0;
            borrow = s < 0;
            r.d[len - 1 - i] = (char)('0' + (s + 10) % 10);
        }
    }
    dec_free(&x);
    dec_free(&y);
    normalise(&r);
    return r;
}

/* ---- Magnitudes as limbs of nine digits ------------------------------------ */

typedef struct Limbs {
    uint32_t *d; /* least significant first */
    size_t n;
} Limbs;

static size_t top(const uint32_t *d, size_t n) {
    while (n > 0 && d[n - 1] == 0) {
        n--;
    }
    return n;
}

static Limbs to_limbs(const char *s, size_t len) {
    Limbs l = {plum_alloc_zeroed(len / 9 + 1, sizeof(uint32_t)), 0};
    for (size_t end = len; end > 0;) {
        size_t start = end >= 9 ? end - 9 : 0;
        uint32_t v = 0;
        for (size_t i = start; i < end; i++) {
            v = v * 10 + (uint32_t)(s[i] - '0');
        }
        l.d[l.n++] = v;
        end = start;
    }
    l.n = top(l.d, l.n);
    return l;
}

/* The limbs' digits as a coefficient. */
static Dec from_limbs(const Limbs *l, size_t scale, bool neg) {
    size_t n = top(l->d, l->n);
    if (n == 0) {
        return dec_zeros(1, scale, false);
    }
    Dec x = dec_zeros(n * 9, scale, neg);
    for (size_t i = 0; i < n; i++) {
        uint32_t v = l->d[i];
        for (int k = 0; k < 9; k++) {
            x.d[x.len - 1 - i * 9 - (size_t)k] = (char)('0' + v % 10);
            v /= 10;
        }
    }
    normalise(&x);
    return x;
}

/* u / v and u % v (v not zero), by Knuth's algorithm D in base 10^9. */
static void ldivmod(const Limbs *u, const Limbs *v, Limbs *q, Limbs *r) {
    size_t nu = top(u->d, u->n), nv = top(v->d, v->n);
    q->d = plum_alloc_zeroed(nu + 1, sizeof(uint32_t));
    q->n = nu + 1;
    r->d = plum_alloc_zeroed(nv + 1, sizeof(uint32_t));
    r->n = nv;
    if (nu < nv) {
        if (nu > 0) {
            memcpy(r->d, u->d, nu * sizeof(uint32_t));
        }
        q->n = 0;
        return;
    }
    if (nv == 1) {
        uint64_t rem = 0;
        for (size_t i = nu; i-- > 0;) {
            uint64_t cur = rem * BASE + u->d[i];
            q->d[i] = (uint32_t)(cur / v->d[0]);
            rem = cur % v->d[0];
        }
        r->d[0] = (uint32_t)rem;
        q->n = top(q->d, nu);
        return;
    }
    /* Normalise: scale both so the divisor's top limb is at least BASE / 2. */
    uint64_t f = BASE / ((uint64_t)v->d[nv - 1] + 1);
    uint32_t *un = plum_alloc_zeroed(nu + 1, sizeof(uint32_t));
    uint32_t *vn = plum_alloc_zeroed(nv, sizeof(uint32_t));
    uint64_t carry = 0;
    for (size_t i = 0; i < nu; i++) {
        uint64_t t = u->d[i] * f + carry;
        un[i] = (uint32_t)(t % BASE);
        carry = t / BASE;
    }
    un[nu] = (uint32_t)carry;
    carry = 0;
    for (size_t i = 0; i < nv; i++) {
        uint64_t t = v->d[i] * f + carry;
        vn[i] = (uint32_t)(t % BASE);
        carry = t / BASE;
    }
    uint64_t vtop = vn[nv - 1], vnext = vn[nv - 2];
    for (size_t j = nu - nv + 1; j-- > 0;) {
        uint64_t num = (uint64_t)un[j + nv] * BASE + un[j + nv - 1];
        uint64_t qhat = num / vtop, rhat = num % vtop;
        if (qhat >= BASE) {
            qhat = BASE - 1;
            rhat = num - qhat * vtop;
        }
        while (rhat < BASE && qhat * vnext > rhat * BASE + un[j + nv - 2]) {
            qhat--;
            rhat += vtop;
        }
        /* un[j..j+nv] -= qhat * vn */
        uint64_t mc = 0;
        int64_t borrow = 0;
        for (size_t i = 0; i < nv; i++) {
            uint64_t p = qhat * vn[i] + mc;
            mc = p / BASE;
            int64_t s = (int64_t)un[i + j] - (int64_t)(p % BASE) - borrow;
            borrow = s < 0;
            un[i + j] = (uint32_t)(s < 0 ? s + BASE : s);
        }
        int64_t s = (int64_t)un[j + nv] - (int64_t)mc - borrow;
        un[j + nv] = (uint32_t)(s < 0 ? s + BASE : s);
        if (s < 0) {
            /* one too many: add the divisor back */
            qhat--;
            uint64_t c = 0;
            for (size_t i = 0; i < nv; i++) {
                uint64_t t = (uint64_t)un[i + j] + vn[i] + c;
                un[i + j] = (uint32_t)(t % BASE);
                c = t / BASE;
            }
            un[j + nv] = (uint32_t)(((uint64_t)un[j + nv] + c) % BASE);
        }
        q->d[j] = (uint32_t)qhat;
    }
    q->n = top(q->d, nu - nv + 1);
    /* the remainder is un[0..nv) / f */
    uint64_t rem = 0;
    for (size_t i = nv; i-- > 0;) {
        uint64_t cur = rem * BASE + un[i];
        r->d[i] = (uint32_t)(cur / f);
        rem = cur % f;
    }
    r->n = top(r->d, nv);
    plum_free(un);
    plum_free(vn);
}

static int cmp_limbs(const Limbs *a, const Limbs *b) {
    size_t na = top(a->d, a->n), nb = top(b->d, b->n);
    if (na != nb) {
        return na < nb ? -1 : 1;
    }
    for (size_t i = na; i-- > 0;) {
        if (a->d[i] != b->d[i]) {
            return a->d[i] < b->d[i] ? -1 : 1;
        }
    }
    return 0;
}

/* Add one to a coefficient (it may gain a digit). */
static void bump(Dec *x) {
    size_t i = x->len;
    while (i > 0 && x->d[i - 1] == '9') {
        x->d[--i] = '0';
    }
    if (i > 0) {
        x->d[i - 1]++;
        return;
    }
    char *d = plum_alloc(x->len + 1);
    d[0] = '1';
    memcpy(d + 1, x->d, x->len);
    plum_free(x->d);
    x->d = d;
    x->len++;
}

/* Should a quotient go up one, for its remainder r of divisor v? */
static bool round_up(Mode mode, const Limbs *r, const Limbs *v, bool odd) {
    if (top(r->d, r->n) == 0 || mode == DOWN) {
        return false;
    }
    if (mode == UP) {
        return true;
    }
    /* compare 2r with v */
    size_t nr = top(r->d, r->n);
    Limbs twice = {plum_alloc_zeroed(nr + 1, sizeof(uint32_t)), nr + 1};
    uint64_t carry = 0;
    for (size_t i = 0; i < nr; i++) {
        uint64_t t = (uint64_t)r->d[i] * 2 + carry;
        twice.d[i] = (uint32_t)(t % BASE);
        carry = t / BASE;
    }
    twice.d[nr] = (uint32_t)carry;
    int c = cmp_limbs(&twice, v);
    plum_free(twice.d);
    return c > 0 || (c == 0 && (mode == HALF_UP || odd));
}

/*
 * a / b rounded to `places` places by `mode` (b not zero). *exact says
 * whether nothing was rounded away.
 */
static Dec dec_div(const Dec *a, const Dec *b, size_t places, Mode mode, bool *exact) {
    /* a / b = (A / B) * 10^(sb - sa); to `places` places that is
     * A * 10^(places + sb - sa) / B */
    long long e = (long long)places + (long long)b->scale - (long long)a->scale;
    Dec num = widen(a, e > 0 ? (size_t)e : 0);
    Dec den = widen(b, e < 0 ? (size_t)-e : 0);
    Limbs u = to_limbs(num.d, num.len), v = to_limbs(den.d, den.len), q, r;
    ldivmod(&u, &v, &q, &r);
    Dec x = from_limbs(&q, places, false);
    x.neg = a->neg != b->neg; /* a zero quotient may round up to -0.01 */
    bool odd = (x.d[x.len - 1] - '0') % 2 == 1;
    *exact = top(r.d, r.n) == 0;
    if (round_up(mode, &r, &v, odd)) {
        bump(&x);
    }
    normalise(&x);
    plum_free(u.d);
    plum_free(v.d);
    plum_free(q.d);
    plum_free(r.d);
    dec_free(&num);
    dec_free(&den);
    return x;
}

/* x rounded (or padded) to `places` places. */
static Dec quantize(const Dec *x, size_t places, Mode mode) {
    if (places >= x->scale) {
        return widen(x, places - x->scale);
    }
    size_t drop = x->scale - places;
    /* the digits kept, and the first one dropped and whether any after it is not 0 */
    size_t keep = x->len > drop ? x->len - drop : 0;
    int first = x->len >= drop ? x->d[keep] - '0' : 0;
    bool rest = false;
    for (size_t i = (x->len >= drop ? keep + 1 : 0); i < x->len; i++) {
        rest = rest || x->d[i] != '0';
    }
    Dec y = dec_zeros(keep > 0 ? keep : 1, places, x->neg);
    if (keep > 0) {
        memcpy(y.d, x->d, keep);
    }
    bool odd = (y.d[y.len - 1] - '0') % 2 == 1;
    bool up = mode == UP          ? first != 0 || rest
              : mode == HALF_UP   ? first >= 5
              : mode == HALF_EVEN ? first > 5 || (first == 5 && (rest || odd))
                                  : false;
    if (up) {
        bump(&y);
    }
    normalise(&y);
    return y;
}

static Mode mode_of(PlumValue v) {
    int64_t m = plum_as_int(v);
    return m == 1 ? HALF_UP : m == 2 ? DOWN : m == 3 ? UP : HALF_EVEN;
}

static bool check_places(PlumNative *n, const char *fn, int64_t places) {
    if (places < 0 || places > MAX_DIGITS) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: places must be from 0 to %d, not %lld",
                                 fn, MAX_DIGITS, (long long)places);
    }
    return true;
}

static bool zero_division(PlumNative *n) {
    return plum_native_throw(n, PLUM_ERROR_ZERO_DIVISION, "Decimal: division by zero");
}

/* The digits of |v|. */
static Dec dec_of_int(int64_t v, size_t scale) {
    uint64_t mag = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
    char buf[24];
    size_t at = sizeof buf;
    do {
        buf[--at] = (char)('0' + mag % 10);
        mag /= 10;
    } while (mag > 0);
    Dec x = dec_zeros(sizeof buf - at, scale, v < 0);
    memcpy(x.d, buf + at, x.len);
    normalise(&x);
    return x;
}

/* The integer x->d[0..len) (no point) as an int, if it fits. */
static bool int_of(const Dec *x, size_t len, int64_t *out) {
    uint64_t limit = x->neg ? (uint64_t)1 << 63 : ((uint64_t)1 << 63) - 1, v = 0;
    for (size_t i = 0; i < len; i++) {
        uint64_t dgt = (uint64_t)(x->d[i] - '0');
        if (v > (limit - dgt) / 10) {
            return false;
        }
        v = v * 10 + dgt;
    }
    *out = x->neg ? (v == (uint64_t)1 << 63 ? INT64_MIN : -(int64_t)v) : (int64_t)v;
    return true;
}

/* ---- The functions -------------------------------------------------------- */

/* parse(text: str) -> str */
static bool d_parse(ARGS) {
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    Dec x;
    Read r = read_dec(s->chars, s->len, &x);
    if (r == READ_SIZE) {
        return too_large(n);
    }
    if (r != READ_OK) {
        return plum_native_throw(n, PLUM_ERROR_PARSE, "Decimal: \"%.40s%s\" is not a number",
                                 s->chars, s->len > 40 ? "..." : "");
    }
    return give(n, &x, result);
}

/* from_int(value: int) -> str */
static bool d_from_int(ARGS) {
    (void)argc;
    Dec x = dec_of_int(plum_as_int(args[0]), 0);
    return give(n, &x, result);
}

/* from_units(units: int, places: int) -> str */
static bool d_from_units(ARGS) {
    (void)argc;
    int64_t places = plum_as_int(args[1]);
    if (!check_places(n, "decimal.from_units", places)) {
        return false;
    }
    Dec x = dec_of_int(plum_as_int(args[0]), (size_t)places);
    return give(n, &x, result);
}

/* add(a: str, b: str) -> str, and sub */
static bool d_add(ARGS) {
    (void)argc;
    Dec a, b;
    if (!arg_decs(n, args, &a, &b)) {
        return false;
    }
    Dec r = dec_add(&a, &b, false);
    dec_free(&a);
    dec_free(&b);
    return give(n, &r, result);
}

static bool d_sub(ARGS) {
    (void)argc;
    Dec a, b;
    if (!arg_decs(n, args, &a, &b)) {
        return false;
    }
    Dec r = dec_add(&a, &b, true);
    dec_free(&a);
    dec_free(&b);
    return give(n, &r, result);
}

/* mul(a: str, b: str) -> str: exact, with the places of both */
static bool d_mul(ARGS) {
    (void)argc;
    Dec a, b;
    if (!arg_decs(n, args, &a, &b)) {
        return false;
    }
    if (a.len + b.len > MAX_DIGITS + 1 || a.scale + b.scale > MAX_DIGITS) {
        dec_free(&a);
        dec_free(&b);
        return too_large(n);
    }
    Limbs x = to_limbs(a.d, a.len), y = to_limbs(b.d, b.len);
    Limbs p = {plum_alloc_zeroed(x.n + y.n + 1, sizeof(uint32_t)), x.n + y.n + 1};
    for (size_t i = 0; i < x.n; i++) {
        uint64_t carry = 0;
        for (size_t j = 0; j < y.n; j++) {
            uint64_t t = (uint64_t)x.d[i] * y.d[j] + p.d[i + j] + carry;
            p.d[i + j] = (uint32_t)(t % BASE);
            carry = t / BASE;
        }
        p.d[i + y.n] = (uint32_t)carry;
    }
    Dec r = from_limbs(&p, a.scale + b.scale, a.neg != b.neg);
    plum_free(x.d);
    plum_free(y.d);
    plum_free(p.d);
    dec_free(&a);
    dec_free(&b);
    return give(n, &r, result);
}

/* div(a: str, b: str, places: int, mode: int) -> str */
static bool d_div(ARGS) {
    (void)argc;
    int64_t places = plum_as_int(args[2]);
    if (!check_places(n, "Decimal.div", places)) {
        return false;
    }
    Dec a, b;
    if (!arg_decs(n, args, &a, &b)) {
        return false;
    }
    if (is_zero(&b)) {
        dec_free(&a);
        dec_free(&b);
        return zero_division(n);
    }
    bool exact;
    Dec r = dec_div(&a, &b, (size_t)places, mode_of(args[3]), &exact);
    dec_free(&a);
    dec_free(&b);
    return give(n, &r, result);
}

/*
 * quotient(a: str, b: str, digits: int) -> str: a / b, rounded half-even
 * to `digits` significant digits (never into the whole part); an exact
 * quotient keeps no more places than it needs, and at least a's less
 * b's, as Python's decimal does.
 */
static bool d_quotient(ARGS) {
    (void)argc;
    int64_t digits = plum_as_int(args[2]);
    Dec a, b;
    if (!arg_decs(n, args, &a, &b)) {
        return false;
    }
    if (is_zero(&b)) {
        dec_free(&a);
        dec_free(&b);
        return zero_division(n);
    }
    /* the quotient's whole part has about this many digits (or one more) */
    long long whole =
        ((long long)a.len - (long long)a.scale) - ((long long)b.len - (long long)b.scale);
    long long want = digits - whole;
    size_t places = want > 0 ? (size_t)(want > MAX_DIGITS ? MAX_DIGITS : want) : 0;
    bool exact;
    Dec r = dec_div(&a, &b, places, DOWN, &exact);
    if (!is_zero(&r) && (long long)r.len > digits && places > 0) {
        size_t over = (size_t)((long long)r.len - digits);
        places -= over < places ? over : places;
    }
    dec_free(&r);
    r = dec_div(&a, &b, places, HALF_EVEN, &exact);
    if (exact) {
        size_t ideal = a.scale > b.scale ? a.scale - b.scale : 0;
        while (r.scale > ideal && r.len > 1 && r.d[r.len - 1] == '0') {
            r.len--;
            r.scale--;
        }
        if (is_zero(&r)) {
            r.scale = ideal < r.scale ? ideal : r.scale;
        }
    }
    dec_free(&a);
    dec_free(&b);
    return give(n, &r, result);
}

/* quantize(a: str, places: int, mode: int) -> str */
static bool d_quantize(ARGS) {
    (void)argc;
    int64_t places = plum_as_int(args[1]);
    if (!check_places(n, "Decimal.quantize", places)) {
        return false;
    }
    Dec a;
    if (!arg_dec(n, args, 0, &a)) {
        return false;
    }
    Dec r = quantize(&a, (size_t)places, mode_of(args[2]));
    dec_free(&a);
    return give(n, &r, result);
}

/* compare(a: str, b: str) -> int: -1, 0 or 1 */
static bool d_compare(ARGS) {
    (void)argc;
    Dec a, b;
    if (!arg_decs(n, args, &a, &b)) {
        return false;
    }
    Dec d = dec_add(&a, &b, true);
    *result = plum_int(is_zero(&d) ? 0 : d.neg ? -1 : 1);
    dec_free(&d);
    dec_free(&a);
    dec_free(&b);
    return true;
}

/* negate(a: str) -> str, and abs */
static bool d_negate(ARGS) {
    (void)argc;
    Dec a;
    if (!arg_dec(n, args, 0, &a)) {
        return false;
    }
    a.neg = !a.neg;
    return give(n, &a, result);
}

static bool d_abs(ARGS) {
    (void)argc;
    Dec a;
    if (!arg_dec(n, args, 0, &a)) {
        return false;
    }
    a.neg = false;
    return give(n, &a, result);
}

/* sign(a: str) -> int; places(a: str) -> int */
static bool d_sign(ARGS) {
    (void)argc;
    Dec a;
    if (!arg_dec(n, args, 0, &a)) {
        return false;
    }
    *result = plum_int(is_zero(&a) ? 0 : a.neg ? -1 : 1);
    dec_free(&a);
    return true;
}

static bool d_places(ARGS) {
    (void)argc;
    Dec a;
    if (!arg_dec(n, args, 0, &a)) {
        return false;
    }
    *result = plum_int((int64_t)a.scale);
    dec_free(&a);
    return true;
}

/* to_units(a: str, places: int) -> int: a * 10^places, which must be whole */
static bool d_to_units(ARGS) {
    (void)argc;
    int64_t places = plum_as_int(args[1]);
    if (!check_places(n, "Decimal.to_units", places)) {
        return false;
    }
    Dec a;
    if (!arg_dec(n, args, 0, &a)) {
        return false;
    }
    Dec q = quantize(&a, (size_t)places, DOWN);
    Dec back = widen(&q, a.scale > q.scale ? a.scale - q.scale : 0);
    Dec wide = widen(&a, back.scale > a.scale ? back.scale - a.scale : 0);
    bool whole = cmp_digits(back.d, back.len, wide.d, wide.len) == 0;
    int64_t v = 0;
    bool fits = whole && int_of(&q, q.len, &v);
    const PlumString *text = plum_as_string(args[0]);
    dec_free(&back);
    dec_free(&wide);
    dec_free(&q);
    dec_free(&a);
    if (!whole) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "Decimal.to_units: %.40s has more than %lld places; quantize it "
                                 "first",
                                 text->chars, (long long)places);
    }
    if (!fits) {
        return plum_native_throw(
            n, PLUM_ERROR_VALUE,
            "Decimal.to_units: %.40s in units of 10^-%lld is outside the range "
            "of an int",
            text->chars, (long long)places);
    }
    *result = plum_int(v);
    return true;
}

/* to_int(a: str) -> int: the whole part */
static bool d_to_int(ARGS) {
    (void)argc;
    Dec a;
    if (!arg_dec(n, args, 0, &a)) {
        return false;
    }
    size_t whole = a.len > a.scale ? a.len - a.scale : 0;
    int64_t v = 0;
    bool fits = int_of(&a, whole, &v);
    dec_free(&a);
    if (!fits) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "Decimal.to_int: the number is outside the range of an int");
    }
    *result = plum_int(v);
    return true;
}

/* to_float(a: str) -> float: the nearest float */
static bool d_to_float(ARGS) {
    (void)argc;
    Dec a;
    if (!arg_dec(n, args, 0, &a)) {
        return false;
    }
    dec_free(&a);
    *result = plum_float(strtod(plum_as_string(args[0])->chars, NULL));
    return true;
}

static const PlumNativeFunction functions[] = {
    {"parse", "(text: str) -> str", d_parse, "text as a decimal's text"},
    {"from_int", "(value: int) -> str", d_from_int, "an int as a decimal"},
    {"from_units", "(units: int, places: int) -> str", d_from_units, "units of 10^-places"},
    {"add", "(a: str, b: str) -> str", d_add, "a + b"},
    {"sub", "(a: str, b: str) -> str", d_sub, "a - b"},
    {"mul", "(a: str, b: str) -> str", d_mul, "a * b"},
    {"div", "(a: str, b: str, places: int, mode: int) -> str", d_div, "a / b to places"},
    {"quotient", "(a: str, b: str, digits: int) -> str", d_quotient, "a / b to digits"},
    {"quantize", "(a: str, places: int, mode: int) -> str", d_quantize, "a to places"},
    {"compare", "(a: str, b: str) -> int", d_compare, "-1, 0 or 1"},
    {"negate", "(a: str) -> str", d_negate, "-a"},
    {"abs", "(a: str) -> str", d_abs, "a without its sign"},
    {"sign", "(a: str) -> int", d_sign, "-1, 0 or 1"},
    {"places", "(a: str) -> int", d_places, "digits after the point"},
    {"to_units", "(a: str, places: int) -> int", d_to_units, "a in units of 10^-places"},
    {"to_int", "(a: str) -> int", d_to_int, "the whole part"},
    {"to_float", "(a: str) -> float", d_to_float, "the nearest float"},
};

const PlumNativeModule plum_module_decimal_core = {
    "plum.decimal", "the arithmetic under the decimal module (internal)",
    functions,      sizeof functions / sizeof functions[0],
    NULL,           0,
};
