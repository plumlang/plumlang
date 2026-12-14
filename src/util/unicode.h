/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * A little of Unicode, for the modules that look at characters rather
 * than bytes (regex, text): decoding UTF-8 leniently, simple case
 * mapping, which characters are letters, digits or spaces, and how many
 * columns a character takes in a terminal.
 *
 * The tables are small on purpose. Case mapping knows Latin (with its
 * extensions), Greek, Cyrillic, Armenian, Georgian, Glagolitic, Coptic,
 * fullwidth Latin and Deseret; letters and digits are those of the
 * scripts in common use, by block. Neither is the full Unicode Character
 * Database, and the modules' documentation says so.
 */
#ifndef PLUM_UTIL_UNICODE_H
#define PLUM_UTIL_UNICODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Stands for a byte that isn't part of valid UTF-8: above every code point. */
#define PLUM_UNICODE_BAD 0x110000u

typedef struct PlumUnicodeRange {
    uint32_t lo, hi; /* inclusive */
} PlumUnicodeRange;

/*
 * The character at s[0..len), len > 0: its length in bytes, with its code
 * point in *cp. A byte that doesn't start valid UTF-8 is one character of
 * its own, PLUM_UNICODE_BAD.
 */
size_t plum_unicode_decode(const char *s, size_t len, uint32_t *cp);

/* Where the character before byte `at` (> 0) of s starts. */
size_t plum_unicode_back(const char *s, size_t at);

/* The UTF-8 of a code point (not a surrogate, at most 0x10FFFF); its length. */
size_t plum_unicode_encode(uint32_t cp, char out[4]);

/* Simple (one character to one character) case mapping. */
uint32_t plum_unicode_lower(uint32_t c);
uint32_t plum_unicode_upper(uint32_t c);
/* The character that stands for c's case-insensitive class: its lowercase,
 * with the few characters whose lowercase isn't the common one (ſ, ς, K
 * the Kelvin sign) folded to it. */
uint32_t plum_unicode_fold(uint32_t c);

bool plum_unicode_is_letter(uint32_t c);
bool plum_unicode_is_digit(uint32_t c); /* any script's decimal digits */
bool plum_unicode_is_space(uint32_t c);
/* Has a different lowercase (an uppercase letter), or uppercase. */
bool plum_unicode_is_upper(uint32_t c);
bool plum_unicode_is_lower(uint32_t c);

/* The letters and the digits, as sorted ranges (for regex's \w). */
extern const PlumUnicodeRange plum_unicode_letters[];
extern const size_t plum_unicode_letter_count;
extern const PlumUnicodeRange plum_unicode_digits[];
extern const size_t plum_unicode_digit_count;
extern const PlumUnicodeRange plum_unicode_spaces[];
extern const size_t plum_unicode_space_count;

/* Is c in the sorted ranges? */
bool plum_unicode_in(const PlumUnicodeRange *ranges, size_t count, uint32_t c);

/*
 * Columns c takes in a terminal: 0 for combining marks, zero-width and
 * control characters, 2 for East Asian wide and fullwidth characters
 * (and emoji shown wide), 1 for the rest.
 */
int plum_unicode_width(uint32_t c);

#endif /* PLUM_UTIL_UNICODE_H */
