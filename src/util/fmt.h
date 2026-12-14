/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* Turning values into text the way Plumlang prints them (spec 3.2.1). */
#ifndef PLUM_UTIL_FMT_H
#define PLUM_UTIL_FMT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* Room for any float: sign, 17 digits, point, exponent, NUL. */
#define PLUM_FLOAT_BUF 32

/*
 * The shortest text that reads back as the same double, always with a
 * '.' or an exponent. Exponents from -4 to 15 are written out in full
 * (0.0025, 1000000000.0), others in scientific notation (1e+20, 1e-05),
 * as in Python: inf, -inf and nan as they are.
 * Returns `buf`.
 */
char *plum_format_float(double value, char buf[PLUM_FLOAT_BUF]);

/*
 * x, or the next double away from zero when x is exactly halfway between
 * two numbers with `digits` decimals (`digits` below 0: tens, hundreds).
 * Rounding the result to that many decimals, by printf or round(), then
 * rounds halves away from zero, judged on x's exact value: 2.5 gives 3
 * and 0.125 to 2 decimals 0.13, but 2.675 (stored as 2.67499999...) to 2
 * decimals stays 2.67. Interpolation and math.round share this rule
 * (spec 4.10).
 */
double plum_float_tie_away(double x, int digits);

/*
 * An interpolation format (spec 4.10):
 *
 *     [[fill] align] ["0"] [width] [","] ["." precision] [type]
 */
typedef struct PlumFormat {
    char fill[5];   /* one UTF-8 character */
    char align;     /* 0, '<', '>', '^' */
    bool zero;      /* "0": pad a number with zeros after its sign */
    bool group;     /* ",": thousands separators */
    long width;     /* 0: none */
    long precision; /* -1: none */
    char type;      /* 0 or one of d f e x X o b */
} PlumFormat;

/*
 * Read a format (NULL: none). On text that isn't one, returns false and
 * writes the reason into `error`. Shared by the parser, which reports a
 * format it can read in the source as E0129, and the runtime.
 */
bool plum_format_parse(const char *f, PlumFormat *spec, char *error, size_t error_size);

/* Write `len` bytes of text as a double-quoted literal with escapes. */
void plum_write_quoted(FILE *out, const char *text, size_t len);

#endif /* PLUM_UTIL_FMT_H */
