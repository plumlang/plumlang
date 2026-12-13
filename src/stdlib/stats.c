/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The stats module: averages, spread and percentiles of a list of numbers.
 *
 * Every function takes a list[int] or a list[float] (list[num] in the
 * signatures) and works on the numbers as floats, so an int past 2^53
 * loses its last digits. An empty list is a ValueError, as is a variance
 * of fewer than two numbers: there is no honest number to give.
 *
 * The mean is a compensated (Neumaier) sum divided by the count, or, when
 * that sum would overflow, a running mean. The variance is the corrected
 * two-pass formula: the squared distances from the mean, less the square
 * of their rounding error (Chan, Golub and LeVeque), which keeps its
 * digits where the one-pass sum of squares loses them all.
 */
#include "stdlib/native.h"

#include "util/alloc.h"

#include <math.h>
#include <stdlib.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

static const PlumList *values_of(PlumValue v) {
    return plum_as_list(v);
}

static bool not_empty(PlumNative *n, const char *fn, const PlumList *xs) {
    if (xs->len == 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "stats.%s: the list is empty", fn);
    }
    return true;
}

static bool any_nan(const PlumList *xs) {
    for (size_t i = 0; i < xs->len; i++) {
        if (isnan(plum_num(xs->items[i]))) {
            return true;
        }
    }
    return false;
}

/* The mean of a list that isn't empty. */
static double mean_of(const PlumList *xs) {
    size_t count = xs->len;
    bool finite = true;
    double plain = 0.0;
    for (size_t i = 0; i < count; i++) {
        double x = plum_num(xs->items[i]);
        finite = finite && isfinite(x);
        plain += x;
    }
    if (!finite) {
        return plain / (double)count; /* inf, -inf or nan, as the values say */
    }
    /* Neumaier: the sum, and the low digits each addition lost */
    double sum = 0.0, lost = 0.0;
    for (size_t i = 0; i < count; i++) {
        double x = plum_num(xs->items[i]);
        double t = sum + x;
        lost += fabs(sum) >= fabs(x) ? (sum - t) + x : (x - t) + sum;
        sum = t;
    }
    sum += lost;
    if (isfinite(sum)) {
        return sum / (double)count;
    }
    /* the sum overflows (1e308 + 1e308): a running mean stays in range */
    double mean = 0.0;
    for (size_t i = 0; i < count; i++) {
        mean += (plum_num(xs->items[i]) - mean) / (double)(i + 1);
    }
    return mean;
}

/* The variance, dividing by count - ddof; the list has more than ddof items. */
static double variance_of(const PlumList *xs, size_t ddof) {
    double mean = mean_of(xs);
    if (!isfinite(mean)) {
        return NAN;
    }
    double squares = 0.0, sum = 0.0;
    for (size_t i = 0; i < xs->len; i++) {
        double d = plum_num(xs->items[i]) - mean;
        squares += d * d;
        sum += d;
    }
    double var = (squares - sum * sum / (double)xs->len) / (double)(xs->len - ddof);
    return var < 0.0 ? 0.0 : var;
}

static int compare_doubles(const void *pa, const void *pb) {
    double a = *(const double *)pa, b = *(const double *)pb;
    return a < b ? -1 : a > b ? 1 : 0;
}

/* The numbers as floats, sorted (the list has no NAN); the caller frees them. */
static double *sorted_of(const PlumList *xs) {
    double *v = plum_alloc(plum_mul_size(xs->len, sizeof *v));
    for (size_t i = 0; i < xs->len; i++) {
        v[i] = plum_num(xs->items[i]);
    }
    qsort(v, xs->len, sizeof *v, compare_doubles);
    return v;
}

/* The p-th percentile (0 to 100) of sorted numbers, interpolated linearly
 * between the two nearest ranks (as numpy's default and Excel's
 * PERCENTILE.INC). */
static double percentile_of(const double *v, size_t count, double p) {
    double rank = p / 100.0 * (double)(count - 1);
    size_t lo = (size_t)floor(rank);
    if (lo + 1 >= count) {
        return v[count - 1];
    }
    double frac = rank - (double)lo;
    if (frac == 0.0) {
        return v[lo];
    }
    /* halves, so two numbers near the largest float don't overflow */
    if (frac == 0.5) {
        return v[lo] / 2.0 + v[lo + 1] / 2.0;
    }
    return v[lo] + (v[lo + 1] - v[lo]) * frac;
}

static bool s_mean(ARGS) {
    (void)argc;
    const PlumList *xs = values_of(args[0]);
    if (!not_empty(n, "mean", xs)) {
        return false;
    }
    *result = plum_float(mean_of(xs));
    return true;
}

static bool s_median(ARGS) {
    (void)argc;
    const PlumList *xs = values_of(args[0]);
    if (!not_empty(n, "median", xs)) {
        return false;
    }
    if (any_nan(xs)) {
        *result = plum_float(NAN);
        return true;
    }
    double *v = sorted_of(xs);
    *result = plum_float(percentile_of(v, xs->len, 50.0));
    plum_free(v);
    return true;
}

static bool s_percentile(ARGS) {
    (void)argc;
    const PlumList *xs = values_of(args[0]);
    double p = plum_num(args[1]);
    if (isnan(p)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "stats.percentile: NAN is not a percentile; give 0 to 100");
    }
    if (p < 0.0 || p > 100.0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "stats.percentile: %g is not a percentile; give 0 to 100", p);
    }
    if (!not_empty(n, "percentile", xs)) {
        return false;
    }
    if (any_nan(xs)) {
        *result = plum_float(NAN);
        return true;
    }
    double *v = sorted_of(xs);
    *result = plum_float(percentile_of(v, xs->len, p));
    plum_free(v);
    return true;
}

static bool variance(PlumNative *n, const char *fn, PlumValue list, size_t ddof, bool root,
                     PlumValue *result) {
    const PlumList *xs = values_of(list);
    if (!not_empty(n, fn, xs)) {
        return false;
    }
    if (xs->len <= ddof) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "stats.%s: a sample needs at least two numbers; use p%s for the "
                                 "whole population",
                                 fn, fn);
    }
    double var = variance_of(xs, ddof);
    *result = plum_float(root ? sqrt(var) : var);
    return true;
}

static bool s_variance(ARGS) {
    (void)argc;
    return variance(n, "variance", args[0], 1, false, result);
}

static bool s_pvariance(ARGS) {
    (void)argc;
    return variance(n, "pvariance", args[0], 0, false, result);
}

static bool s_stdev(ARGS) {
    (void)argc;
    return variance(n, "stdev", args[0], 1, true, result);
}

static bool s_pstdev(ARGS) {
    (void)argc;
    return variance(n, "pstdev", args[0], 0, true, result);
}

/* Two numbers of the list in order; ints compare exactly, NAN after all. */
static int compare_values(PlumValue a, PlumValue b) {
    if (plum_is_int(a) && plum_is_int(b)) {
        int64_t x = plum_as_int(a), y = plum_as_int(b);
        return x < y ? -1 : x > y ? 1 : 0;
    }
    double x = plum_num(a), y = plum_num(b);
    if (isnan(x) || isnan(y)) {
        return isnan(x) - isnan(y);
    }
    return x < y ? -1 : x > y ? 1 : 0;
}

typedef struct Ranked {
    PlumValue v;
    size_t at; /* its place in the list, so ties keep their order */
} Ranked;

static int compare_ranked(const void *pa, const void *pb) {
    const Ranked *a = pa, *b = pb;
    int c = compare_values(a->v, b->v);
    if (c == 0 && !isnan(plum_num(a->v))) {
        return a->at < b->at ? -1 : a->at > b->at ? 1 : 0;
    }
    return c != 0 ? c : (a->at < b->at ? -1 : 1);
}

/* The most common number; of equally common ones, the first in the list. */
static bool s_mode(ARGS) {
    (void)argc;
    const PlumList *xs = values_of(args[0]);
    if (!not_empty(n, "mode", xs)) {
        return false;
    }
    Ranked *r = plum_alloc(plum_mul_size(xs->len, sizeof *r));
    for (size_t i = 0; i < xs->len; i++) {
        r[i] = (Ranked){xs->items[i], i};
    }
    qsort(r, xs->len, sizeof *r, compare_ranked);
    size_t best = 0, best_count = 0;
    for (size_t i = 0; i < xs->len;) {
        size_t j = i + 1;
        while (j < xs->len && !isnan(plum_num(r[i].v)) && compare_values(r[i].v, r[j].v) == 0) {
            j++;
        }
        /* a run starts at its first place in the list */
        if (j - i > best_count || (j - i == best_count && r[i].at < r[best].at)) {
            best = i;
            best_count = j - i;
        }
        i = j;
    }
    *result = plum_retain(r[best].v);
    plum_free(r);
    return true;
}

static bool extreme(PlumNative *n, const char *fn, PlumValue list, int sign, PlumValue *result) {
    const PlumList *xs = values_of(list);
    if (!not_empty(n, fn, xs)) {
        return false;
    }
    size_t best = 0;
    for (size_t i = 0; i < xs->len; i++) {
        if (isnan(plum_num(xs->items[i]))) {
            best = i;
            break;
        }
        if (compare_values(xs->items[i], xs->items[best]) * sign > 0) {
            best = i;
        }
    }
    *result = plum_retain(xs->items[best]);
    return true;
}

static bool s_min(ARGS) {
    (void)argc;
    return extreme(n, "min", args[0], -1, result);
}

static bool s_max(ARGS) {
    (void)argc;
    return extreme(n, "max", args[0], 1, result);
}

static const PlumNativeFunction functions[] = {
    {"mean", "(values: list[num]) -> float", s_mean, "the average: the sum divided by the count"},
    {"median", "(values: list[num]) -> float", s_median,
     "the middle value once sorted; for an even count, halfway between the middle two"},
    {"mode", "(values: list[num]) -> num", s_mode,
     "the most common value; of equally common ones, the first in the list"},
    {"variance", "(values: list[num]) -> float", s_variance,
     "the sample variance (dividing by count - 1); at least two values"},
    {"pvariance", "(values: list[num]) -> float", s_pvariance,
     "the population variance (dividing by count)"},
    {"stdev", "(values: list[num]) -> float", s_stdev,
     "the sample standard deviation, the square root of variance; at least two values"},
    {"pstdev", "(values: list[num]) -> float", s_pstdev,
     "the population standard deviation, the square root of pvariance"},
    {"percentile", "(values: list[num], p: float) -> float", s_percentile,
     "the value p percent of the way up the sorted values (0 to 100), interpolated between "
     "neighbours"},
    {"min", "(values: list[num]) -> num", s_min, "the smallest value"},
    {"max", "(values: list[num]) -> num", s_max, "the largest value"},
};

const PlumNativeModule plum_module_stats = {
    "stats",   "averages, spread and percentiles of lists of numbers",
    functions, sizeof functions / sizeof functions[0],
    NULL,      0,
};
