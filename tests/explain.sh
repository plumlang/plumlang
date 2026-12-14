#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# plum explain: every code documented in docs/errors.md is explainable,
# with its own text, and nothing else is. (tests/errors-documented.sh
# checks that the built-in copy matches the page.)
#
# Usage: sh tests/explain.sh ./plum
PLUM=${1:-./plum}
here=$(dirname "$0")
root="$here/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

status=0
sed -n 's/^### \([EW][0-9]\{4\}\).*/\1/p' "$root/docs/errors.md" >"$tmp/documented"
count=0
while read -r code; do
    count=$((count + 1))
    if ! "$PLUM" explain "$code" >"$tmp/out" 2>"$tmp/err"; then
        echo "explain: plum explain $code failed"
        sed 's/^/    /' "$tmp/err"
        status=1
        continue
    fi
    first=$(head -n 1 "$tmp/out" | tr -d '\r')
    case $first in
        "$code: "* | "$code ("*) ;;
        *) echo "explain: plum explain $code begins '$first'"; status=1 ;;
    esac
    # The first line of the section's text is the explanation's third.
    want=$(awk -v code="$code" '
        $0 ~ "^### " code { found = 1; next }
        found && /^#/ { exit }
        found && NF { print; exit }' "$root/docs/errors.md" | tr -d '\r')
    got=$(sed -n 3p "$tmp/out" | tr -d '\r')
    if [ "$got" != "$want" ] && [ "$got" != "    $want" ]; then
        echo "explain: plum explain $code says '$got', docs/errors.md '$want'"
        status=1
    fi
done <"$tmp/documented"

listed=$("$PLUM" explain --list | wc -l | tr -d ' ')
if [ "$listed" -ne "$count" ]; then
    echo "explain: plum explain --list shows $listed codes; docs/errors.md has $count"
    status=1
fi

# Lower case and a bare number find the code; an unknown one is an error.
"$PLUM" explain e0402 | head -n 1 | grep -q '^E0402: ' || { echo "explain: e0402 isn't E0402"; status=1; }
"$PLUM" explain 0501 | head -n 1 | grep -q '^E0501: ' || { echo "explain: 0501 isn't E0501"; status=1; }
"$PLUM" explain E9999 >/dev/null 2>"$tmp/err"
[ $? -eq 2 ] && grep -q "no error code 'E9999'" "$tmp/err" || { echo "explain: E9999 isn't refused"; status=1; }
"$PLUM" explain >/dev/null 2>&1
[ $? -eq 2 ] || { echo "explain: no code isn't a usage error"; status=1; }

[ "$status" -eq 0 ] && echo "explain: all $count documented codes are explainable"
exit "$status"
