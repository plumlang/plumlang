/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* Fuzz target: any bytes, as the text of an integer, through bigint.parse
 * in several bases; what parses must print and read back as the same
 * number, and survive the arithmetic. */
#include "fuzz.h"

static const char driver[] =
    "seed io\n"
    "seed bigint\n"
    "plant text = io.read_all()\n"
    "for base in [10, 16, 2, 36, 7] {\n"
    "    try {\n"
    "        plant a = bigint.parse(text, base)\n"
    "        assert(bigint.parse(a.to_base(base), base) == a, \"to_base reads back\")\n"
    "        assert(bigint.parse(str(a)) == a, \"str reads back\")\n"
    "        plant seven = bigint.of(7)\n"
    "        plant (q, r) = a.divmod(seven)\n"
    "        assert(q * seven + r == a, \"divmod\")\n"
    "        assert((a * a).div(a + bigint.of(1)) <= a * a, \"div\")\n"
    "        assert(a - a == bigint.of(0), \"minus\")\n"
    "        drop(a.gcd(seven), a.mod_pow(a.abs(), bigint.of(1000003)), a.bit_length(), a.sign())\n"
    "        if a.bit_length() < 64 {\n"
    "            assert(bigint.of(a.to_int()) == a, \"to_int\")\n"
    "        }\n"
    "    } catch e: ParseError {\n"
    "        drop(e.message)\n"
    "    } catch e: ZeroDivisionError {\n"
    "        drop(e.message)\n"
    "    }\n"
    "}\n";

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_driver(driver, data, size, true);
    return 0;
}
