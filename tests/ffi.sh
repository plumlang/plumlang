#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Foreign functions (docs/ffi.md) against a real C library: the programs
# in tests/ffi call tests/ffi/plumffi.c, built as a shared library, and
# their output is compared as golden tests (tests/golden.sh) are. They
# run from a copy, next to the library they load ("./plumffi").
#
#   sh tests/ffi.sh ./plum [LIBRARY]
#
# LIBRARY is the library already built (CMake builds it for MSVC);
# without it, $CC (cc) builds it here. Also checks that
# src/stdlib/ffi_shapes.c is what tools/ffi-shapes.sh writes.
#
# A plum that can't load libraries at all (a static musl build, like the
# Linux release binaries) skips the rest, with a message.
set -u
PLUM=${1:-./plum}
LIBRARY=${2:-}
here=$(dirname "$0")
root="$here/.."

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

status=0
sh "$root/tools/ffi-shapes.sh" >"$work/shapes.c"
if [ "$(cat "$work/shapes.c"; printf .)" != "$(cat "$root/src/stdlib/ffi_shapes.c"; printf .)" ]; then
    echo "ffi: src/stdlib/ffi_shapes.c is out of date; run 'make ffi-shapes'"
    status=1
fi

case $(uname -s 2>/dev/null) in
    Darwin) suffix=dylib ;;
    MINGW* | MSYS* | CYGWIN* | Windows_NT) suffix=dll ;;
    *) suffix=so ;;
esac
mkdir "$work/tests"
if [ -n "$LIBRARY" ]; then
    cp "$LIBRARY" "$work/tests/plumffi.$suffix"
else
    ${CC:-cc} -shared -fPIC -o "$work/tests/plumffi.$suffix" "$root/tests/ffi/plumffi.c" || {
        echo "ffi: FAIL: the test library didn't build"
        exit 1
    }
fi
cp "$root"/tests/ffi/*.plum "$root"/tests/ffi/*.out "$work/tests/"

# Can this plum load a library at all?
printf 'foreign "./plumffi" {\n    branch plum_add(a: int, b: int) -> int\n}\ndrop(plum_add(1, 2))\n' \
    >"$work/probe.plum"
cp "$work/tests/plumffi.$suffix" "$work/"
if ! "$PLUM" run --allow-ffi "$work/probe.plum" >"$work/probe.out" 2>&1; then
    if grep -q "not supported" "$work/probe.out"; then
        echo "ffi: skipped (this plum can't load libraries: $(sed -n 1p "$work/probe.out"))"
        exit $status
    fi
    echo "ffi: FAIL: a call into the test library"
    sed 's/^/    /' "$work/probe.out"
    exit 1
fi

sh "$root/tests/golden.sh" "$PLUM" "$work/tests" | sed 's/^golden:/ffi:/' >"$work/result"
cat "$work/result"
grep -q "^ffi: .* 0 failed" "$work/result" || status=1
exit $status
