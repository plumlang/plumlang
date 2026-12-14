/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Fuzz target: any bytes, as gzip, zlib or raw DEFLATE data, through the
 * inflater under the compress and archive modules (src/stdlib/deflate.c).
 * The first byte picks the format and a deflate level; the rest is the
 * data. Whatever decompresses is compressed again and must read back the
 * same, and nothing may pass the output limit.
 */
#include "fuzz.h"

#include "stdlib/deflate.h"

#define FUZZ_LIMIT ((uint64_t)1 << 20)

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size == 0) {
        return 0;
    }
    PlumZFormat format = (PlumZFormat)(data[0] % 3);
    int level = (data[0] >> 2) % 10;
    PlumZStream s = {0};
    s.limit = FUZZ_LIMIT;
    PlumZBuffer out = {0};
    PlumZStatus status =
        plum_z_inflate_bytes(&s, format, data + 1, size - 1, (data[0] & 0x80) != 0, &out);
    if (out.len > FUZZ_LIMIT || s.in_total > size - 1) {
        abort();
    }
    if (status == PLUM_Z_OK) {
        if (s.out_total != out.len) {
            abort();
        }
        PlumZStream again = {0};
        PlumZBuffer packed = {0}, back = {0};
        if (plum_z_deflate_bytes(&again, format, level, out.data, out.len, &packed) != PLUM_Z_OK) {
            abort();
        }
        again.limit = 0;
        if (plum_z_inflate_bytes(&again, format, packed.data, packed.len, false, &back) !=
                PLUM_Z_OK ||
            back.len != out.len || (out.len > 0 && memcmp(back.data, out.data, out.len) != 0)) {
            abort();
        }
        plum_z_buffer_free(&packed);
        plum_z_buffer_free(&back);
    } else if (s.message[0] == '\0') {
        abort(); /* every failure says why */
    }
    plum_z_buffer_free(&out);
    return 0;
}
