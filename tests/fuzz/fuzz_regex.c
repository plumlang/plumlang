/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* Fuzz target: any bytes, as a pattern (the first line) and a text (the
 * rest), through every function of the regex module, which must agree
 * with each other. The fuzz build caps patterns at a small program
 * (PLUM_REGEX_MAX_PROGRAM, Makefile) so that every input runs quickly. */
#include "fuzz.h"

static const char driver[] =
    "seed io\n"
    "seed regex\n"
    "plant input = io.read_all()\n"
    "plant parts = regex.search(r\"(?s)\\A([^\\n]*)\\n?(.*)\\z\", input) ?? {\"1\": \"\", \"2\": "
    "\"\"}\n"
    "plant pattern = parts[\"1\"]\n"
    "plant text = parts[\"2\"]\n"
    "if text.byte_len() <= 1024 {\n"
    "    try {\n"
    "        plant first = regex.search(pattern, text)\n"
    "        assert(regex.contains(pattern, text) == (first != none), \"contains and search "
    "agree\")\n"
    "        plant all = regex.find_all(pattern, text)\n"
    "        plant groups = regex.search_all(pattern, text)\n"
    "        assert(len(all) == len(groups), \"find_all and search_all agree\")\n"
    "        if plant m = first {\n"
    "            assert(len(all) > 0 and all[0] == m[\"0\"], \"the first of find_all is search\")\n"
    "        }\n"
    "        assert(regex.replace(pattern, text, \"$0\") == text, \"replacing with $0 changes "
    "nothing\")\n"
    "        drop(regex.full_match(pattern, text), len(regex.split(pattern, text)))\n"
    "        assert(regex.full_match(regex.escape(text), text) != none, \"escape matches "
    "itself\")\n"
    "        drop(regex.replace(pattern, text, \"<$$${0}>\"))\n"
    "    } catch e: ValueError {\n"
    "        drop(e.message)\n"
    "    }\n"
    "}\n";

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_driver(driver, data, size, true);
    return 0;
}
