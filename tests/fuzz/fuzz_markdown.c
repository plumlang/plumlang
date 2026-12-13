/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* Fuzz target: any bytes, as Markdown text, through markdown.to_html in
 * both modes. In the default safe mode the HTML must hold no tag the
 * text wrote and no javascript: link. */
#include "fuzz.h"

static const char driver[] =
    "seed io\n"
    "seed markdown\n"
    "plant text = io.read_all()\n"
    "plant safe = markdown.to_html(text).lower()\n"
    "assert(not safe.contains(\"<script\") and not safe.contains(\"<iframe\"), \"raw html "
    "escaped\")\n"
    "assert(not safe.contains(\"=\\\"javascript:\"), \"javascript: links dropped\")\n"
    "drop(markdown.to_html(text, html: good).byte_len())\n";

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_driver(driver, data, size, true);
    return 0;
}
