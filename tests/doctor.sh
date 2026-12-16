#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# plum doctor (docs/doctor.md), offline: a copy of plum in a temporary
# directory, run with a PATH, home, package cache, Orchard and CA bundle
# made for each case. The network check reads a file:// Orchard.
#
# Usage: sh tests/doctor.sh ./plum

PLUM=${1:-./plum}
case $PLUM in
    /* | [A-Za-z]:*) ;;
    *) PLUM=$(pwd)/$PLUM ;;
esac
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'chmod -R u+w "$tmp" 2>/dev/null; rm -rf "$tmp"' EXIT

# Paths as plum.exe sees them on Windows (MSYS2); as they are elsewhere.
native() {
    if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi
}
windows=no
case $(uname -s) in MINGW* | MSYS* | CYGWIN*) windows=yes ;; esac
exe=plum
[ "$windows" = yes ] && exe=plum.exe

NO_COLOR=1
export NO_COLOR
unset FORCE_COLOR PLUM_INSTALL
HOME="$tmp/home"
USERPROFILE=$(native "$HOME")
PLUM_HOME=$(native "$tmp/plumhome")
SSL_CERT_FILE=$(native "$here/tls/ca.pem")
PLUM_ORCHARD="file://$(native "$tmp/orchard" | sed 's|^\([A-Za-z]:\)|/\1|')"
export HOME USERPROFILE PLUM_HOME SSL_CERT_FILE PLUM_ORCHARD
mkdir -p "$HOME" "$tmp/bin" "$tmp/orchard"
cp "$PLUM" "$tmp/bin/$exe"
printf '{"packages": [{"name": "a"}, {"name": "b"}]}\n' >"$tmp/orchard/search.json"
base_path=$PATH

pass=0
fail=0

# check NAME EXPECTED_EXIT PATTERN -- COMMAND...: PATTERN (for grep -E)
# must be in its standard output.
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

doctor="$tmp/bin/$exe"

# All well: on PATH first, a writable cache, a CA bundle; no network.
PATH="$tmp/bin:$base_path"
check "version line" 0 '^plum [0-9]+\.[0-9]+\.[0-9]+ ' -- "$doctor" doctor
check "binary" 0 "^OK +binary: .*bin.$exe" -- "$doctor" doctor
check "on PATH" 0 '^OK +PATH: `plum` runs this binary' -- "$doctor" doctor
check "cache not made" 0 '^OK +Orchard cache: .*not made yet' -- "$doctor" doctor
check "orchard url" 0 '^OK +Orchard: file://.*\(PLUM_ORCHARD\)' -- "$doctor" doctor
check "no network" 0 '^SKIP +Orchard reachable: not checked' -- "$doctor" doctor
check "tls" 0 '^OK +TLS: 1 trusted CA certificate, from .*ca\.pem \(SSL_CERT_FILE\)' -- "$doctor" doctor
check "no editors" 0 '^INFO +editors: no Plumlang extension' -- "$doctor" doctor
check "summary" 0 '^0 warnings, 0 failures$' -- "$doctor" doctor
check "unknown option" 2 "unknown option '--nope'" -- "$doctor" doctor --nope

# The network check, against the file:// Orchard.
check "network" 0 '^OK +Orchard reachable: 2 packages listed' -- "$doctor" doctor --network
mv "$tmp/orchard/search.json" "$tmp/search.json"
check "network, no index" 1 '^FAIL +Orchard reachable: .*no such file' -- "$doctor" doctor --network
mv "$tmp/search.json" "$tmp/orchard/search.json"
# (A variable set on a function's line stays set after it in some shells,
# so each is set, used and put back.)
orchard=$PLUM_ORCHARD
PLUM_ORCHARD=ftp://example.com
check "orchard scheme" 1 "^FAIL +Orchard: ftp://example.com \(PLUM_ORCHARD\) isn't a URL" -- "$doctor" doctor
PLUM_ORCHARD=http://example.com
check "orchard http" 0 '^WARN +Orchard: http://example.com .*plain HTTP' -- "$doctor" doctor
PLUM_ORCHARD=$orchard

# PATH: not there; another plum first; another plum later.
PATH="$base_path"
if ! command -v plum >/dev/null 2>&1; then
    check "not on PATH" 0 "^WARN +PATH: this plum isn't on PATH" -- "$doctor" doctor
fi
mkdir -p "$tmp/other"
printf '#!/bin/sh\necho other\n' >"$tmp/other/$exe"
chmod +x "$tmp/other/$exe"
PATH="$tmp/other:$tmp/bin:$base_path"
check "shadowed" 0 '^WARN +PATH: `plum` runs .*other.plum' -- "$doctor" doctor
PATH="$tmp/bin:$tmp/other:$base_path"
check "another later" 0 '^WARN +PATH: another plum, .*other.plum.*, is later on PATH' -- "$doctor" doctor
check "warnings counted" 0 '^1 warning, 0 failures$' -- "$doctor" doctor
PATH="$tmp/bin:$base_path"

# The cache: made and writable; not writable (not as root, which may write anywhere).
mkdir -p "$tmp/plumhome/orchard/hello-1.0.0"
check "cache" 0 '^OK +Orchard cache: .*orchard \(1 package\), writable' -- "$doctor" doctor
if [ "$windows" = no ] && [ "$(id -u)" != 0 ]; then
    chmod a-w "$tmp/plumhome/orchard"
    check "cache read-only" 1 "^FAIL +Orchard cache: .* can't be written" -- "$doctor" doctor
    check "cache fix" 1 'fix: make it yours' -- "$doctor" doctor
    chmod u+w "$tmp/plumhome/orchard"
fi

# TLS: a bundle without certificates.
printf 'not a certificate\n' >"$tmp/empty.pem"
cas=$SSL_CERT_FILE
SSL_CERT_FILE=$(native "$tmp/empty.pem")
check "no CAs" 1 '^FAIL +TLS: no trusted CA certificates in .*empty\.pem \(SSL_CERT_FILE\)' -- "$doctor" doctor
SSL_CERT_FILE=$cas

# Editors: the VS Code extension's folder.
mkdir -p "$HOME/.vscode/extensions/plum-lang.plum-lang-1.0.0"
check "vscode" 0 '^INFO +editors: the Plumlang extension for VS Code \(plum-lang\.plum-lang-1\.0\.0\)' -- "$doctor" doctor

# What installed it: a copy in a Homebrew cellar, and in the install script's place.
mkdir -p "$tmp/Cellar/plum/9.9.9/bin" "$HOME/.plum/bin"
cp "$PLUM" "$tmp/Cellar/plum/9.9.9/bin/$exe"
cp "$PLUM" "$HOME/.plum/bin/$exe"
check "homebrew" 0 '^OK +binary: .*Cellar.*, installed by Homebrew' -- "$tmp/Cellar/plum/9.9.9/bin/$exe" doctor
mkdir -p "$tmp/chocolatey/lib/plum/tools/plum-9.9.9-windows-x86_64"
cp "$PLUM" "$tmp/chocolatey/lib/plum/tools/plum-9.9.9-windows-x86_64/$exe"
check "chocolatey" 0 '^OK +binary: .*chocolatey.*, installed by Chocolatey' -- "$tmp/chocolatey/lib/plum/tools/plum-9.9.9-windows-x86_64/$exe" doctor
check "install script" 0 '^OK +binary: .*, installed by the install script' -- "$HOME/.plum/bin/$exe" doctor

echo "doctor: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
