/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* Fuzz target: any bytes, as a template, through template.render_text,
 * and through check and render in a set where it may include another
 * template and itself. */
#include "fuzz.h"

static const char driver[] =
    "seed io\n"
    "seed template\n"
    "plant text = io.read_all()\n"
    "plant data: Json = {\"name\": \"<a & 'b'>\", \"items\": [1, \"two\", 3.5, none, good],\n"
    "    \"user\": {\"name\": \"x\", \"tags\": [\"a\", \"b\"]}, \"n\": 3, \"empty\": []}\n"
    "try {\n"
    "    drop(template.render_text(text, data))\n"
    "} catch e: ParseError {\n"
    "    drop(e.message)\n"
    "} catch e: ValueError {\n"
    "    drop(e.message)\n"
    "}\n"
    "plant set = {\"page\": text, \"part\": r\"\"\"{{ name }}{% for i in items %}{{ i }}{% end "
    "%}\"\"\"}\n"
    "try {\n"
    "    template.check(set)\n"
    "    drop(template.render(set, \"page\", data, html: bad))\n"
    "} catch e: ParseError {\n"
    "    drop(e.message)\n"
    "} catch e: ValueError {\n"
    "    drop(e.message)\n"
    "}\n";

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_driver(driver, data, size, true);
    return 0;
}
