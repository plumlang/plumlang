#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# The plum-check pre-commit hook (.pre-commit-hooks.yaml): runs
# `plum check` on each file pre-commit passes, since it takes one file at a
# time, and fails if any of them has an error. Needs plum on PATH.

if ! command -v plum >/dev/null 2>&1; then
	echo "plum-check: plum is not on PATH; install it: https://plum.elixpo.com/docs/install/" >&2
	exit 1
fi

status=0
for file in "$@"; do
	plum check "$file" || status=1
done
exit "$status"
