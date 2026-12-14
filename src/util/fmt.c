/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "util/fmt.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

char *plum_format_float(double value, char buf[PLUM_FLOAT_BUF]) {
    if (isnan(value)) {
        strcpy(buf, "nan");
        return buf;
    }
    if (isinf(value)) {
        strcpy(buf, value > 0 ? "inf" : "-inf");
        return buf;
    }

    /* The fewest significant digits that read back as the same value. */
    char sci[PLUM_FLOAT_BUF];
    for (int precision = 1; precision <= 17; precision++) {
        snprintf(sci, sizeof sci, "%.*e", precision - 1, value);
        if (strtod(sci, NULL) == value) {
            break;
        }
    }

    /* Split "-d.ddde+XX" into sign, digits and decimal exponent. */
    const char *s = sci;
    bool negative = *s == '-';
    if (negative) {
        s++;
    }
    char digits[20];
    size_t ndigits = 0;
    for (; *s != 'e'; s++) {
        if (*s != '.') {
            digits[ndigits++] = *s;
        }
    }
    int exponent = atoi(s + 1);
    while (ndigits > 1 && digits[ndigits - 1] == '0') {
        ndigits--; /* trailing zeros carry no information */
    }

    char *out = buf;
    if (negative) {
        *out++ = '-';
    }
    if (exponent >= -4 && exponent < 16) {
        /* Positional, like Python's repr: 0.0025, 1000000000.0 */
        if (exponent < 0) {
            *out++ = '0';
            *out++ = '.';
            for (int i = -1; i > exponent; i--) {
                *out++ = '0';
            }
            memcpy(out, digits, ndigits);
            out += ndigits;
        } else {
            size_t whole = (size_t)exponent + 1;
            for (size_t i = 0; i < whole; i++) {
                *out++ = i < ndigits ? digits[i] : '0';
            }
            *out++ = '.';
            if (ndigits > whole) {
                memcpy(out, digits + whole, ndigits - whole);
                out += ndigits - whole;
            } else {
                *out++ = '0';
            }
        }
        *out = '\0';
    } else {
        /* Scientific: 1e+20, 6.022e+23, 1e-05 */
        *out++ = digits[0];
        if (ndigits > 1) {
            *out++ = '.';
            memcpy(out, digits + 1, ndigits - 1);
            out += ndigits - 1;
        }
        snprintf(out, PLUM_FLOAT_BUF - (size_t)(out - buf), "e%c%02d", exponent < 0 ? '-' : '+',
                 exponent < 0 ? -exponent : exponent);
    }
    return buf;
}

double plum_float_tie_away(double x, int digits) {
    if (!isfinite(x) || x == 0.0) {
        return x;
    }
    /* |x| = m * 2^q with m odd. x * 10^digits is a whole number and a half
     * exactly when 2 * m * 2^q * 10^digits is odd, that is when
     * q == -digits - 1 and, for digits below 0, 5^-digits divides m. */
    int exponent;
    double fraction = frexp(fabs(x), &exponent);
    uint64_t m = (uint64_t)ldexp(fraction, 53);
    int q = exponent - 53;
    while ((m & 1) == 0) {
        m >>= 1;
        q++;
    }
    if (q != -digits - 1) {
        return x;
    }
    if (digits < 0) {
        if (-digits > 22) {
            return x; /* 5^23 is more than any m */
        }
        uint64_t five = 1;
        for (int i = 0; i < -digits; i++) {
            five *= 5;
        }
        if (m % five != 0) {
            return x;
        }
    }
    return nextafter(x, x > 0 ? INFINITY : -INFINITY);
}

/* Bytes taken by the first character of s[0..n). */
static size_t first_char(const char *s, size_t n) {
    size_t i = n > 0 ? 1 : 0;
    while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80) {
        i++;
    }
    return i;
}

bool plum_format_parse(const char *f, PlumFormat *spec, char *error, size_t error_size) {
    memset(spec, 0, sizeof *spec);
    strcpy(spec->fill, " ");
    spec->precision = -1;
    if (f == NULL) {
        return true;
    }
    size_t n = strlen(f), i = 0;
    /* [fill] align: the fill is one character, possibly multi-byte. */
    size_t first = first_char(f, n);
    if (first < n && strchr("<>^", f[first]) != NULL && first <= 4) {
        memcpy(spec->fill, f, first);
        spec->fill[first] = '\0';
        spec->align = f[first];
        i = first + 1;
    } else if (n > 0 && strchr("<>^", f[0]) != NULL) {
        spec->align = f[0];
        i = 1;
    }
    if (i < n && f[i] == '0') {
        if (spec->align != 0) {
            snprintf(error, error_size,
                     "\"%s\": a '0' before the width pads a number with zeros and takes no "
                     "alignment; write \"05\", or \"0>5\" for '0' as the fill",
                     f);
            return false;
        }
        spec->zero = true;
        i++;
    }
    while (i < n && f[i] >= '0' && f[i] <= '9') {
        spec->width = spec->width * 10 + (f[i++] - '0');
        if (spec->width > 4096) {
            snprintf(error, error_size, "the width in \"%s\" is too large (at most 4096)", f);
            return false;
        }
    }
    if (i < n && f[i] == ',') {
        spec->group = true;
        i++;
    }
    if (i < n && f[i] == '.') {
        i++;
        spec->precision = 0;
        if (i >= n || f[i] < '0' || f[i] > '9') {
            snprintf(error, error_size, "\"%s\" needs digits after '.'", f);
            return false;
        }
        while (i < n && f[i] >= '0' && f[i] <= '9') {
            spec->precision = spec->precision * 10 + (f[i++] - '0');
            if (spec->precision > 100) {
                snprintf(error, error_size, "the precision in \"%s\" is too large (at most 100)",
                         f);
                return false;
            }
        }
    }
    if (i < n && strchr("dfexXob", f[i]) != NULL) {
        spec->type = f[i++];
    }
    if (i != n) {
        snprintf(error, error_size,
                 "\"%s\" is not a format; formats look like .2, >8, <10, 05, \",\", x or b", f);
        return false;
    }
    if (spec->group && spec->type != 0 && strchr("xXobe", spec->type) != NULL) {
        snprintf(error, error_size,
                 "\"%s\": ',' separates the thousands of a whole or decimal number, so it "
                 "doesn't go with '%c'",
                 f, spec->type);
        return false;
    }
    return true;
}

void plum_write_quoted(FILE *out, const char *text, size_t len) {
    fputc('"', out);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        switch (c) {
        case '\n':
            fputs("\\n", out);
            break;
        case '\t':
            fputs("\\t", out);
            break;
        case '\r':
            fputs("\\r", out);
            break;
        case '\0':
            fputs("\\0", out);
            break;
        case '"':
            fputs("\\\"", out);
            break;
        case '\\':
            fputs("\\\\", out);
            break;
        case '{':
            fputs("\\{", out);
            break;
        case '}':
            fputs("\\}", out);
            break;
        default:
            if (c < 0x20 || c == 0x7F) {
                fprintf(out, "\\u{%X}", (unsigned)c);
            } else {
                fputc((int)c, out);
            }
        }
    }
    fputc('"', out);
}
