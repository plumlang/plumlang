#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Build the .deb and .rpm packages from a release's static Linux archives:
#
#   sh tools/release/linux-packages.sh <dist> <outdir>
#
# <dist> holds plum-<version>-linux-{x86_64,arm64,riscv64}.tar.gz, as
# package.sh writes them. For each one, writes to <outdir>
# plum_<version>_<arch>.deb (amd64, arm64, riscv64) and
# plum-<version>-1.<arch>.rpm (x86_64, aarch64, riscv64), from the template
# packaging/linux/nfpm.yaml.in. Needs nfpm (https://nfpm.goreleaser.com)
# on PATH. File times in the packages are the commit's, so one commit
# always gives the same packages.
set -eu
[ $# -eq 2 ] || { echo "usage: linux-packages.sh <dist> <outdir>" >&2; exit 2; }
root="$(cd "$(dirname "$0")/../.." && pwd)"
dist=$1 outdir=$2
command -v nfpm > /dev/null || { echo "linux-packages.sh: nfpm is not on PATH" >&2; exit 1; }
version="$(sh "$root/tools/release/version.sh")"
mtime="$(git -C "$root" log -1 --format=%cI 2> /dev/null || date -u +%Y-%m-%dT%H:%M:%SZ)"
mkdir -p "$outdir"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

for pair in amd64:x86_64 arm64:arm64 riscv64:riscv64; do
    arch="${pair%%:*}" target="${pair#*:}"
    archive="$dist/plum-$version-linux-$target.tar.gz"
    [ -f "$archive" ] || { echo "linux-packages.sh: $archive is missing" >&2; exit 1; }
    tar -xzf "$archive" -C "$work"
    src="$work/plum-$version-linux-$target"
    sed "s|@ARCH@|$arch|g; s|@VERSION@|$version|g; s|@MTIME@|$mtime|g; s|@SRC@|$src|g" \
        "$root/packaging/linux/nfpm.yaml.in" > "$work/nfpm-$arch.yaml"
    for packager in deb rpm; do
        nfpm package --config "$work/nfpm-$arch.yaml" --packager "$packager" --target "$outdir/"
    done
done
