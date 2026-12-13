#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Install a plum .deb or .rpm the way a user would, check it, and remove it.
# Run as root in a clean Debian, Ubuntu or Fedora container:
#
#   sh tools/release/test-linux-package.sh <package> <version>
#
# The release workflow runs it for every package it builds.
set -eu
[ $# -eq 2 ] || { echo "usage: test-linux-package.sh <package> <version>" >&2; exit 2; }
pkg=$1 version=$2
case $pkg in /*) ;; *) pkg="$PWD/$pkg" ;; esac
fail() { echo "test-linux-package.sh: $*" >&2; exit 1; }

case $pkg in
    *.deb)
        export DEBIAN_FRONTEND=noninteractive
        apt-get update -qq
        apt-get install -y -qq "$pkg" > /dev/null
        dpkg -s plum | grep -F "Version: $version-1"
        files() { dpkg-deb --fsys-tarfile "$pkg" | tar -tf - | sed 's|^\./|/|'; }
        licence=/usr/share/doc/plum/copyright
        remove() { apt-get remove -y -qq plum > /dev/null; } ;;
    *.rpm)
        dnf install -y -q "$pkg"
        rpm -q plum | grep -F "plum-$version-1"
        rpm -V plum || fail "rpm -V found changed files"
        rpm -q --licensefiles plum | grep -F /usr/share/licenses/plum/LICENSE
        files() { rpm -qlp "$pkg"; }
        licence=/usr/share/licenses/plum/LICENSE
        remove() { dnf remove -y -q plum; } ;;
    *) fail "not a .deb or .rpm: $pkg" ;;
esac

# Container images may leave out /usr/share/doc (but keep the licence), so
# the README is looked for in the package's file list.
files | grep -qx /usr/bin/plum || fail "the package has no /usr/bin/plum"
files | grep -qx /usr/share/doc/plum/README.md || fail "the package has no README"
test -x /usr/bin/plum || fail "/usr/bin/plum was not installed"
plum --version | grep -F "plum $version " || fail "unexpected version: $(plum --version)"
grep -q 'Apache License' "$licence" || fail "no licence at $licence"
dir="$(mktemp -d)"
printf 'drop("hello")\n' > "$dir/hello.plum"
[ "$(plum run "$dir/hello.plum")" = hello ] || fail "plum run gave the wrong output"
plum check "$dir/hello.plum"
rm -rf "$dir"

remove
! test -e /usr/bin/plum || fail "plum is still installed after removal"
echo "ok: $(basename "$pkg")"
