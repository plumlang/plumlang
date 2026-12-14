#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Print src/stdlib/ffi_shapes.c: a call of every shape of foreign function
# (src/stdlib/ffi.h, docs/ffi.md), each through a function pointer of
# exactly its C type. A shape is a result (void, int64_t, double, bool or
# a pointer) and up to MAX arguments (int64_t, double, bool or a pointer),
# numbered as plum_ffi_shape (src/stdlib/ffi.c) numbers them: by result,
# then by the number of arguments, then by their classes as digits in
# base 4, the first argument the most significant.
#
# Usage: sh tools/ffi-shapes.sh > src/stdlib/ffi_shapes.c   (make ffi-shapes)
MAX=$(sed -n 's/^#define PLUM_FFI_MAX_ARGS \([0-9]*\).*/\1/p' "$(dirname "$0")/../src/stdlib/ffi.h")
LC_ALL=C awk -v max="$MAX" '
BEGIN {
    # class names: the type in C, and the field of PlumFfiValue
    type[1] = "I"; field[1] = "i"
    type[2] = "D"; field[2] = "d"
    type[3] = "B"; field[3] = "b"
    type[4] = "P"; field[4] = "p"
    rtype[0] = "void"
    for (k = 1; k <= 4; k++) rtype[k] = type[k]
    print "/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */"
    print "/*"
    print " * Written by tools/ffi-shapes.sh (make ffi-shapes); do not edit."
    print " *"
    print " * Every shape of foreign function (src/stdlib/ffi.h), called through a"
    print " * function pointer of exactly its type: I is int64_t, D double, B bool"
    print " * and P a pointer."
    print " */"
    print "#include \"stdlib/ffi.h\""
    print ""
    print "typedef int64_t I;"
    print "typedef double D;"
    print "typedef bool B;"
    print "typedef void *P;"
    print ""
    print "bool plum_ffi_invoke(int shape, PlumFfiFn fn, const PlumFfiValue *a, PlumFfiValue *r) {"
    print "    switch (shape) {"
    shape = 0
    for (res = 0; res <= 4; res++) {
        for (n = 0; n <= max; n++) {
            combos = 4 ^ n
            for (c = 0; c < combos; c++) {
                params = ""; call = ""; rest = c
                for (i = n - 1; i >= 0; i--) {
                    cls[i] = rest % 4 + 1
                    rest = int(rest / 4)
                }
                for (i = 0; i < n; i++) {
                    params = params (i > 0 ? ", " : "") type[cls[i]]
                    call = call (i > 0 ? ", " : "") "a[" i "]." field[cls[i]]
                }
                if (n == 0) params = "void"
                target = res == 0 ? "" : "r->" field[res] " = "
                printf "    case %d:\n", shape
                printf "        %s((%s(*)(%s))fn)(%s);\n", target, rtype[res], params, call
                printf "        return true;\n"
                shape++
            }
        }
    }
    print "    default:"
    print "        (void)a;"
    print "        (void)r;"
    print "        return false;"
    print "    }"
    print "}"
}'
