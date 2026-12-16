#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Rewrite the Reference section of each docs/stdlib/MODULE.md, between
# <!-- reference:begin --> and <!-- reference:end -->, from what
# `plum doc --stdlib --format table` writes: the modules written in C from
# their registry (the signatures and lines `plum stdlib` lists), and those
# written in Plumlang from their `##` doc comments. The prose above the
# markers is written by hand and left alone. With --check, change nothing
# and fail if a page is out of date, has no markers, or is missing.
#
# Usage: sh tools/stdlib-docs.sh ./plum [--check]
plum=${1:-./plum}
check=$2
root=$(dirname "$0")/..
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if ! "$plum" doc --stdlib --format table --out "$tmp/ref" 2>"$tmp/err"; then
    cat "$tmp/err"
    echo "stdlib: plum doc --stdlib failed"
    exit 1
fi
status=0
count=0
for table in "$tmp"/ref/*.md; do
    module=$(basename "$table" .md)
    page="$root/docs/stdlib/$module.md"
    count=$((count + 1))
    if [ ! -f "$page" ]; then
        echo "stdlib: docs/stdlib/$module.md is missing"
        status=1
        continue
    fi
    if ! grep -q '^<!-- reference:begin -->$' "$page" || ! grep -q '^<!-- reference:end -->$' "$page"; then
        echo "stdlib: docs/stdlib/$module.md has no <!-- reference:begin --> and <!-- reference:end --> lines"
        status=1
        continue
    fi
    awk -v table="$table" '
        /^<!-- reference:end -->$/ { while ((getline line < table) > 0) print line; skip = 0 }
        !skip { print }
        /^<!-- reference:begin -->$/ { skip = 1 }' "$page" >"$tmp/page"
    if [ "$(cat "$page"; printf .)" != "$(cat "$tmp/page"; printf .)" ]; then
        if [ "$check" = "--check" ]; then
            echo "stdlib: docs/stdlib/$module.md is out of date; run 'make stdlib-doc'"
            status=1
        else
            cp "$tmp/page" "$page"
            echo "docs/stdlib/$module.md updated"
        fi
    fi
done
if [ "$count" -eq 0 ]; then
    echo "stdlib: plum doc --stdlib wrote no tables"
    status=1
fi
if [ "$check" = "--check" ] && [ $status -eq 0 ]; then
    echo "stdlib: $count modules, documented"
fi
exit $status
