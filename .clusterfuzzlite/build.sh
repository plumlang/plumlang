#!/bin/sh -eu
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# ClusterFuzzLite's build step (issue #253): build every fuzz target into
# $OUT with the compiler, sanitizer and engine it sets, exactly as OSS-Fuzz
# would (see tests/fuzz/oss-fuzz-build.sh).
sh "$SRC/plumlang/tests/fuzz/oss-fuzz-build.sh"
