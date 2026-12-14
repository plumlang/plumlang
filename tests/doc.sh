#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Golden tests of `plum doc` (docs/doc.md) over the sample package in
# tests/doc/sample, which has every kind of item, private ones that must
# not show, and broken doc comments:
#
#   tests/doc/expected/html/*   the site `plum doc` writes
#   tests/doc/expected/md/*     --format md
#   tests/doc/expected/json/*   --format json
#   tests/doc/expected/table/*  --format table, as docs/stdlib uses
#   tests/doc/expected/warnings.err   what it says about the doc comments
#   tests/doc/expected/test.out       `plum doc --test`, whose examples
#                                     pass but one
#   tests/doc/expected/file.json      one file, to standard output
#
# Usage:
#   sh tests/doc.sh ./plum
#   UPDATE=1 sh tests/doc.sh ./plum    rewrite the expectations (review the diff!)

PLUM=${1:-./plum}
case $PLUM in
    /* | [A-Za-z]:*) ;;
    *) PLUM=$(pwd)/$PLUM ;;
esac
cd "$(dirname "$0")/.." || exit 1
want=tests/doc/expected
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

NO_COLOR=1
export NO_COLOR
unset FORCE_COLOR

pass=0
fail=0

# Compare two files exactly, with only the shell (see golden.sh).
same_file() {
    a=$(cat "$1"; printf .)
    b=$(cat "$2"; printf .)
    [ "$a" = "$b" ]
}

show_diff() {
    if command -v diff >/dev/null 2>&1; then
        diff -u "$1" "$2" | sed '1,2d; s/^/    /' | head -n 40
    else
        echo "    expected:"; sed 's/^/      /' "$1" | head -n 20
        echo "    actual:"; sed 's/^/      /' "$2" | head -n 20
    fi
}

# expect NAME EXPECTED ACTUAL: they are the same (carriage returns aside).
expect() {
    tr -d '\r' <"$3" >"$tmp/actual"
    if [ -f "$2" ] && same_file "$2" "$tmp/actual"; then
        pass=$((pass + 1))
    elif [ -n "$UPDATE" ]; then
        mkdir -p "$(dirname "$2")"
        cp "$tmp/actual" "$2"
        echo "updated $2"
        pass=$((pass + 1))
    else
        echo "FAIL doc: $1"
        if [ -f "$2" ]; then show_diff "$2" "$tmp/actual"; else echo "    $2 is missing"; fi
        fail=$((fail + 1))
    fi
}

# exits NAME WANT GOT
exits() {
    if [ "$3" -eq "$2" ]; then
        pass=$((pass + 1))
    else
        echo "FAIL doc: $1: exit $3, expected $2"
        fail=$((fail + 1))
    fi
}

# Each format: the same files, with the same text.
for format in html md json table; do
    "$PLUM" doc tests/doc/sample --format "$format" --out "$tmp/$format" >"$tmp/out" 2>"$tmp/err"
    exits "--format $format" 0 $?
    grep -v '^plum doc: ' "$tmp/err" >"$tmp/warnings"
    expect "warnings ($format)" "$want/warnings.err" "$tmp/warnings"
    (cd "$tmp/$format" && ls) >"$tmp/files"
    [ -d "$want/$format" ] && (cd "$want/$format" && ls) >"$tmp/want-files" || : >"$tmp/want-files"
    if [ -z "$UPDATE" ] && ! same_file "$tmp/want-files" "$tmp/files"; then
        echo "FAIL doc: --format $format writes other files"
        show_diff "$tmp/want-files" "$tmp/files"
        fail=$((fail + 1))
    fi
    for f in $(cat "$tmp/files"); do
        expect "$format/$f" "$want/$format/$f" "$tmp/$format/$f"
    done
done

# Private and left-out things are nowhere.
for gone in _SECRET _watered _reset _private_helper _internal helper fixture demo counter; do
    if grep -q -- "$gone" "$tmp/json/doc.json"; then
        echo "FAIL doc: '$gone' is in the docs"
        fail=$((fail + 1))
    else
        pass=$((pass + 1))
    fi
done
# Nothing from a comment becomes markup or a script address.
if grep -q '<script>alert\|href="javascript' "$tmp/html/garden_tools.html"; then
    echo "FAIL doc: HTML from a doc comment reached the page"
    fail=$((fail + 1))
else
    pass=$((pass + 1))
fi

# The examples: all pass but one, so it fails.
"$PLUM" doc tests/doc/sample --test >"$tmp/test" 2>/dev/null
exits "--test" 1 $?
expect "--test" "$want/test.out" "$tmp/test"

# One file, as JSON on standard output.
"$PLUM" doc tests/doc/sample/soil/ph.plum --format json --out - >"$tmp/file.json" 2>"$tmp/err"
exits "one file" 0 $?
expect "one file" "$want/file.json" "$tmp/file.json"

# The standard library: every module plum stdlib lists.
"$PLUM" doc --stdlib --format json --out - >"$tmp/stdlib.json" 2>"$tmp/err"
exits "--stdlib" 0 $?
for want_name in '"name": "math"' '"signature": "sqrt(x: float) -> float"' '"name": "net.http"' '"name": "list"'; do
    if grep -q -- "$want_name" "$tmp/stdlib.json"; then
        pass=$((pass + 1))
    else
        echo "FAIL doc: --stdlib has no $want_name"
        fail=$((fail + 1))
    fi
done
"$PLUM" doc --stdlib tests/doc/sample >/dev/null 2>&1
exits "--stdlib with a path" 2 $?

# By default, a package's docs go in its doc/ directory.
mkdir -p "$tmp/copy/soil"
cp tests/doc/sample/plum.toml tests/doc/sample/garden.plum tests/doc/sample/main.plum "$tmp/copy/"
cp tests/doc/sample/soil/ph.plum "$tmp/copy/soil/"
(cd "$tmp/copy" && "$PLUM" doc >/dev/null 2>&1)
exits "default --out" 0 $?
if [ -f "$tmp/copy/doc/index.html" ] && [ -f "$tmp/copy/doc/garden_tools.soil.ph.html" ]; then
    pass=$((pass + 1))
else
    echo "FAIL doc: plum doc in a package doesn't write doc/index.html"
    fail=$((fail + 1))
fi

# net.http's helpers (websocket and the server use them) are documented as
# internal, and its API isn't.
"$PLUM" doc --stdlib --format table --out "$tmp/stdref" >/dev/null 2>&1
for name in all_values Fields TOKEN_EXTRA check_headers parse_query_fields read_headers \
    read_exactly read_chunked read_body write_message Route match_route content_type io_log \
    Server.routes Server.middleware Server.static_prefixes Server.static_dirs \
    Server.dispatch_or_500 Server.failed Server.dispatch Server.serve_file Server.serve \
    Server.switch Server.accept_all Server.run_in_background; do
    if grep -q "^| \`$name\` | .* | Internal: " "$tmp/stdref/net.http.md"; then
        pass=$((pass + 1))
    else
        echo "FAIL doc: net.http's $name isn't documented as internal"
        fail=$((fail + 1))
    fi
done
for name in Request Response Server Server.route Server.static Server.start text parse_query request; do
    if grep -q "^| \`$name\` | .* | Internal: " "$tmp/stdref/net.http.md" ||
        ! grep -q "^| \`$name\` | " "$tmp/stdref/net.http.md"; then
        echo "FAIL doc: net.http's $name is missing or documented as internal"
        fail=$((fail + 1))
    else
        pass=$((pass + 1))
    fi
done

# Wrong usage.
"$PLUM" doc tests/doc/sample --format pdf >/dev/null 2>&1
exits "--format pdf" 2 $?
"$PLUM" doc tests/doc/sample --test --out "$tmp/x" >/dev/null 2>&1
exits "--test --out" 2 $?
"$PLUM" doc "$tmp/missing.plum" >/dev/null 2>&1
exits "a missing file" 3 $?
"$PLUM" doc "$tmp" >/dev/null 2>&1
exits "a directory without plum.toml" 3 $?

echo "doc: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
