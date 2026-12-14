/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
#include "check.h"
#include "suites.h"
#include "util/fmt.h"

#include <math.h>

void plum_test_fmt(void) {
    char buf[PLUM_FLOAT_BUF];
    CHECK_STR(plum_format_float(1.0, buf), "1.0");
    CHECK_STR(plum_format_float(0.1, buf), "0.1");
    CHECK_STR(plum_format_float(19.99, buf), "19.99");
    CHECK_STR(plum_format_float(3.5, buf), "3.5");
    CHECK_STR(plum_format_float(-2.25, buf), "-2.25");
    CHECK_STR(plum_format_float(1e20, buf), "1e+20");
    CHECK_STR(plum_format_float(6.022e23, buf), "6.022e+23");
    CHECK_STR(plum_format_float(2.5e-3, buf), "0.0025");
    CHECK_STR(plum_format_float(0.1 + 0.2, buf), "0.30000000000000004");
    CHECK_STR(plum_format_float(0.0, buf), "0.0");
    CHECK_STR(plum_format_float(-0.0, buf), "-0.0");
    CHECK_STR(plum_format_float(1e300 * 1e300, buf), "inf");
    CHECK_STR(plum_format_float(-(1e300 * 1e300), buf), "-inf");
    CHECK_STR(plum_format_float(NAN, buf), "nan");
    CHECK_STR(plum_format_float(123456789.0, buf), "123456789.0");
    CHECK_STR(plum_format_float(1e9, buf), "1000000000.0");
    CHECK_STR(plum_format_float(100.0, buf), "100.0");
    CHECK_STR(plum_format_float(1e15, buf), "1000000000000000.0");
    CHECK_STR(plum_format_float(1e16, buf), "1e+16");
    CHECK_STR(plum_format_float(1e-5, buf), "1e-05");
    CHECK_STR(plum_format_float(1.5e-7, buf), "1.5e-07");
    CHECK_STR(plum_format_float(0.0001, buf), "0.0001");
    CHECK_STR(plum_format_float(-1.25e300, buf), "-1.25e+300");
    CHECK_STR(plum_format_float(5e-324, buf), "5e-324");
    CHECK_STR(plum_format_float(1.7976931348623157e308, buf), "1.7976931348623157e+308");
    CHECK_STR(plum_format_float(1000.0005, buf), "1000.0005");

    /* Halves away from zero, judged on the exact value (spec 4.10). */
    CHECK(plum_float_tie_away(2.5, 0) > 2.5);
    CHECK(plum_float_tie_away(-2.5, 0) < -2.5);
    CHECK(plum_float_tie_away(0.125, 2) > 0.125);
    CHECK(plum_float_tie_away(0.125, 3) == 0.125);
    CHECK(plum_float_tie_away(2.675, 2) == 2.675); /* not exactly a half */
    CHECK(plum_float_tie_away(3.0, 0) == 3.0);
    CHECK(plum_float_tie_away(25.0, -1) > 25.0);
    CHECK(plum_float_tie_away(35.0, -1) > 35.0);
    CHECK(plum_float_tie_away(26.0, -1) == 26.0);
    CHECK(plum_float_tie_away(250.0, -2) > 250.0);
    CHECK(plum_float_tie_away(0.0, 0) == 0.0);
    CHECK(isinf(plum_float_tie_away(INFINITY, 0)));

    PlumFormat spec;
    char error[200];
    CHECK(plum_format_parse("08,.2f", &spec, error, sizeof error));
    CHECK(spec.zero && spec.group && spec.width == 8 && spec.precision == 2 && spec.type == 'f');
    CHECK(plum_format_parse("0>5", &spec, error, sizeof error));
    CHECK(!spec.zero && spec.align == '>' && spec.fill[0] == '0' && spec.width == 5);
    CHECK(!plum_format_parse("<05", &spec, error, sizeof error));
    CHECK(!plum_format_parse(",x", &spec, error, sizeof error));
    CHECK(!plum_format_parse("q", &spec, error, sizeof error));
}
