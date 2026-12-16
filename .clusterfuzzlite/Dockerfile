# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# The ClusterFuzzLite build image (issue #253): OSS-Fuzz's base builder,
# with clang, libFuzzer and the sanitizers, plus this repository. The
# workflows in .github/workflows/cflite-*.yml build it with the repository
# root as the context; build.sh then builds the fuzz targets.
FROM gcr.io/oss-fuzz-base/base-builder
RUN apt-get update && apt-get install -y --no-install-recommends make zip \
    && rm -rf /var/lib/apt/lists/*
COPY . $SRC/plumlang
WORKDIR $SRC/plumlang
COPY .clusterfuzzlite/build.sh $SRC/
