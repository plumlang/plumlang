/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The random module: random numbers, choices and shuffles.
 *
 * Most functions use the program's generator, the one math.random uses
 * (xoshiro256**, seeded from the operating system, or by random.set_seed so a
 * run repeats). They are fast and fine for games, simulations and tests,
 * and predictable to anyone who sees enough of their output.
 *
 * The secure_ functions take their bits from the crypto library's
 * generator (vendored Mbed TLS, PSA API), which the operating system's
 * secure source seeds, as uuid does; seeding never touches it. They are
 * for passwords, tokens and keys.
 */
#include "stdlib/native.h"

#include "psa/crypto.h"
#include "util/alloc.h"

#include <math.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

/* Where the random bits come from. */
typedef struct Source {
    PlumNative *n;
    bool secure;
    const char *fn; /* for errors */
    bool failed;
} Source;

static uint64_t bits(Source *src) {
    if (!src->secure) {
        return plum_native_random(src->n);
    }
    uint64_t r = 0;
    psa_status_t status = psa_crypto_init(); /* once per process; later calls do nothing */
    if (status == PSA_SUCCESS) {
        status = psa_generate_random((uint8_t *)&r, sizeof r);
    }
    if (status != PSA_SUCCESS && !src->failed) {
        src->failed = true;
        plum_native_throw(src->n, PLUM_ERROR_VALUE,
                          "random.%s: the system's secure random source failed (%d)", src->fn,
                          (int)status);
    }
    return r;
}

/* A number from 0 to span - 1, every one equally likely; span 0 means
 * every uint64. */
static uint64_t below(Source *src, uint64_t span) {
    uint64_t r = bits(src);
    if (span == 0) {
        return r;
    }
    /* reject the uneven top part, so every value is equally likely */
    uint64_t limit = UINT64_MAX - UINT64_MAX % span;
    while (r >= limit && !src->failed) {
        r = bits(src);
    }
    return r % span;
}

static bool int_between(Source *src, const PlumValue *args, PlumValue *result) {
    int64_t low = plum_as_int(args[0]), high = plum_as_int(args[1]);
    if (low > high) {
        return plum_native_throw(src->n, PLUM_ERROR_VALUE, "random.%s: low %lld is above high %lld",
                                 src->fn, (long long)low, (long long)high);
    }
    uint64_t span = (uint64_t)high - (uint64_t)low + 1; /* 0 means every int */
    uint64_t r = below(src, span);
    if (src->failed) {
        return false;
    }
    *result = plum_int((int64_t)((uint64_t)low + r));
    return true;
}

static bool r_int(ARGS) {
    (void)argc;
    Source src = {n, false, "int", false};
    return int_between(&src, args, result);
}

static bool r_secure_int(ARGS) {
    (void)argc;
    Source src = {n, true, "secure_int", false};
    return int_between(&src, args, result);
}

/* float(low = 0, high = 1): from low up to, not including, high. */
static bool r_float(ARGS) {
    double low = argc > 0 && !plum_is_none(args[0]) ? plum_num(args[0]) : 0.0;
    double high = argc > 1 && !plum_is_none(args[1]) ? plum_num(args[1]) : 1.0;
    if (!isfinite(low) || !isfinite(high)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "random.float: low and high must be finite");
    }
    if (low > high) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "random.float: low %g is above high %g", low,
                                 high);
    }
    /* 53 random bits: every float in [0, 1) a double can hold evenly */
    double unit = (double)(plum_native_random(n) >> 11) * (1.0 / 9007199254740992.0);
    double x = low + (high - low) * unit;
    if (!isfinite(x)) {
        x = low * (1.0 - unit) + high * unit; /* high - low overflowed */
    }
    *result = plum_float(x < high || low == high ? x : low); /* rounding can reach high */
    return true;
}

static bool choice(Source *src, const PlumValue *args, PlumValue *result) {
    const PlumList *items = plum_as_list(args[0]);
    if (items->len == 0) {
        return plum_native_throw(src->n, PLUM_ERROR_INDEX, "random.%s: the list is empty", src->fn);
    }
    uint64_t at = below(src, (uint64_t)items->len);
    if (src->failed) {
        return false;
    }
    *result = plum_retain(items->items[at]);
    return true;
}

static bool r_choice(ARGS) {
    (void)argc;
    Source src = {n, false, "choice", false};
    return choice(&src, args, result);
}

static bool r_secure_choice(ARGS) {
    (void)argc;
    Source src = {n, true, "secure_choice", false};
    return choice(&src, args, result);
}

/* The first `count` items of a Fisher-Yates shuffle of `items`. */
static PlumList *shuffle_prefix(PlumNative *n, const PlumList *items, size_t count) {
    Source src = {n, false, "shuffled", false};
    size_t len = items->len;
    size_t *order = plum_alloc(plum_mul_size(len > 0 ? len : 1, sizeof *order));
    for (size_t i = 0; i < len; i++) {
        order[i] = i;
    }
    for (size_t i = 0; i < count && i + 1 < len; i++) {
        size_t j = i + (size_t)below(&src, (uint64_t)(len - i));
        size_t t = order[i];
        order[i] = order[j];
        order[j] = t;
    }
    PlumList *out = plum_list_new(count);
    for (size_t i = 0; i < count; i++) {
        plum_list_push(out, plum_retain(items->items[order[i]]));
    }
    plum_free(order);
    return out;
}

static bool r_shuffled(ARGS) {
    (void)argc;
    const PlumList *items = plum_as_list(args[0]);
    *result = plum_obj(&shuffle_prefix(n, items, items->len)->obj);
    return true;
}

static bool r_sample(ARGS) {
    (void)argc;
    const PlumList *items = plum_as_list(args[0]);
    int64_t count = plum_as_int(args[1]);
    if (count < 0 || (uint64_t)count > items->len) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "random.sample: can't take %lld from a list of %zu",
                                 (long long)count, items->len);
    }
    *result = plum_obj(&shuffle_prefix(n, items, (size_t)count)->obj);
    return true;
}

static bool r_seed(ARGS) {
    (void)argc;
    plum_native_seed_random(n, (uint64_t)plum_as_int(args[0]));
    *result = plum_none();
    return true;
}

static bool r_secure_bytes(ARGS) {
    (void)argc;
    int64_t count = plum_as_int(args[0]);
    if (count < 0 || count > 1048576) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "random.secure_bytes: %lld is not 0 to 1048576 bytes",
                                 (long long)count);
    }
    uint8_t *buf = plum_alloc(count > 0 ? (size_t)count : 1);
    psa_status_t status = psa_crypto_init();
    if (status == PSA_SUCCESS && count > 0) {
        status = psa_generate_random(buf, (size_t)count);
    }
    if (status != PSA_SUCCESS) {
        plum_free(buf);
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "random.secure_bytes: the system's secure random source failed "
                                 "(%d)",
                                 (int)status);
    }
    PlumList *out = plum_list_new((size_t)count);
    for (int64_t i = 0; i < count; i++) {
        plum_list_push(out, plum_int(buf[i]));
    }
    plum_free(buf);
    *result = plum_obj(&out->obj);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"set_seed", "(value: int)", r_seed,
     "restart the program's random numbers from value, so a run repeats (as math.seed_random)"},
    {"int", "(low: int, high: int) -> int", r_int, "a random int from low to high, both included"},
    {"float", "(low: float = 0.0, high: float = 1.0) -> float", r_float,
     "a random float from low up to, not including, high"},
    {"choice", "(items: list[T]) -> T", r_choice, "one item of the list, picked at random"},
    {"shuffled", "(items: list[T]) -> list[T]", r_shuffled,
     "a copy of the list in random order; every order equally likely"},
    {"sample", "(items: list[T], count: int) -> list[T]", r_sample,
     "count items from different places in the list, in random order"},
    {"secure_int", "(low: int, high: int) -> int", r_secure_int,
     "a random int from low to high from the system's secure source, for secrets"},
    {"secure_choice", "(items: list[T]) -> T", r_secure_choice,
     "one item of the list, picked by the system's secure source"},
    {"secure_bytes", "(count: int) -> list[byte]", r_secure_bytes,
     "count random bytes from the system's secure source, for keys and tokens"},
};

const PlumNativeModule plum_module_random = {
    "random",  "random numbers, choices and shuffles, and secure random numbers",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
