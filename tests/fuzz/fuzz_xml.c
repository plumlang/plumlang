/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* Fuzz target: any bytes, as XML text, through xml.parse (with and without
 * keep_space), the tree helpers and xml.stringify, whose output must read
 * back as the same tree. */
#include "fuzz.h"

static const char driver[] =
    "seed io\n"
    "seed xml\n"
    "branch walk(el: Json, depth: int) -> int {\n"
    "    plant n = 1\n"
    "    if depth > 600 { return n }\n"
    "    for c in xml.children(el) { n += walk(c, depth + 1) }\n"
    "    drop(xml.text(el).byte_len(), xml.attr(el, \"id\"), xml.child(el, \"a\").is_null())\n"
    "    return n\n"
    "}\n"
    "plant text = io.read_all()\n"
    "for keep in [bad, good] {\n"
    "    try {\n"
    "        plant top = xml.parse(text, keep_space: keep)\n"
    "        walk(top, 0)\n"
    "        plant once = xml.stringify(top)\n"
    "        assert(xml.stringify(xml.parse(once, keep_space: good)) == once, \"reads back\")\n"
    "        plant pretty = xml.stringify(top, indent: 2)\n"
    "        assert(xml.stringify(xml.parse(pretty)) == xml.stringify(xml.parse(once)), "
    "\"indented\")\n"
    "    } catch e: ParseError {\n"
    "        drop(e.message)\n"
    "    }\n"
    "}\n";

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_driver(driver, data, size, true);
    return 0;
}
