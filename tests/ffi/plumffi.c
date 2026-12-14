/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * A small C library for the tests of foreign functions (tests/ffi.sh,
 * docs/ffi.md): one function for each kind of argument and result.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

EXPORT int64_t plum_add(int64_t a, int64_t b);
EXPORT int64_t plum_smallest(void);
EXPORT double plum_half(double x);
EXPORT double plum_mix(int64_t a, double b, bool c, const char *d);
EXPORT bool plum_is_even(int64_t n);
EXPORT bool plum_not(bool b);
EXPORT int64_t plum_length(const char *s);
EXPORT const char *plum_greeting(void);
EXPORT const char *plum_nothing(void);
EXPORT const char *plum_echo(const char *s);
EXPORT void *plum_counter_new(int64_t start);
EXPORT int64_t plum_counter_add(void *counter, int64_t by);
EXPORT void plum_counter_free(void *counter);
EXPORT void *plum_null(void);
EXPORT bool plum_is_null(void *p);
EXPORT void plum_touch(void);
EXPORT int64_t plum_touches(void);

int64_t plum_add(int64_t a, int64_t b) {
    return a + b;
}

int64_t plum_smallest(void) {
    return INT64_MIN;
}

double plum_half(double x) {
    return x / 2;
}

/* Four arguments of four kinds, in a sum that shows each arrived. */
double plum_mix(int64_t a, double b, bool c, const char *d) {
    return (double)a + b + (c ? 100.0 : 0.0) + (d != NULL ? (double)strlen(d) * 1000.0 : -1.0);
}

bool plum_is_even(int64_t n) {
    return n % 2 == 0;
}

bool plum_not(bool b) {
    return !b;
}

/* -1 for NULL (none) */
int64_t plum_length(const char *s) {
    return s != NULL ? (int64_t)strlen(s) : -1;
}

const char *plum_greeting(void) {
    return "Hello from C";
}

const char *plum_nothing(void) {
    return NULL;
}

const char *plum_echo(const char *s) {
    return s;
}

typedef struct Counter {
    int64_t value;
} Counter;

void *plum_counter_new(int64_t start) {
    Counter *c = malloc(sizeof *c);
    if (c != NULL) {
        c->value = start;
    }
    return c;
}

int64_t plum_counter_add(void *counter, int64_t by) {
    Counter *c = counter;
    c->value += by;
    return c->value;
}

void plum_counter_free(void *counter) {
    free(counter);
}

void *plum_null(void) {
    return NULL;
}

bool plum_is_null(void *p) {
    return p == NULL;
}

static int64_t touches;

void plum_touch(void) {
    touches++;
}

int64_t plum_touches(void) {
    return touches;
}
