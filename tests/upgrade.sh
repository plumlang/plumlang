#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# plum upgrade (docs/upgrade.md), offline: test releases laid out as GitHub
# serves them (vX.Y.Z/plum-X.Y.Z-TARGET.tar.gz or .zip, and SHA256SUMS) in
# a temporary directory, read through PLUM_API and PLUM_DOWNLOAD_BASE as
# file:// URLs, upgrade a copy of plum. If python3 is there, the same
# releases are also served over HTTP on 127.0.0.1.
#
# A release's binary is this plum; on Linux and Windows a few bytes are
# added to its end (it still runs), so the test can tell it was replaced.
#
# Usage: sh tests/upgrade.sh ./plum

PLUM=${1:-./plum}
case $PLUM in
    /* | [A-Za-z]:*) ;;
    *) PLUM=$(pwd)/$PLUM ;;
esac
tmp=$(mktemp -d)
server=
cleanup() {
    [ -n "$server" ] && kill "$server" 2>/dev/null
    rm -rf "$tmp"
}
trap cleanup EXIT

native() {
    if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi
}
file_url() {
    printf 'file://%s\n' "$(native "$1" | sed 's|^\([A-Za-z]:\)|/\1|')"
}
sha256() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | cut -d ' ' -f 1
    else
        shasum -a 256 "$1" | cut -d ' ' -f 1
    fi
}

NO_COLOR=1
export NO_COLOR
unset FORCE_COLOR PLUM_INSTALL
HOME="$tmp/home"
USERPROFILE=$(native "$HOME")
export HOME USERPROFILE
mkdir -p "$HOME"

current=$("$PLUM" version | tr -d '\r' | cut -d ' ' -f 2)
system=$("$PLUM" version | tr -d '\r' | cut -d ' ' -f 4 | tr -d ',')
exe=plum
windows=no
case $system in
    windows-*) exe=plum.exe windows=yes target=$system ;;
    macos-*) target=macos-universal ;;
    *) target=$system ;;
esac

# release VERSION [bad]: a test release of this plum; "bad" lists a wrong checksum.
release() {
    v=$1
    name="plum-$v-$target"
    mkdir -p "$tmp/build/$name" "$tmp/releases/v$v"
    cp "$PLUM" "$tmp/build/$name/$exe"
    [ "$target" != macos-universal ] && printf 'upgrade-test-%s' "$v" >>"$tmp/build/$name/$exe"
    if [ "$windows" = yes ]; then
        archive="$name.zip"
        (cd "$tmp/build" && "$(cygpath -u "$SYSTEMROOT")/System32/tar.exe" -a -cf "../releases/v$v/$archive" "$name")
    else
        archive="$name.tar.gz"
        (cd "$tmp/build" && tar -czf "../releases/v$v/$archive" "$name")
    fi
    sum=$(sha256 "$tmp/releases/v$v/$archive")
    [ "$2" = bad ] && sum=0000000000000000000000000000000000000000000000000000000000000000
    printf '%s  %s\n' "$sum" "$archive" >"$tmp/releases/v$v/SHA256SUMS"
}
release 9.9.9
release 1.0.0
release 9.9.8 bad
printf '[{"tag_name": "v9.9.9", "name": "Plumlang 9.9.9"}]\n' >"$tmp/api.json"
PLUM_API=$(file_url "$tmp/api.json")
PLUM_DOWNLOAD_BASE=$(file_url "$tmp/releases")
export PLUM_API PLUM_DOWNLOAD_BASE

mkdir -p "$tmp/bin"
installed="$tmp/bin/$exe"
fresh() {
    rm -f "$tmp/bin/"*
    cp "$PLUM" "$installed"
}

pass=0
fail=0

# check NAME EXPECTED_EXIT PATTERN -- COMMAND...: PATTERN (grep -E) must be
# in what the command prints (both streams).
check() {
    name=$1 want=$2 pattern=$3
    shift 4
    "$@" >"$tmp/out" 2>&1 </dev/null
    got=$?
    tr -d '\r' <"$tmp/out" >"$tmp/out.txt"
    if [ "$got" -ne "$want" ]; then
        echo "FAIL $name: exit $got, expected $want"
        sed 's/^/    /' "$tmp/out.txt" | head -n 20
        fail=$((fail + 1))
    elif ! grep -Eq -- "$pattern" "$tmp/out.txt"; then
        echo "FAIL $name: the output does not match '$pattern'"
        sed 's/^/    /' "$tmp/out.txt" | head -n 20
        fail=$((fail + 1))
    else
        pass=$((pass + 1))
    fi
}

# expect NAME COMMAND...: a shell command that must succeed.
expect() {
    name=$1
    shift
    if "$@"; then
        pass=$((pass + 1))
    else
        echo "FAIL $name"
        fail=$((fail + 1))
    fi
}

unchanged() { [ "$(sha256 "$installed")" = "$(sha256 "$PLUM")" ]; }
replaced_by() { [ "$(sha256 "$installed")" = "$(sha256 "$tmp/build/plum-$1-$target/$exe")" ]; }
no_leftovers() {
    for f in "$tmp/bin/"*; do
        case ${f##*/} in "$exe" | "$exe.old") ;; *) echo "    left behind: $f"; return 1 ;; esac
    done
}

# ---- Asking, refusing, and the usage ----

fresh
check "check" 0 "^plum 9\.9\.9 is out; this is $current\." -- "$installed" upgrade --check
expect "check changes nothing" unchanged
check "check, up to date" 0 "^plum $current is up to date\." -- "$installed" upgrade --check --version "$current"
check "same version" 0 "is up to date; nothing to do" -- "$installed" upgrade --version "$current"
check "older" 1 "1\.0\.0 is older than this plum \($current\)" -- "$installed" upgrade --version 1.0.0
check "older hint" 1 "hint: plum upgrade --version 1\.0\.0 --force" -- "$installed" upgrade --version 1.0.0
expect "older changes nothing" unchanged
check "no such release" 1 "there is no release 9\.9\.7" -- "$installed" upgrade --version 9.9.7
check "bad checksum" 1 "doesn't match SHA256SUMS.*nothing was changed" -- "$installed" upgrade --version 9.9.8
expect "bad checksum changes nothing" unchanged
expect "bad checksum leaves nothing" no_leftovers
check "unknown option" 2 "unknown option '--nope'" -- "$installed" upgrade --nope
check "bad version" 2 "'banana' isn't a version" -- "$installed" upgrade --version banana

# A package manager's plum is left to it.
mkdir -p "$tmp/Cellar/plum/2.0.0/bin"
cp "$PLUM" "$tmp/Cellar/plum/2.0.0/bin/$exe"
check "homebrew" 1 "installed by Homebrew; upgrade it with that instead" -- "$tmp/Cellar/plum/2.0.0/bin/$exe" upgrade
check "homebrew hint" 1 "hint: brew upgrade plumlang/tap/plum" -- "$tmp/Cellar/plum/2.0.0/bin/$exe" upgrade
check "homebrew check" 0 "Upgrade with Homebrew: brew upgrade" -- "$tmp/Cellar/plum/2.0.0/bin/$exe" upgrade --check
choco="$tmp/chocolatey/lib/plum/tools/plum-2.0.0-windows-x86_64"
mkdir -p "$choco"
cp "$PLUM" "$choco/$exe"
check "chocolatey" 1 "installed by Chocolatey; upgrade it with that instead" -- "$choco/$exe" upgrade
check "chocolatey hint" 1 "hint: choco upgrade plum" -- "$choco/$exe" upgrade

# ---- Upgrading ----

fresh
check "upgrade" 0 "Upgraded .* from $current to 9\.9\.9\." -- "$installed" upgrade
check "upgrade checks the sum" 0 "Checked against SHA256SUMS" -- "$(fresh; echo "$installed")" upgrade
if [ "$target" != macos-universal ]; then
    expect "upgrade replaced the binary" replaced_by 9.9.9
fi
runs() { "$installed" version >/dev/null; }
expect "upgraded binary runs" runs
expect "upgrade leaves nothing" no_leftovers
if [ "$windows" = yes ]; then
    expect "the old exe is kept beside it" test -f "$installed.old"
    check "a second upgrade" 0 "Upgraded" -- "$installed" upgrade --version 9.9.9 --force
fi

fresh
check "downgrade with --force" 0 "from $current to 1\.0\.0" -- "$installed" upgrade 1.0.0 --force
if [ "$target" != macos-universal ]; then
    expect "downgrade replaced the binary" replaced_by 1.0.0
fi

# ---- Over HTTP, when python3 can serve the releases ----

if command -v python3 >/dev/null 2>&1 && [ -z "$PLUM_ORCHARD_NO_HTTP" ]; then
    python3 -u -m http.server 0 --bind 127.0.0.1 --directory "$tmp/releases" >"$tmp/server" 2>&1 &
    server=$!
    port=
    tries=0
    while [ -z "$port" ] && [ "$tries" -lt 40 ]; do
        sleep 1
        port=$(sed -n 's/.* port \([0-9][0-9]*\).*/\1/p' "$tmp/server" | head -n 1)
        tries=$((tries + 1))
    done
    if [ -n "$port" ]; then
        fresh
        PLUM_DOWNLOAD_BASE="http://127.0.0.1:$port"
        check "upgrade over HTTP" 0 "from $current to 9\.9\.9" -- "$installed" upgrade
        if [ "$target" != macos-universal ]; then
            expect "HTTP upgrade replaced the binary" replaced_by 9.9.9
        fi
        check "missing over HTTP" 1 "there is no release 9\.9\.7" -- "$installed" upgrade --version 9.9.7
    else
        echo "upgrade: the HTTP server didn't start; HTTP tests skipped"
    fi
fi

echo "upgrade: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
