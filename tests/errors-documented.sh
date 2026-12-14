#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Every error code used in src/ has a "### CODE" section in docs/errors.md,
# and every documented code is still used, or marked retired, or marked
# planned (reserved for a designed feature that isn't implemented yet). A
# planned code that src/ uses must drop its "(planned)" mark. The copy
# built into plum for `plum explain` (src/cli/explain_text.c) must match
# the page: regenerate it with `make errors-embed`.
here=$(dirname "$0")
root="$here/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# find, not grep --exclude: BusyBox grep (the release's static Linux build)
# has no --exclude, and explain_text.c quotes every code.
find "$root/src" -type f ! -name explain_text.c -exec grep -hoE '"[EW][0-9]{4}"' {} + \
    | tr -d '"' | sort -u >"$tmp/used"
sed -n 's/^### \([EW][0-9]\{4\}\).*/\1/p' "$root/docs/errors.md" | sort -u >"$tmp/documented"
grep -E '^### [EW][0-9]{4} \(retired\)' "$root/docs/errors.md" | sed 's/^### \([EW][0-9]*\).*/\1/' \
    | sort -u >"$tmp/retired"
grep -E '^### [EW][0-9]{4} \(planned\)' "$root/docs/errors.md" | sed 's/^### \([EW][0-9]*\).*/\1/' \
    | sort -u >"$tmp/planned"

status=0
while read -r code; do
    grep -qx "$code" "$tmp/documented" || { echo "errors: $code is used in src/ but not documented in docs/errors.md"; status=1; }
done <"$tmp/used"
while read -r code; do
    grep -qx "$code" "$tmp/used" || grep -qx "$code" "$tmp/retired" || grep -qx "$code" "$tmp/planned" ||
        { echo "errors: $code is documented but no longer used; mark it '(retired)'"; status=1; }
done <"$tmp/documented"
while read -r code; do
    grep -qx "$code" "$tmp/used" &&
        { echo "errors: $code is used in src/ now; remove its '(planned)' mark in docs/errors.md"; status=1; }
done <"$tmp/planned"

sh "$root/tools/embed-errors.sh" "$root/docs/errors.md" >"$tmp/explain_text.c"
if [ "$(cat "$tmp/explain_text.c"; printf .)" != "$(cat "$root/src/cli/explain_text.c"; printf .)" ]; then
    echo "errors: src/cli/explain_text.c is out of date; run 'make errors-embed'"
    status=1
fi

[ "$status" -eq 0 ] && echo "errors: $(wc -l <"$tmp/used" | tr -d ' ') codes, all documented"
exit "$status"
