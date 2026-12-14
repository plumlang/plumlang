/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* Fuzz target: any bytes, as YAML text, through yaml.parse_all and
 * yaml.parse, and each document through yaml.stringify, which must read
 * back as the same document. */
#include "fuzz.h"

static const char driver[] =
    "seed io\n"
    "seed yaml\n"
    "plant text = io.read_all()\n"
    "try {\n"
    "    for doc in yaml.parse_all(text) {\n"
    "        plant once = yaml.stringify(doc)\n"
    "        assert(yaml.stringify(yaml.parse(once)) == once, \"stringify reads back\")\n"
    "    }\n"
    "    drop(yaml.parse(text))\n"
    "} catch e: ParseError {\n"
    "    drop(e.message)\n"
    "}\n";

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_driver(driver, data, size, true);
    return 0;
}
