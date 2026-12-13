/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * plum explain CODE: the full explanation of an error or warning code,
 * from the copy of docs/errors.md built into plum (explain_text.c).
 *
 *   plum explain E0402     the explanation, with an example and the fix
 *   plum explain e0402     the same; 0402 alone looks for E0402, then W0402
 *   plum explain --list    every code, with the part of the page it is in
 */
#include "cli/explain.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* "e0402" as "E0402", "0402" as "E0402" or "W0402": the code, or NULL. */
static const PlumExplanation *find(const char *arg) {
    char code[6];
    size_t n = strlen(arg);
    if (n == 4) {
        snprintf(code, sizeof code, "E%s", arg);
        const PlumExplanation *e = plum_explanation(code);
        if (e == NULL) {
            code[0] = 'W';
            e = plum_explanation(code);
        }
        return e;
    }
    if (n != 5) {
        return NULL;
    }
    for (size_t i = 0; i < n; i++) {
        code[i] = (char)toupper((unsigned char)arg[i]);
    }
    code[n] = '\0';
    return plum_explanation(code);
}

static void print_title(const PlumExplanation *e) {
    if (e->status[0] != '\0') {
        printf("%s (%s): %s\n", e->code, e->status, e->group);
    } else {
        printf("%s: %s\n", e->code, e->group);
    }
}

int plum_explain_command(int argc, char **argv) {
    if (argc == 1 && strcmp(argv[0], "--list") == 0) {
        for (size_t i = 0; plum_explanation_at(i) != NULL; i++) {
            print_title(plum_explanation_at(i));
        }
        return 0;
    }
    if (argc != 1 || argv[0][0] == '-') {
        fputs("plum: error: `plum explain` takes one error code\n"
              "  hint: plum explain E0402, or plum explain --list for every code\n",
              stderr);
        return 2;
    }
    const PlumExplanation *e = find(argv[0]);
    if (e == NULL) {
        fprintf(stderr,
                "plum: error: there is no error code '%s'\n"
                "  hint: codes look like E0402 or W0501; plum explain --list shows them all\n",
                argv[0]);
        return 2;
    }
    print_title(e);
    putchar('\n');
    fputs(e->text, stdout);
    return 0;
}
