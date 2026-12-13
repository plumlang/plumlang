/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* Fuzz target: any bytes, as the text of a decimal number, through
 * Decimal(text); what parses must print and read back as the same number,
 * and survive the arithmetic and every rounding. */
#include "fuzz.h"

static const char driver[] =
    "seed io\n"
    "seed decimal { Decimal, Rounding }\n"
    "plant text = io.read_all()\n"
    "try {\n"
    "    plant a = Decimal(text)\n"
    "    assert(Decimal(str(a)) == a and str(Decimal(str(a))) == str(a), \"str reads back\")\n"
    "    plant one = Decimal(\"1\")\n"
    "    assert(a + a - a == a and a * one == a, \"+ - *\")\n"
    "    assert(a.div(one, a.places()) == a, \"div by one\")\n"
    "    assert(\"{a:.2}\" == str(a.quantize(2)), \"{a:.2}\")\n"
    "    for mode in [Rounding.HalfEven, Rounding.HalfUp, Rounding.Down, Rounding.Up] {\n"
    "        plant q = a.quantize(0, mode)\n"
    "        assert((q - a).abs() < one, \"quantize stays within one\")\n"
    "    }\n"
    "    plant third = Decimal(\"3\")\n"
    "    drop(a / third, a.div(third, 5), a.sign(), a.to_float(), -a)\n"
    "    if a.abs() < Decimal(\"1e15\") {\n"
    "        assert(Decimal(str(a.to_int())) == a.quantize(0, Rounding.Down), \"to_int\")\n"
    "    }\n"
    "    if a != Decimal(\"0\") {\n"
    "        drop(one / a, third.div(a, 3))\n"
    "    }\n"
    "} catch e: ParseError {\n"
    "    drop(e.message)\n"
    "} catch e: ValueError {\n"
    "    drop(e.message)\n"
    "}\n";

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_driver(driver, data, size, true);
    return 0;
}
