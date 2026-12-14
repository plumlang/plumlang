/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * plum.bigint: the arithmetic under the bigint module
 * (src/stdlib/plum/bigint.plum), which only modules built into plum may
 * seed.
 *
 * A BigInt travels as a str of bytes: a sign byte (0 for zero and up, 1
 * below zero), then the magnitude in 32-bit limbs, least significant
 * first, each limb's four bytes least significant first, so the text is
 * the same on every machine. There is no leading zero limb, and zero is
 * the sign byte alone, so two BigInts are equal exactly when their texts
 * are. Every function checks the texts it is given: one that isn't a
 * BigInt is a ValueError, never a wrong read.
 *
 * Multiplication is schoolbook below KARATSUBA_LIMBS limbs and Karatsuba
 * above; division is Knuth's algorithm D. Text in a base is made by
 * dividing by the largest power of the base that fits in a limb, and read
 * by multiplying by it: quadratic, as in most languages' integers.
 */
#include "stdlib/native.h"

#include "util/alloc.h"

#include <stdint.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

/* Below this many limbs in the smaller factor, schoolbook beats Karatsuba. */
#define KARATSUBA_LIMBS 40

/* The largest BigInt: 2^20 limbs, 33,554,432 bits (about 10 million digits). */
#ifndef PLUM_BIGINT_MAX_LIMBS
#define PLUM_BIGINT_MAX_LIMBS ((size_t)1 << 20)
#endif
#define MAX_LIMBS PLUM_BIGINT_MAX_LIMBS

typedef struct Big {
    uint32_t *d; /* limbs, least significant first */
    size_t n;    /* how many are in use; no zero at the top */
    bool neg;
} Big;

static uint32_t *limbs(size_t count) {
    return plum_alloc_zeroed(count > 0 ? count : 1, sizeof(uint32_t));
}

static void big_free(Big *b) {
    plum_free(b->d);
    b->d = NULL;
    b->n = 0;
}

static size_t top(const uint32_t *d, size_t n) {
    while (n > 0 && d[n - 1] == 0) {
        n--;
    }
    return n;
}

static void trim(Big *b) {
    b->n = top(b->d, b->n);
    if (b->n == 0) {
        b->neg = false;
    }
}

static Big big_copy(const uint32_t *d, size_t n, bool neg) {
    Big b = {limbs(n), n, neg};
    if (n > 0) {
        memcpy(b.d, d, n * sizeof(uint32_t));
    }
    trim(&b);
    return b;
}

static Big big_small(uint64_t v, bool neg) {
    uint32_t d[2] = {(uint32_t)v, (uint32_t)(v >> 32)};
    return big_copy(d, 2, neg);
}

/* ---- Magnitudes -------------------------------------------------------- */

static int cmp_mag(const uint32_t *a, size_t na, const uint32_t *b, size_t nb) {
    na = top(a, na);
    nb = top(b, nb);
    if (na != nb) {
        return na < nb ? -1 : 1;
    }
    for (size_t i = na; i-- > 0;) {
        if (a[i] != b[i]) {
            return a[i] < b[i] ? -1 : 1;
        }
    }
    return 0;
}

/* out[0..nout) = a + b; nout > max(na, nb). */
static void add_into(const uint32_t *a, size_t na, const uint32_t *b, size_t nb, uint32_t *out,
                     size_t nout) {
    uint64_t carry = 0;
    for (size_t i = 0; i < nout; i++) {
        uint64_t t = carry;
        t += i < na ? a[i] : 0;
        t += i < nb ? b[i] : 0;
        out[i] = (uint32_t)t;
        carry = t >> 32;
    }
}

/* dst[0..dn) += src[0..sn); the sum fits in dn limbs. */
static void add_at(uint32_t *dst, size_t dn, const uint32_t *src, size_t sn) {
    sn = top(src, sn);
    uint64_t carry = 0;
    size_t i = 0;
    for (; i < sn && i < dn; i++) {
        uint64_t t = (uint64_t)dst[i] + src[i] + carry;
        dst[i] = (uint32_t)t;
        carry = t >> 32;
    }
    for (; carry != 0 && i < dn; i++) {
        uint64_t t = (uint64_t)dst[i] + carry;
        dst[i] = (uint32_t)t;
        carry = t >> 32;
    }
}

/* dst[0..dn) -= src[0..sn); dst is at least src. */
static void sub_at(uint32_t *dst, size_t dn, const uint32_t *src, size_t sn) {
    sn = top(src, sn);
    uint64_t borrow = 0;
    size_t i = 0;
    for (; i < sn && i < dn; i++) {
        uint64_t t = (uint64_t)dst[i] - src[i] - borrow;
        dst[i] = (uint32_t)t;
        borrow = (t >> 63) & 1;
    }
    for (; borrow != 0 && i < dn; i++) {
        uint64_t t = (uint64_t)dst[i] - borrow;
        dst[i] = (uint32_t)t;
        borrow = (t >> 63) & 1;
    }
}

static void school(const uint32_t *a, size_t na, const uint32_t *b, size_t nb, uint32_t *out) {
    memset(out, 0, (na + nb) * sizeof(uint32_t));
    for (size_t i = 0; i < na; i++) {
        uint64_t ai = a[i], carry = 0;
        if (ai == 0) {
            continue;
        }
        for (size_t j = 0; j < nb; j++) {
            uint64_t t = ai * b[j] + out[i + j] + carry;
            out[i + j] = (uint32_t)t;
            carry = t >> 32;
        }
        out[i + nb] = (uint32_t)carry;
    }
}

/* out[0..na+nb) = a * b (out doesn't overlap a or b). */
static void mul_into(const uint32_t *a, size_t na, const uint32_t *b, size_t nb, uint32_t *out) {
    if (na < nb) {
        const uint32_t *t = a;
        a = b;
        b = t;
        size_t tn = na;
        na = nb;
        nb = tn;
    }
    if (nb < KARATSUBA_LIMBS) {
        school(a, na, b, nb, out);
        return;
    }
    if (na >= 2 * nb) {
        /* lopsided: a in pieces of b's size */
        memset(out, 0, (na + nb) * sizeof(uint32_t));
        uint32_t *piece = limbs(2 * nb);
        for (size_t at = 0; at < na; at += nb) {
            size_t len = na - at < nb ? na - at : nb;
            mul_into(a + at, len, b, nb, piece);
            add_at(out + at, na + nb - at, piece, len + nb);
        }
        plum_free(piece);
        return;
    }
    /* a = a1 B^m + a0, b = b1 B^m + b0, with b1 not empty since nb > na / 2 */
    size_t m = na / 2, na1 = na - m, nb1 = nb - m;
    const uint32_t *a0 = a, *a1 = a + m, *b0 = b, *b1 = b + m;
    mul_into(a0, m, b0, m, out);             /* z0, in out[0..2m) */
    mul_into(a1, na1, b1, nb1, out + 2 * m); /* z2, in out[2m..na+nb) */
    size_t nsa = na1 + 1, nsb = (m > nb1 ? m : nb1) + 1;
    uint32_t *sa = limbs(nsa), *sb = limbs(nsb), *z1 = limbs(nsa + nsb);
    add_into(a0, m, a1, na1, sa, nsa);
    add_into(b0, m, b1, nb1, sb, nsb);
    mul_into(sa, nsa, sb, nsb, z1); /* (a0 + a1)(b0 + b1) */
    sub_at(z1, nsa + nsb, out, 2 * m);
    sub_at(z1, nsa + nsb, out + 2 * m, na1 + nb1); /* z1 = a0 b1 + a1 b0 */
    add_at(out + m, na + nb - m, z1, nsa + nsb);
    plum_free(sa);
    plum_free(sb);
    plum_free(z1);
}

/*
 * q = a / b and r = a % b on magnitudes (b not zero), by Knuth's algorithm
 * D (TAOCP 4.3.1). Either of q and r may be NULL.
 */
static void divmod_mag(const uint32_t *a, size_t na, const uint32_t *b, size_t nb, Big *q, Big *r) {
    na = top(a, na);
    nb = top(b, nb);
    if (cmp_mag(a, na, b, nb) < 0) {
        if (q != NULL) {
            *q = big_copy(NULL, 0, false);
        }
        if (r != NULL) {
            *r = big_copy(a, na, false);
        }
        return;
    }
    if (nb == 1) {
        uint32_t *qd = limbs(na);
        uint64_t rem = 0;
        for (size_t i = na; i-- > 0;) {
            uint64_t cur = (rem << 32) | a[i];
            qd[i] = (uint32_t)(cur / b[0]);
            rem = cur % b[0];
        }
        if (q != NULL) {
            *q = (Big){qd, na, false};
            trim(q);
        } else {
            plum_free(qd);
        }
        if (r != NULL) {
            *r = big_small(rem, false);
        }
        return;
    }
    /* Normalise: shift both so the divisor's top limb has its top bit set. */
    int s = 0;
    while ((b[nb - 1] << s & 0x80000000u) == 0) {
        s++;
    }
    uint32_t *vn = limbs(nb), *un = limbs(na + 1);
    for (size_t i = nb; i-- > 0;) {
        vn[i] = (b[i] << s) | (s > 0 && i > 0 ? b[i - 1] >> (32 - s) : 0);
    }
    un[na] = s > 0 ? a[na - 1] >> (32 - s) : 0;
    for (size_t i = na; i-- > 0;) {
        un[i] = (a[i] << s) | (s > 0 && i > 0 ? a[i - 1] >> (32 - s) : 0);
    }
    size_t m = na - nb;
    uint32_t *qd = limbs(m + 1);
    uint64_t vtop = vn[nb - 1], vnext = vn[nb - 2];
    for (size_t j = m + 1; j-- > 0;) {
        uint64_t num = ((uint64_t)un[j + nb] << 32) | un[j + nb - 1];
        uint64_t qhat = num / vtop, rhat = num % vtop;
        if (qhat > 0xFFFFFFFFu) {
            qhat = 0xFFFFFFFFu;
            rhat = num - qhat * vtop;
        }
        while (rhat <= 0xFFFFFFFFu && qhat * vnext > ((rhat << 32) | un[j + nb - 2])) {
            qhat--;
            rhat += vtop;
        }
        /* un[j..j+nb] -= qhat * vn */
        uint64_t carry = 0, borrow = 0;
        for (size_t i = 0; i < nb; i++) {
            uint64_t p = qhat * vn[i] + carry;
            carry = p >> 32;
            uint64_t t = (uint64_t)un[i + j] - (uint32_t)p - borrow;
            un[i + j] = (uint32_t)t;
            borrow = (t >> 63) & 1;
        }
        uint64_t t = (uint64_t)un[j + nb] - carry - borrow;
        un[j + nb] = (uint32_t)t;
        if ((t >> 63) & 1) {
            /* one too many: add the divisor back */
            qhat--;
            uint64_t c = 0;
            for (size_t i = 0; i < nb; i++) {
                uint64_t u = (uint64_t)un[i + j] + vn[i] + c;
                un[i + j] = (uint32_t)u;
                c = u >> 32;
            }
            un[j + nb] = (uint32_t)((uint64_t)un[j + nb] + c);
        }
        qd[j] = (uint32_t)qhat;
    }
    if (q != NULL) {
        *q = (Big){qd, m + 1, false};
        trim(q);
    } else {
        plum_free(qd);
    }
    if (r != NULL) {
        uint32_t *rd = limbs(nb);
        for (size_t i = 0; i < nb; i++) {
            rd[i] = (un[i] >> s) | (s > 0 ? un[i + 1] << (32 - s) : 0);
        }
        *r = (Big){rd, nb, false};
        trim(r);
    }
    plum_free(vn);
    plum_free(un);
}

static size_t bit_length(const Big *a) {
    if (a->n == 0) {
        return 0;
    }
    size_t bits = (a->n - 1) * 32;
    for (uint32_t t = a->d[a->n - 1]; t != 0; t >>= 1) {
        bits++;
    }
    return bits;
}

/* ---- Signed arithmetic --------------------------------------------------- */

static Big big_add(const Big *a, const Big *b, bool negate_b) {
    bool bneg = b->n > 0 && (b->neg != negate_b);
    if (a->neg == bneg) {
        size_t nout = (a->n > b->n ? a->n : b->n) + 1;
        Big r = {limbs(nout), nout, a->neg};
        add_into(a->d, a->n, b->d, b->n, r.d, nout);
        trim(&r);
        return r;
    }
    int c = cmp_mag(a->d, a->n, b->d, b->n);
    const Big *big = c >= 0 ? a : b, *small = c >= 0 ? b : a;
    Big r = big_copy(big->d, big->n, c >= 0 ? a->neg : bneg);
    sub_at(r.d, r.n, small->d, small->n);
    trim(&r);
    return r;
}

static Big big_mul(const Big *a, const Big *b) {
    if (a->n == 0 || b->n == 0) {
        return big_copy(NULL, 0, false);
    }
    Big r = {limbs(a->n + b->n), a->n + b->n, a->neg != b->neg};
    mul_into(a->d, a->n, b->d, b->n, r.d);
    trim(&r);
    return r;
}

/* Floor division, as int's // and %: the remainder has the divisor's sign. */
static void big_divmod(const Big *a, const Big *b, Big *q, Big *r) {
    Big qq, rr;
    divmod_mag(a->d, a->n, b->d, b->n, &qq, &rr);
    qq.neg = a->neg != b->neg;
    rr.neg = a->neg;
    trim(&qq);
    trim(&rr);
    if (rr.n > 0 && a->neg != b->neg) {
        Big one = big_small(1, false);
        Big q1 = big_add(&qq, &one, true);
        Big r1 = big_add(&rr, b, false);
        big_free(&one);
        big_free(&qq);
        big_free(&rr);
        qq = q1;
        rr = r1;
    }
    if (q != NULL) {
        *q = qq;
    } else {
        big_free(&qq);
    }
    if (r != NULL) {
        *r = rr;
    } else {
        big_free(&rr);
    }
}

/* ---- Between texts and values --------------------------------------------- */

static bool not_bigint(PlumNative *n) {
    return plum_native_throw(n, PLUM_ERROR_VALUE,
                             "not a BigInt: make one with bigint.of or bigint.parse");
}

static bool too_large(PlumNative *n) {
    return plum_native_throw(n, PLUM_ERROR_VALUE,
                             "the BigInt would have more than %zu bits, the most it can hold",
                             MAX_LIMBS * 32);
}

/* A BigInt's str into `out`, or a ValueError. */
static bool decode(PlumNative *n, PlumValue v, Big *out) {
    const PlumString *s = plum_as_string(v);
    const unsigned char *c = (const unsigned char *)s->chars;
    if (s->len == 0 || (s->len - 1) % 4 != 0 || c[0] > 1 || (s->len - 1) / 4 > MAX_LIMBS) {
        return not_bigint(n);
    }
    size_t k = (s->len - 1) / 4;
    out->d = limbs(k);
    out->n = k;
    out->neg = c[0] == 1;
    for (size_t i = 0; i < k; i++) {
        const unsigned char *p = c + 1 + 4 * i;
        out->d[i] =
            (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    }
    if ((k > 0 && out->d[k - 1] == 0) || (k == 0 && out->neg)) {
        big_free(out);
        return not_bigint(n);
    }
    return true;
}

/* `b` as a BigInt's str in *result; frees b. */
static bool encode(PlumNative *n, Big *b, PlumValue *result) {
    trim(b);
    if (b->n > MAX_LIMBS) {
        big_free(b);
        return too_large(n);
    }
    PlumString *s = plum_string_alloc(1 + 4 * b->n);
    unsigned char *c = (unsigned char *)s->chars;
    c[0] = b->neg ? 1 : 0;
    for (size_t i = 0; i < b->n; i++) {
        uint32_t v = b->d[i];
        c[1 + 4 * i] = (unsigned char)v;
        c[2 + 4 * i] = (unsigned char)(v >> 8);
        c[3 + 4 * i] = (unsigned char)(v >> 16);
        c[4 + 4 * i] = (unsigned char)(v >> 24);
    }
    big_free(b);
    *result = plum_obj(&s->obj);
    return true;
}

static bool decode2(PlumNative *n, const PlumValue *args, Big *a, Big *b) {
    if (!decode(n, args[0], a)) {
        return false;
    }
    if (!decode(n, args[1], b)) {
        big_free(a);
        return false;
    }
    return true;
}

static bool check_base(PlumNative *n, const char *fn, int64_t base) {
    if (base < 2 || base > 36) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: the base must be from 2 to 36, not %lld",
                                 fn, (long long)base);
    }
    return true;
}

/* The largest power of `base` in a limb, and its exponent. */
static uint32_t chunk_of(uint32_t base, int *digits) {
    uint64_t p = base;
    int k = 1;
    while (p * base <= 0xFFFFFFFFu) {
        p *= base;
        k++;
    }
    *digits = k;
    return (uint32_t)p;
}

static int digit_value(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'Z') {
        return c - 'A' + 10;
    }
    return 99;
}

/* d[0..*nd) = d * mul + add, in place; d has room for one more limb. */
static void mul_add_small(uint32_t *d, size_t *nd, uint32_t mul, uint32_t add) {
    uint64_t carry = add;
    for (size_t i = 0; i < *nd; i++) {
        uint64_t t = (uint64_t)d[i] * mul + carry;
        d[i] = (uint32_t)t;
        carry = t >> 32;
    }
    if (carry != 0) {
        d[(*nd)++] = (uint32_t)carry;
    }
}

/* log2(base) for a power of two from 2 to 32, else 0. */
static int bits_per_digit(int64_t base) {
    int k = 0;
    while (((int64_t)1 << k) < base) {
        k++;
    }
    return ((int64_t)1 << k) == base ? k : 0;
}

/* The `k` bits of `a`'s magnitude from bit `at` up. */
static uint32_t bits_at(const Big *a, size_t at, int k) {
    size_t limb = at / 32, shift = at % 32;
    uint64_t v = limb < a->n ? a->d[limb] : 0;
    if (limb + 1 < a->n) {
        v |= (uint64_t)a->d[limb + 1] << 32;
    }
    return (uint32_t)(v >> shift) & ((1u << k) - 1);
}

/* ---- The functions ------------------------------------------------------------ */

/* from_int(value: int) -> str */
static bool b_from_int(ARGS) {
    (void)argc;
    int64_t v = plum_as_int(args[0]);
    uint64_t mag = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
    Big b = big_small(mag, v < 0);
    return encode(n, &b, result);
}

/* to_int(v: str) -> int */
static bool b_to_int(ARGS) {
    (void)argc;
    Big a = {0};
    if (!decode(n, args[0], &a)) {
        return false;
    }
    bool fits = a.n <= 2;
    uint64_t mag = 0;
    if (fits) {
        mag = (a.n > 0 ? a.d[0] : 0) | (uint64_t)(a.n > 1 ? a.d[1] : 0) << 32;
        fits = a.neg ? mag <= (uint64_t)1 << 63 : mag < (uint64_t)1 << 63;
    }
    bool neg = a.neg;
    big_free(&a);
    if (!fits) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "BigInt.to_int: the number is outside the range of an int "
                                 "(-2^63 to 2^63 - 1)");
    }
    int64_t v = neg ? (mag == (uint64_t)1 << 63 ? INT64_MIN : -(int64_t)mag) : (int64_t)mag;
    *result = plum_int(v);
    return true;
}

/* parse(text: str, base: int) -> str */
static bool b_parse(ARGS) {
    (void)argc;
    const PlumString *text = plum_as_string(args[0]);
    int64_t base = plum_as_int(args[1]);
    if (!check_base(n, "bigint.parse", base)) {
        return false;
    }
    const unsigned char *s = (const unsigned char *)text->chars;
    size_t len = text->len, i = 0;
    bool neg = false;
    if (i < len && (s[i] == '+' || s[i] == '-')) {
        neg = s[i] == '-';
        i++;
    }
    size_t first = i, digits = 0;
    for (; i < len; i++) {
        bool between = s[i] == '_' && i > first && i + 1 < len && s[i - 1] != '_' &&
                       digit_value(s[i + 1]) < base;
        if (between) {
            continue;
        }
        if (digit_value(s[i]) >= base) {
            break;
        }
        digits++;
    }
    if (digits == 0 || i != len) {
        return plum_native_throw(n, PLUM_ERROR_PARSE,
                                 "bigint.parse: \"%.40s%s\" is not an integer in base %d",
                                 text->chars, text->len > 40 ? "..." : "", (int)base);
    }
    if (digits > MAX_LIMBS * 32) {
        return too_large(n); /* more digits than base 2 would need */
    }
    /* each digit is at most 6 bits (base 36 needs 5.17) */
    size_t cap = digits * 6 / 32 + 2;
    Big b = {limbs(cap), 0, neg};
    int k = bits_per_digit(base);
    if (k > 0) {
        /* a power of two: each digit's bits go straight into place */
        size_t at = 0;
        for (size_t j = len; j-- > first;) {
            if (s[j] == '_') {
                continue;
            }
            uint64_t v = (uint64_t)digit_value(s[j]) << (at % 32);
            b.d[at / 32] |= (uint32_t)v;
            if (v >> 32 != 0) {
                b.d[at / 32 + 1] |= (uint32_t)(v >> 32);
            }
            at += (size_t)k;
        }
        b.n = cap;
        return encode(n, &b, result);
    }
    int per;
    uint32_t chunk = chunk_of((uint32_t)base, &per);
    uint32_t acc = 0, mul = 1;
    int have = 0;
    for (i = first; i < len; i++) {
        if (s[i] == '_') {
            continue;
        }
        acc = acc * (uint32_t)base + (uint32_t)digit_value(s[i]);
        mul *= (uint32_t)base;
        if (++have == per) {
            mul_add_small(b.d, &b.n, chunk, acc);
            acc = 0;
            mul = 1;
            have = 0;
        }
    }
    if (have > 0) {
        mul_add_small(b.d, &b.n, mul, acc);
    }
    return encode(n, &b, result);
}

/* text(v: str, base: int) -> str */
static bool b_text(ARGS) {
    (void)argc;
    int64_t base = plum_as_int(args[1]);
    if (!check_base(n, "BigInt.to_base", base)) {
        return false;
    }
    Big a;
    if (!decode(n, args[0], &a)) {
        return false;
    }
    if (a.n == 0) {
        big_free(&a);
        *result = plum_str_value("0", 1);
        return true;
    }
    int per;
    uint32_t chunk = chunk_of((uint32_t)base, &per);
    size_t room = a.n * 32 + 2; /* base 2 needs the most */
    char *out = plum_alloc(room);
    size_t at = room;
    static const char digit[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    int k = bits_per_digit(base);
    if (k > 0) {
        /* a power of two: each digit is a few of the bits, read in place */
        size_t bits = bit_length(&a);
        for (size_t pos = 0; pos < bits; pos += (size_t)k) {
            out[--at] = digit[bits_at(&a, pos, k)];
        }
        a.n = 0;
    }
    while (a.n > 0) {
        uint64_t rem = 0;
        for (size_t i = a.n; i-- > 0;) {
            uint64_t cur = (rem << 32) | a.d[i];
            a.d[i] = (uint32_t)(cur / chunk);
            rem = cur % chunk;
        }
        a.n = top(a.d, a.n);
        for (int j = 0; j < per && (a.n > 0 || rem > 0); j++) {
            out[--at] = digit[rem % (uint64_t)base];
            rem /= (uint64_t)base;
        }
    }
    if (a.neg) {
        out[--at] = '-';
    }
    *result = plum_str_value(out + at, room - at);
    plum_free(out);
    big_free(&a);
    return true;
}

/* add(a: str, b: str) -> str, and sub */
static bool b_add(ARGS) {
    (void)argc;
    Big a, b;
    if (!decode2(n, args, &a, &b)) {
        return false;
    }
    Big r = big_add(&a, &b, false);
    big_free(&a);
    big_free(&b);
    return encode(n, &r, result);
}

static bool b_sub(ARGS) {
    (void)argc;
    Big a, b;
    if (!decode2(n, args, &a, &b)) {
        return false;
    }
    Big r = big_add(&a, &b, true);
    big_free(&a);
    big_free(&b);
    return encode(n, &r, result);
}

static bool b_mul(ARGS) {
    (void)argc;
    Big a, b;
    if (!decode2(n, args, &a, &b)) {
        return false;
    }
    if (a.n + b.n > MAX_LIMBS + 1) {
        big_free(&a);
        big_free(&b);
        return too_large(n);
    }
    Big r = big_mul(&a, &b);
    big_free(&a);
    big_free(&b);
    return encode(n, &r, result);
}

static bool zero_division(PlumNative *n, const char *fn) {
    return plum_native_throw(n, PLUM_ERROR_ZERO_DIVISION, "%s: division by zero", fn);
}

/* divmod(a: str, b: str) -> list[str]: [a // b, a % b] */
static bool b_divmod(ARGS) {
    (void)argc;
    Big a, b;
    if (!decode2(n, args, &a, &b)) {
        return false;
    }
    if (b.n == 0) {
        big_free(&a);
        big_free(&b);
        return zero_division(n, "BigInt");
    }
    Big q, r;
    big_divmod(&a, &b, &q, &r);
    big_free(&a);
    big_free(&b);
    PlumValue qv, rv;
    (void)encode(n, &q, &qv); /* neither is larger than a */
    (void)encode(n, &r, &rv);
    PlumList *list = plum_list_new(2);
    plum_list_push(list, qv);
    plum_list_push(list, rv);
    *result = plum_obj(&list->obj);
    return true;
}

/* pow(a: str, exponent: int) -> str */
static bool b_pow(ARGS) {
    (void)argc;
    int64_t e = plum_as_int(args[1]);
    if (e < 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "BigInt.pow: the exponent must be 0 or more, not %lld",
                                 (long long)e);
    }
    Big a;
    if (!decode(n, args[0], &a)) {
        return false;
    }
    bool small = a.n == 0 || (a.n == 1 && a.d[0] == 1);
    if (!small && (uint64_t)e > (uint64_t)MAX_LIMBS * 32 / bit_length(&a)) {
        big_free(&a);
        return too_large(n);
    }
    Big r = big_small(1, false);
    Big base = big_copy(a.d, a.n, false);
    bool neg = a.neg && (e & 1);
    big_free(&a);
    for (uint64_t k = (uint64_t)e; k > 0; k >>= 1) {
        if (k & 1) {
            Big t = big_mul(&r, &base);
            big_free(&r);
            r = t;
        }
        if (k > 1) {
            Big t = big_mul(&base, &base);
            big_free(&base);
            base = t;
        }
    }
    big_free(&base);
    r.neg = neg && r.n > 0;
    return encode(n, &r, result);
}

/* mod_pow(a: str, exponent: str, modulus: str) -> str */
static bool b_mod_pow(ARGS) {
    (void)argc;
    Big a, e, m;
    if (!decode2(n, args, &a, &e)) {
        return false;
    }
    if (!decode(n, args[2], &m)) {
        big_free(&a);
        big_free(&e);
        return false;
    }
    const char *problem = e.neg               ? "the exponent must be 0 or more"
                          : m.n == 0 || m.neg ? "the modulus must be 1 or more"
                                              : NULL;
    if (problem != NULL) {
        big_free(&a);
        big_free(&e);
        big_free(&m);
        return plum_native_throw(n, PLUM_ERROR_VALUE, "BigInt.mod_pow: %s", problem);
    }
    Big base;
    big_divmod(&a, &m, NULL, &base); /* 0 <= base < m */
    big_free(&a);
    Big one = big_small(1, false), r;
    big_divmod(&one, &m, NULL, &r); /* 1 % m: 0 when m is 1 */
    big_free(&one);
    size_t bits = bit_length(&e);
    for (size_t i = bits; i-- > 0;) {
        Big sq = big_mul(&r, &r);
        big_free(&r);
        big_divmod(&sq, &m, NULL, &r);
        big_free(&sq);
        if (e.d[i / 32] >> (i % 32) & 1) {
            Big t = big_mul(&r, &base);
            big_free(&r);
            big_divmod(&t, &m, NULL, &r);
            big_free(&t);
        }
    }
    big_free(&base);
    big_free(&e);
    big_free(&m);
    return encode(n, &r, result);
}

/* gcd(a: str, b: str) -> str, never negative */
static bool b_gcd(ARGS) {
    (void)argc;
    Big a, b;
    if (!decode2(n, args, &a, &b)) {
        return false;
    }
    a.neg = b.neg = false;
    while (b.n > 0) {
        Big r;
        divmod_mag(a.d, a.n, b.d, b.n, NULL, &r);
        big_free(&a);
        a = b;
        b = r;
    }
    big_free(&b);
    return encode(n, &a, result);
}

/* compare(a: str, b: str) -> int: -1, 0 or 1 */
static bool b_compare(ARGS) {
    (void)argc;
    Big a, b;
    if (!decode2(n, args, &a, &b)) {
        return false;
    }
    int c = a.neg != b.neg ? (a.neg ? -1 : 1)
                           : (a.neg ? -cmp_mag(a.d, a.n, b.d, b.n) : cmp_mag(a.d, a.n, b.d, b.n));
    big_free(&a);
    big_free(&b);
    *result = plum_int(c);
    return true;
}

/* negate(a: str) -> str, and abs */
static bool b_negate(ARGS) {
    (void)argc;
    Big a;
    if (!decode(n, args[0], &a)) {
        return false;
    }
    a.neg = !a.neg;
    return encode(n, &a, result);
}

static bool b_abs(ARGS) {
    (void)argc;
    Big a;
    if (!decode(n, args[0], &a)) {
        return false;
    }
    a.neg = false;
    return encode(n, &a, result);
}

/* sign(a: str) -> int: -1, 0 or 1 */
static bool b_sign(ARGS) {
    (void)argc;
    Big a;
    if (!decode(n, args[0], &a)) {
        return false;
    }
    *result = plum_int(a.n == 0 ? 0 : a.neg ? -1 : 1);
    big_free(&a);
    return true;
}

/* bit_length(a: str) -> int */
static bool b_bit_length(ARGS) {
    (void)argc;
    Big a;
    if (!decode(n, args[0], &a)) {
        return false;
    }
    *result = plum_int((int64_t)bit_length(&a));
    big_free(&a);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"from_int", "(value: int) -> str", b_from_int, "an int as a BigInt"},
    {"to_int", "(v: str) -> int", b_to_int, "a BigInt as an int, or a ValueError"},
    {"parse", "(text: str, base: int) -> str", b_parse, "text in a base as a BigInt"},
    {"text", "(v: str, base: int) -> str", b_text, "a BigInt as text in a base"},
    {"add", "(a: str, b: str) -> str", b_add, "a + b"},
    {"sub", "(a: str, b: str) -> str", b_sub, "a - b"},
    {"mul", "(a: str, b: str) -> str", b_mul, "a * b"},
    {"divmod", "(a: str, b: str) -> list[str]", b_divmod, "[a // b, a % b]"},
    {"pow", "(a: str, exponent: int) -> str", b_pow, "a ** exponent"},
    {"mod_pow", "(a: str, exponent: str, modulus: str) -> str", b_mod_pow,
     "a ** exponent % modulus"},
    {"gcd", "(a: str, b: str) -> str", b_gcd, "the greatest common divisor"},
    {"compare", "(a: str, b: str) -> int", b_compare, "-1, 0 or 1"},
    {"negate", "(a: str) -> str", b_negate, "-a"},
    {"abs", "(a: str) -> str", b_abs, "a without its sign"},
    {"sign", "(a: str) -> int", b_sign, "-1, 0 or 1"},
    {"bit_length", "(a: str) -> int", b_bit_length, "the bits of a's magnitude"},
};

const PlumNativeModule plum_module_bigint_core = {
    "plum.bigint", "the arithmetic under the bigint module (internal)",
    functions,     sizeof functions / sizeof functions[0],
    NULL,          0,
};
