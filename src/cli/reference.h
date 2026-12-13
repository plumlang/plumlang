/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The reference of a standard module written in Plumlang (src/stdlib/plum),
 * as `plum stdlib` prints it: its public functions, constants, kinds and
 * trees with their methods, each with its signature as written in the
 * source and the first sentence of the comment above it.
 */
#ifndef PLUM_CLI_REFERENCE_H
#define PLUM_CLI_REFERENCE_H

#include "stdlib/embedded.h"

#include <stdbool.h>

/* Is `m` a module a program may seed (not plum's own tools, plum.*)? */
bool plum_reference_listed(const PlumEmbeddedModule *m);

/* Print `m`'s reference: plain text, or the Markdown table docs/stdlib uses. */
void plum_reference_print(const PlumEmbeddedModule *m, bool markdown);

#endif /* PLUM_CLI_REFERENCE_H */
