/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Every built-in method a program can name is documented: the methods of
 * list, map, set, deque, heap and counter (vm/methods.c) and of str
 * (stdlib/string.c), which `plum stdlib list|map|set|...|str`, docs/stdlib
 * and the language server show.
 */
#include "check.h"
#include "stdlib/native.h"
#include "suites.h"
#include "vm/methods.h"

#include <string.h>

static bool documented(const PlumNativeFunction *fn) {
    return fn != NULL && fn->signature != NULL && strncmp(fn->signature, "(self: ", 7) == 0 &&
           fn->doc != NULL && fn->doc[0] != '\0';
}

void plum_test_methods(void) {
    for (int r = PLUM_RECEIVER_LIST; r < PLUM_RECEIVER_COUNT; r++) {
        const PlumNativeModule *ref = plum_method_reference_of((PlumMethodReceiver)r);
        REQUIRE(ref != NULL);
        CHECK(plum_method_reference(ref->name) == ref);
        /* each method has an entry */
        for (int m = 0; m < PLUM_METHOD_COUNT; m++) {
            const char *name = plum_method_name((PlumMethod)m);
            if (strchr(name, ' ') != NULL || plum_method_find((PlumMethodReceiver)r, name) != m) {
                continue; /* picked by the compiler, or another receiver's */
            }
            const PlumNativeFunction *fn = plum_native_function(ref, name);
            if (!documented(fn)) {
                fprintf(stderr, "the %s method '%s' has no entry in its reference (vm/methods.c)\n",
                        ref->name, name);
            }
            CHECK(documented(fn));
        }
        /* and each entry is a method */
        for (size_t i = 0; i < ref->function_count; i++) {
            const char *name = ref->functions[i].name;
            if (plum_method_find((PlumMethodReceiver)r, name) < 0) {
                fprintf(stderr, "the %s reference lists '%s', which isn't a method\n", ref->name,
                        name);
            }
            CHECK(plum_method_find((PlumMethodReceiver)r, name) >= 0);
        }
    }
    CHECK(plum_method_reference("str") == NULL);

    const PlumNativeModule *str = plum_native_module("str");
    REQUIRE(str != NULL);
    for (size_t i = 0; i < str->function_count; i++) {
        const PlumNativeFunction *fn = &str->functions[i];
        CHECK(fn->doc != NULL && fn->doc[0] != '\0');
    }
}
