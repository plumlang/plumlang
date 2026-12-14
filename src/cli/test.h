/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* The test runner: plum test [paths...] [--filter TEXT] [--json] (docs/test.md). */
#ifndef PLUM_CLI_TEST_H
#define PLUM_CLI_TEST_H

#include <stddef.h>

/* Run it with the arguments after `test`. Returns the exit code: 0 when
 * every test passed (or there were none), 1 when one failed or a test file
 * has errors, 2 for wrong usage, 3 when a path could not be read. */
int plum_test_command(int argc, char **argv);

/*
 * Check, compile and run a program held in memory, as a test runs:
 * `text` (malloc'd, NUL-terminated at `len`) moves here, and `path` names
 * it in messages and places its relative imports. What it printed comes
 * back in *output, and its compile or runtime errors in *errors (both
 * plum_alloc'd). Returns its exit code: 0 when it ran to the end.
 * `plum doc --test` runs the examples of doc comments with it.
 */
int plum_test_run_text(const char *path, char *text, size_t len, char **output, char **errors);

#endif /* PLUM_CLI_TEST_H */
