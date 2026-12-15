#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Build every fuzz target for OSS-Fuzz (https://google.github.io/oss-fuzz/),
# with the compilers, flags and fuzzing engine it gives in the environment,
# and put them in $OUT with their seed corpora, dictionaries and options.
# OSS-Fuzz's projects/plumlang/build.sh runs it from the repository:
#
#   sh tests/fuzz/oss-fuzz-build.sh
#
# Environment (OSS-Fuzz sets all of them):
#   CC, CXX               the C compiler, and the C++ one that links
#   CFLAGS, CXXFLAGS      the sanitizer and coverage flags of this build
#   LIB_FUZZING_ENGINE    the fuzzing engine to link (libFuzzer, AFL++, ...)
#   OUT                   where the targets and their files go
#   WORK                  optional: scratch space (default: build/)
#
# Each target NAME of the Makefile's FUZZ_TARGETS becomes $OUT/fuzz_NAME,
# with fuzz_NAME_seed_corpus.zip (from corpus.sh), fuzz_NAME.options (the
# libFuzzer limits run.sh uses) and, for the targets that read source
# text, fuzz_NAME.dict (plum.dict).

set -eu

: "${CC:?set CC}" "${CXX:?set CXX}" "${OUT:?set OUT}"
: "${LIB_FUZZING_ENGINE:?set LIB_FUZZING_ENGINE}"
cflags=${CFLAGS-}
cxxflags=${CXXFLAGS-}
mkdir -p "$OUT"
out=$(cd "$OUT" && pwd)

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
cd "$root"

build=build/oss-fuzz
seeds=${WORK:-$root/build}/plum-fuzz-seeds
jobs=$(nproc 2>/dev/null || echo 2)

# The Makefile adds its own flags to CFLAGS and LDFLAGS, so OSS-Fuzz's
# go in through FUZZ_CFLAGS and FUZZ_LDFLAGS instead (they reach the
# vendored Mbed TLS and SQLite too). Warnings stay on but are not errors:
# OSS-Fuzz's clang is newer than the ones CI uses.
unset CFLAGS CXXFLAGS LDFLAGS
rm -rf "$build"
make -j"$jobs" fuzz-build BUILD="$build" \
    FUZZ_CC="$CC" FUZZ_LD="$CXX" \
    FUZZ_CFLAGS="$cflags" FUZZ_LDFLAGS="$cxxflags" \
    LIB_FUZZING_ENGINE="$LIB_FUZZING_ENGINE" \
    WARN="-Wall -Wextra"

sh "$here/corpus.sh" "$seeds"
n=0
for bin in "$build"/fuzz-*; do
    [ -f "$bin" ] && [ -x "$bin" ] || continue
    t=${bin##*/fuzz-}
    name=fuzz_$t
    cp "$bin" "$out/$name"
    if [ -n "$(ls -A "$seeds/$t" 2>/dev/null)" ]; then
        rm -f "$out/${name}_seed_corpus.zip"
        (cd "$seeds/$t" && zip -q -r "$out/${name}_seed_corpus.zip" .)
    fi
    {
        echo "[libfuzzer]"
        echo "max_len = 16384"
        echo "malloc_limit_mb = 1024"
    } >"$out/$name.options"
    case $t in
        lexer | parser | check | run) cp "$here/plum.dict" "$out/$name.dict" ;;
    esac
    n=$((n + 1))
done
rm -rf "$seeds"

if [ "$n" -eq 0 ]; then
    echo "oss-fuzz-build: no fuzz targets were built" >&2
    exit 1
fi
echo "oss-fuzz-build: $n fuzz targets in $out"
