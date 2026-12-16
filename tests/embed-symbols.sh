#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# libplum.a defines no global symbol but the API of include/plum/embed.h,
# and defines all of it. Everything else (plum's own functions, and the
# vendored SQLite and Mbed TLS) is local, so a program linking libplum
# can have its own sqlite3_open or mbedtls_* without clashing with ours,
# or having its calls bound to our copies.
#
# Usage: sh tests/embed-symbols.sh LIBPLUM.a SYMBOLS
# SYMBOLS is the list the Makefile makes from embed.h, one name a line.

LC_ALL=C
export LC_ALL

LIB=${1:?usage: sh tests/embed-symbols.sh LIBPLUM.a SYMBOLS}
SYMS=${2:?usage: sh tests/embed-symbols.sh LIBPLUM.a SYMBOLS}
NM=${NM:-nm}

tmp=${TMPDIR:-/tmp}/plum-embed-symbols.$$
trap 'rm -f "$tmp".*' EXIT INT TERM

# Defined global symbols: a capital type letter other than U (undefined).
# Mach-O names start with an underscore of their own.
prefix=
if [ "$(uname -s 2>/dev/null)" = Darwin ]; then
    prefix=_
fi
"$NM" -g "$LIB" | awk -v p="$prefix" '
    NF >= 3 && $2 ~ /^[A-TV-Z]$/ {
        name = $3
        if (p != "" && substr(name, 1, 1) == p) name = substr(name, 2)
        print name
    }' | sort -u > "$tmp.defined"
sort -u "$SYMS" > "$tmp.api"

if [ ! -s "$tmp.api" ]; then
    echo "embed-symbols: no API symbols in $SYMS" >&2
    exit 1
fi
status=0
extra=$(comm -23 "$tmp.defined" "$tmp.api")
if [ -n "$extra" ]; then
    echo "embed-symbols: $LIB defines global symbols outside include/plum/embed.h:" >&2
    echo "$extra" | head -20 >&2
    status=1
fi
missing=$(comm -13 "$tmp.defined" "$tmp.api")
if [ -n "$missing" ]; then
    echo "embed-symbols: $LIB doesn't define these functions of include/plum/embed.h:" >&2
    echo "$missing" >&2
    status=1
fi
if [ "$status" -eq 0 ]; then
    echo "embed-symbols: ok ($(wc -l < "$tmp.api" | tr -d ' ') API symbols, nothing else global)"
fi
exit "$status"
