/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * DEFLATE, zlib and gzip (deflate.h), from RFC 1950, 1951 and 1952.
 *
 * Inflate decodes Huffman codes through a 9-bit table, and the rare longer
 * codes bit by bit from the counts of each length. Deflate finds matches
 * through hash chains over a 64 KiB window (lazily from level 4 up, as
 * zlib does), and writes each block as stored, fixed or dynamic Huffman,
 * whichever is smallest.
 */
#include "stdlib/deflate.h"

#include "util/alloc.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Checksums                                                           */
/* ------------------------------------------------------------------ */

/* CRC-32 of each byte, polynomial 0xedb88320 (RFC 1952 section 8). */
static const uint32_t crc_table[256] = {
    0x00000000u, 0x77073096u, 0xee0e612cu, 0x990951bau, 0x076dc419u, 0x706af48fu, 0xe963a535u,
    0x9e6495a3u, 0x0edb8832u, 0x79dcb8a4u, 0xe0d5e91eu, 0x97d2d988u, 0x09b64c2bu, 0x7eb17cbdu,
    0xe7b82d07u, 0x90bf1d91u, 0x1db71064u, 0x6ab020f2u, 0xf3b97148u, 0x84be41deu, 0x1adad47du,
    0x6ddde4ebu, 0xf4d4b551u, 0x83d385c7u, 0x136c9856u, 0x646ba8c0u, 0xfd62f97au, 0x8a65c9ecu,
    0x14015c4fu, 0x63066cd9u, 0xfa0f3d63u, 0x8d080df5u, 0x3b6e20c8u, 0x4c69105eu, 0xd56041e4u,
    0xa2677172u, 0x3c03e4d1u, 0x4b04d447u, 0xd20d85fdu, 0xa50ab56bu, 0x35b5a8fau, 0x42b2986cu,
    0xdbbbc9d6u, 0xacbcf940u, 0x32d86ce3u, 0x45df5c75u, 0xdcd60dcfu, 0xabd13d59u, 0x26d930acu,
    0x51de003au, 0xc8d75180u, 0xbfd06116u, 0x21b4f4b5u, 0x56b3c423u, 0xcfba9599u, 0xb8bda50fu,
    0x2802b89eu, 0x5f058808u, 0xc60cd9b2u, 0xb10be924u, 0x2f6f7c87u, 0x58684c11u, 0xc1611dabu,
    0xb6662d3du, 0x76dc4190u, 0x01db7106u, 0x98d220bcu, 0xefd5102au, 0x71b18589u, 0x06b6b51fu,
    0x9fbfe4a5u, 0xe8b8d433u, 0x7807c9a2u, 0x0f00f934u, 0x9609a88eu, 0xe10e9818u, 0x7f6a0dbbu,
    0x086d3d2du, 0x91646c97u, 0xe6635c01u, 0x6b6b51f4u, 0x1c6c6162u, 0x856530d8u, 0xf262004eu,
    0x6c0695edu, 0x1b01a57bu, 0x8208f4c1u, 0xf50fc457u, 0x65b0d9c6u, 0x12b7e950u, 0x8bbeb8eau,
    0xfcb9887cu, 0x62dd1ddfu, 0x15da2d49u, 0x8cd37cf3u, 0xfbd44c65u, 0x4db26158u, 0x3ab551ceu,
    0xa3bc0074u, 0xd4bb30e2u, 0x4adfa541u, 0x3dd895d7u, 0xa4d1c46du, 0xd3d6f4fbu, 0x4369e96au,
    0x346ed9fcu, 0xad678846u, 0xda60b8d0u, 0x44042d73u, 0x33031de5u, 0xaa0a4c5fu, 0xdd0d7cc9u,
    0x5005713cu, 0x270241aau, 0xbe0b1010u, 0xc90c2086u, 0x5768b525u, 0x206f85b3u, 0xb966d409u,
    0xce61e49fu, 0x5edef90eu, 0x29d9c998u, 0xb0d09822u, 0xc7d7a8b4u, 0x59b33d17u, 0x2eb40d81u,
    0xb7bd5c3bu, 0xc0ba6cadu, 0xedb88320u, 0x9abfb3b6u, 0x03b6e20cu, 0x74b1d29au, 0xead54739u,
    0x9dd277afu, 0x04db2615u, 0x73dc1683u, 0xe3630b12u, 0x94643b84u, 0x0d6d6a3eu, 0x7a6a5aa8u,
    0xe40ecf0bu, 0x9309ff9du, 0x0a00ae27u, 0x7d079eb1u, 0xf00f9344u, 0x8708a3d2u, 0x1e01f268u,
    0x6906c2feu, 0xf762575du, 0x806567cbu, 0x196c3671u, 0x6e6b06e7u, 0xfed41b76u, 0x89d32be0u,
    0x10da7a5au, 0x67dd4accu, 0xf9b9df6fu, 0x8ebeeff9u, 0x17b7be43u, 0x60b08ed5u, 0xd6d6a3e8u,
    0xa1d1937eu, 0x38d8c2c4u, 0x4fdff252u, 0xd1bb67f1u, 0xa6bc5767u, 0x3fb506ddu, 0x48b2364bu,
    0xd80d2bdau, 0xaf0a1b4cu, 0x36034af6u, 0x41047a60u, 0xdf60efc3u, 0xa867df55u, 0x316e8eefu,
    0x4669be79u, 0xcb61b38cu, 0xbc66831au, 0x256fd2a0u, 0x5268e236u, 0xcc0c7795u, 0xbb0b4703u,
    0x220216b9u, 0x5505262fu, 0xc5ba3bbeu, 0xb2bd0b28u, 0x2bb45a92u, 0x5cb36a04u, 0xc2d7ffa7u,
    0xb5d0cf31u, 0x2cd99e8bu, 0x5bdeae1du, 0x9b64c2b0u, 0xec63f226u, 0x756aa39cu, 0x026d930au,
    0x9c0906a9u, 0xeb0e363fu, 0x72076785u, 0x05005713u, 0x95bf4a82u, 0xe2b87a14u, 0x7bb12baeu,
    0x0cb61b38u, 0x92d28e9bu, 0xe5d5be0du, 0x7cdcefb7u, 0x0bdbdf21u, 0x86d3d2d4u, 0xf1d4e242u,
    0x68ddb3f8u, 0x1fda836eu, 0x81be16cdu, 0xf6b9265bu, 0x6fb077e1u, 0x18b74777u, 0x88085ae6u,
    0xff0f6a70u, 0x66063bcau, 0x11010b5cu, 0x8f659effu, 0xf862ae69u, 0x616bffd3u, 0x166ccf45u,
    0xa00ae278u, 0xd70dd2eeu, 0x4e048354u, 0x3903b3c2u, 0xa7672661u, 0xd06016f7u, 0x4969474du,
    0x3e6e77dbu, 0xaed16a4au, 0xd9d65adcu, 0x40df0b66u, 0x37d83bf0u, 0xa9bcae53u, 0xdebb9ec5u,
    0x47b2cf7fu, 0x30b5ffe9u, 0xbdbdf21cu, 0xcabac28au, 0x53b39330u, 0x24b4a3a6u, 0xbad03605u,
    0xcdd70693u, 0x54de5729u, 0x23d967bfu, 0xb3667a2eu, 0xc4614ab8u, 0x5d681b02u, 0x2a6f2b94u,
    0xb40bbe37u, 0xc30c8ea1u, 0x5a05df1bu, 0x2d02ef8du,
};

uint32_t plum_crc32(uint32_t crc, const void *data, size_t len) {
    const unsigned char *p = data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc = crc_table[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
    }
    return ~crc;
}

uint32_t plum_adler32(uint32_t adler, const void *data, size_t len) {
    const unsigned char *p = data;
    uint32_t a = adler & 0xffff, b = adler >> 16;
    while (len > 0) {
        /* 5552 bytes is the most that can't overflow b before the modulo */
        size_t run = len < 5552 ? len : 5552;
        len -= run;
        while (run-- > 0) {
            a += *p++;
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return b << 16 | a;
}

/* ------------------------------------------------------------------ */
/* What both directions share                                          */
/* ------------------------------------------------------------------ */

#define WSIZE        32768u /* the window: the farthest back a match reaches */
#define MIN_MATCH    3
#define MAX_MATCH    258
#define LITLEN_CODES 286 /* 0-255 bytes, 256 the end of a block, 257-285 lengths */
#define DIST_CODES   30
#define CL_CODES     19 /* the code length alphabet */

/* RFC 1951 section 3.2.5: the base and extra bits of each length and distance code */
static const uint16_t len_base[29] = {3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                      15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                      67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                      2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t dist_base[30] = {
    1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t dist_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                       6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
/* The order code length code lengths are sent in (section 3.2.7) */
static const uint8_t cl_order[CL_CODES] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                           11, 4,  12, 3, 13, 2, 14, 1, 15};

/* The fixed Huffman code lengths (section 3.2.6). */
static void fixed_lengths(uint8_t *lit, uint8_t *dist) {
    for (int i = 0; i < 288; i++) {
        lit[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    }
    for (int i = 0; i < 30; i++) {
        dist[i] = 5;
    }
}

void plum_z_buffer_free(PlumZBuffer *b) {
    plum_free(b->data);
    b->data = NULL;
    b->len = b->cap = 0;
}

/* ------------------------------------------------------------------ */
/* Inflate                                                             */
/* ------------------------------------------------------------------ */

#define FAST_BITS 9
#define OUT_SIZE  (2 * WSIZE) /* the last 32 KiB written, and room for the next */
#define IN_SIZE   16384

/* A Huffman code, as the counts of each code length and the symbols in
 * code order (enough to decode any code), and a table that decodes codes
 * of up to FAST_BITS bits at once: length << 10 | symbol, 0 if longer. */
typedef struct Huff {
    uint16_t count[16];
    uint16_t symbol[288];
    uint16_t fast[1 << FAST_BITS];
} Huff;

typedef struct Inflater {
    PlumZStream *s;
    PlumZStatus status;
    unsigned char in[IN_SIZE];
    size_t in_pos, in_len;
    bool in_end;
    uint64_t bits; /* bits read but not used, the next one lowest */
    int nbits;
    unsigned char *out;
    size_t out_pos, out_flushed;
    uint64_t member_out; /* bytes this DEFLATE stream has written: how far back a match may reach */
    PlumZFormat format;
    uint32_t check; /* the checksum of what this member wrote */
    Huff lit, dist;
} Inflater;

/* Stop with `status` and the message (the first problem wins). */
static bool fail(Inflater *z, PlumZStatus status, const char *message) {
    if (z->status == PLUM_Z_OK) {
        z->status = status;
        snprintf(z->s->message, sizeof z->s->message, "%s", message);
    }
    return false;
}

/* The next input byte, or -1 at the end (or after a read error). */
static int next_byte(Inflater *z) {
    if (z->in_pos == z->in_len) {
        if (z->in_end) {
            return -1;
        }
        ptrdiff_t got = z->s->read(z->s->read_ctx, z->in, sizeof z->in);
        if (got <= 0 || (size_t)got > sizeof z->in) {
            z->in_end = true;
            if (got != 0) {
                fail(z, PLUM_Z_IO, "the input couldn't be read");
            }
            return -1;
        }
        z->in_pos = 0;
        z->in_len = (size_t)got;
    }
    z->s->in_total++;
    return z->in[z->in_pos++];
}

/* Make sure at least `n` (at most 32) bits are waiting. */
static bool need(Inflater *z, int n) {
    while (z->nbits < n) {
        int c = next_byte(z);
        if (c < 0) {
            return fail(z, PLUM_Z_BAD, "the data ends too soon");
        }
        z->bits |= (uint64_t)c << z->nbits;
        z->nbits += 8;
    }
    return true;
}

static uint32_t take(Inflater *z, int n) {
    uint32_t v = (uint32_t)(z->bits & (((uint64_t)1 << n) - 1));
    z->bits >>= n;
    z->nbits -= n;
    return v;
}

static bool get_bits(Inflater *z, int n, uint32_t *v) {
    if (!need(z, n)) {
        return false;
    }
    *v = take(z, n);
    return true;
}

/* Drop the bits up to the next byte boundary. */
static void align(Inflater *z) {
    take(z, z->nbits & 7);
}

/*
 * Build `h` from the code lengths of `n` symbols. Returns 0 for a complete
 * code (or one with no codes at all), more than 0 for an incomplete one,
 * less than 0 for an over-subscribed one (unusable).
 */
static int build(Huff *h, const uint8_t *lengths, int n) {
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) {
        h->count[lengths[i]]++;
    }
    memset(h->fast, 0, sizeof h->fast);
    if (h->count[0] == n) {
        return 0;
    }
    int left = 1;
    for (int len = 1; len < 16; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) {
            return left;
        }
    }
    uint16_t offs[16];
    offs[1] = 0;
    for (int len = 1; len < 15; len++) {
        offs[len + 1] = (uint16_t)(offs[len] + h->count[len]);
    }
    for (int i = 0; i < n; i++) {
        if (lengths[i] != 0) {
            h->symbol[offs[lengths[i]]++] = (uint16_t)i;
        }
    }
    /* Codes are assigned in this order, each length's after the shorter
     * ones'; they are sent from their highest bit, so the table is indexed
     * by the code reversed. */
    unsigned code = 0;
    int index = 0;
    for (int len = 1; len <= FAST_BITS; len++) {
        for (int k = 0; k < h->count[len]; k++) {
            unsigned rev = 0;
            for (int b = 0; b < len; b++) {
                rev |= ((code >> b) & 1u) << (len - 1 - b);
            }
            for (unsigned j = rev; j < (1u << FAST_BITS); j += 1u << len) {
                h->fast[j] = (uint16_t)(len << 10 | h->symbol[index]);
            }
            code++;
            index++;
        }
        code <<= 1;
    }
    return left;
}

/* The next symbol of code `h`, or -1. */
static int decode(Inflater *z, const Huff *h) {
    while (z->nbits < FAST_BITS) {
        int c = next_byte(z);
        if (c < 0) {
            break; /* near the end: what is there may still be enough */
        }
        z->bits |= (uint64_t)c << z->nbits;
        z->nbits += 8;
    }
    unsigned entry = h->fast[z->bits & ((1u << FAST_BITS) - 1)];
    if (entry != 0 && (int)(entry >> 10) <= z->nbits) {
        take(z, (int)(entry >> 10));
        return (int)(entry & 1023);
    }
    /* A longer code (or the input is short): one bit at a time. */
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        uint32_t bit;
        if (!get_bits(z, 1, &bit)) {
            return -1;
        }
        code |= (int)bit;
        int count = h->count[len];
        if (code - count < first) {
            return h->symbol[index + (code - first)];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    fail(z, PLUM_Z_BAD, "a Huffman code that isn't in the block's table");
    return -1;
}

/* Hand what is waiting to the writer; with `keep`, then keep the last
 * 32 KiB at the start of the buffer for matches to reach back into. */
static bool flush_out(Inflater *z, bool keep) {
    size_t len = z->out_pos - z->out_flushed;
    if (len > 0) {
        const unsigned char *p = z->out + z->out_flushed;
        z->check = z->format == PLUM_Z_ZLIB ? plum_adler32(z->check, p, len)
                                            : plum_crc32(z->check, p, len);
        if (!z->s->write(z->s->write_ctx, p, len)) {
            return fail(z, PLUM_Z_IO, "the output couldn't be written");
        }
    }
    if (keep && z->out_pos > WSIZE) {
        memmove(z->out, z->out + z->out_pos - WSIZE, WSIZE);
        z->out_pos = WSIZE;
    }
    z->out_flushed = z->out_pos;
    return true;
}

static bool put(Inflater *z, unsigned char c) {
    if (z->out_pos == OUT_SIZE && !flush_out(z, true)) {
        return false;
    }
    if (z->s->limit != 0 && z->s->out_total >= z->s->limit) {
        char why[96];
        snprintf(why, sizeof why, "the output is over the limit of %llu bytes",
                 (unsigned long long)z->s->limit);
        return fail(z, PLUM_Z_LIMIT, why);
    }
    z->out[z->out_pos++] = c;
    z->s->out_total++;
    z->member_out++;
    return true;
}

static bool stored_block(Inflater *z) {
    align(z);
    uint32_t len, nlen;
    if (!get_bits(z, 16, &len) || !get_bits(z, 16, &nlen)) {
        return false;
    }
    if (len != (~nlen & 0xffffu)) {
        return fail(z, PLUM_Z_BAD, "a stored block's length doesn't match its complement");
    }
    while (len-- > 0) {
        uint32_t byte;
        if (!get_bits(z, 8, &byte) || !put(z, (unsigned char)byte)) {
            return false;
        }
    }
    return true;
}

/* The symbols of a block, up to its end code. */
static bool codes(Inflater *z) {
    for (;;) {
        int sym = decode(z, &z->lit);
        if (sym < 0) {
            return false;
        }
        if (sym < 256) {
            if (!put(z, (unsigned char)sym)) {
                return false;
            }
            continue;
        }
        if (sym == 256) {
            return true;
        }
        sym -= 257;
        if (sym >= 29) {
            return fail(z, PLUM_Z_BAD, "an invalid length code (286 or 287)");
        }
        uint32_t extra;
        if (!get_bits(z, len_extra[sym], &extra)) {
            return false;
        }
        unsigned len = len_base[sym] + extra;
        int d = decode(z, &z->dist);
        if (d < 0) {
            return false;
        }
        if (d >= 30) {
            return fail(z, PLUM_Z_BAD, "an invalid distance code (30 or 31)");
        }
        if (!get_bits(z, dist_extra[d], &extra)) {
            return false;
        }
        size_t dist = dist_base[d] + extra;
        if (dist > z->member_out) {
            return fail(z, PLUM_Z_BAD, "a match reaches back before the start of the data");
        }
        while (len-- > 0) {
            /* out_pos is at least dist: everything is kept until 32 KiB
             * are written, and 32 KiB after every flush */
            if (!put(z, z->out[z->out_pos - dist])) {
                return false;
            }
        }
    }
}

static bool fixed_block(Inflater *z) {
    /* All 32 distance codes, so 30 and 31 decode (and are refused). */
    uint8_t lit[288], dist[32];
    fixed_lengths(lit, dist);
    dist[30] = dist[31] = 5;
    build(&z->lit, lit, 288);
    build(&z->dist, dist, 32);
    return codes(z);
}

static bool dynamic_block(Inflater *z) {
    uint32_t hlit, hdist, hclen;
    if (!get_bits(z, 5, &hlit) || !get_bits(z, 5, &hdist) || !get_bits(z, 4, &hclen)) {
        return false;
    }
    hlit += 257;
    hdist += 1;
    hclen += 4;
    if (hlit > LITLEN_CODES || hdist > DIST_CODES) {
        return fail(z, PLUM_Z_BAD, "a dynamic block with too many length or distance codes");
    }
    uint8_t lengths[LITLEN_CODES + DIST_CODES];
    memset(lengths, 0, CL_CODES);
    for (uint32_t i = 0; i < hclen; i++) {
        uint32_t v;
        if (!get_bits(z, 3, &v)) {
            return false;
        }
        lengths[cl_order[i]] = (uint8_t)v;
    }
    Huff cl;
    if (build(&cl, lengths, CL_CODES) != 0) {
        return fail(z, PLUM_Z_BAD,
                    "a dynamic block's code length code is incomplete or "
                    "over-subscribed");
    }
    uint32_t total = hlit + hdist;
    for (uint32_t i = 0; i < total;) {
        int sym = decode(z, &cl);
        if (sym < 0) {
            return false;
        }
        if (sym < 16) {
            lengths[i++] = (uint8_t)sym;
            continue;
        }
        uint8_t value = 0;
        uint32_t repeat;
        if (sym == 16) {
            if (i == 0) {
                return fail(z, PLUM_Z_BAD, "a code length repeat with no length before it");
            }
            value = lengths[i - 1];
            if (!get_bits(z, 2, &repeat)) {
                return false;
            }
            repeat += 3;
        } else if (sym == 17) {
            if (!get_bits(z, 3, &repeat)) {
                return false;
            }
            repeat += 3;
        } else {
            if (!get_bits(z, 7, &repeat)) {
                return false;
            }
            repeat += 11;
        }
        if (i + repeat > total) {
            return fail(z, PLUM_Z_BAD, "code lengths repeat past the end of the table");
        }
        while (repeat-- > 0) {
            lengths[i++] = value;
        }
    }
    if (lengths[256] == 0) {
        return fail(z, PLUM_Z_BAD, "a dynamic block with no end-of-block code");
    }
    /* An incomplete code is allowed only as a single code of one bit. */
    int err = build(&z->lit, lengths, (int)hlit);
    if (err < 0 || (err > 0 && (hlit - z->lit.count[0] != 1 || z->lit.count[1] != 1))) {
        return fail(z, PLUM_Z_BAD,
                    "a dynamic block's literal/length code is incomplete or "
                    "over-subscribed");
    }
    err = build(&z->dist, lengths + hlit, (int)hdist);
    if (err < 0 || (err > 0 && (hdist - z->dist.count[0] != 1 || z->dist.count[1] != 1))) {
        return fail(z, PLUM_Z_BAD,
                    "a dynamic block's distance code is incomplete or "
                    "over-subscribed");
    }
    return codes(z);
}

static bool blocks(Inflater *z) {
    z->member_out = 0;
    uint32_t last;
    do {
        uint32_t type;
        if (!get_bits(z, 1, &last) || !get_bits(z, 2, &type)) {
            return false;
        }
        bool ok = type == 0   ? stored_block(z)
                  : type == 1 ? fixed_block(z)
                  : type == 2 ? dynamic_block(z)
                              : fail(z, PLUM_Z_BAD, "a block of the reserved type 3");
        if (!ok) {
            return false;
        }
    } while (!last);
    align(z);
    return flush_out(z, true);
}

static bool read_u32(Inflater *z, bool big_endian, uint32_t *v) {
    uint32_t b[4];
    for (int i = 0; i < 4; i++) {
        if (!get_bits(z, 8, &b[i])) {
            return false;
        }
    }
    *v = big_endian ? b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]
                    : b[3] << 24 | b[2] << 16 | b[1] << 8 | b[0];
    return true;
}

static bool zlib_member(Inflater *z) {
    uint32_t cmf, flg;
    if (!get_bits(z, 8, &cmf) || !get_bits(z, 8, &flg)) {
        return false;
    }
    if ((cmf << 8 | flg) % 31 != 0) {
        return fail(z, PLUM_Z_BAD, "this isn't zlib data: its header check fails");
    }
    if ((cmf & 15) != 8) {
        return fail(z, PLUM_Z_BAD, "the zlib data uses a compression method other than deflate");
    }
    if ((cmf >> 4) > 7) {
        return fail(z, PLUM_Z_BAD, "the zlib data asks for a window over 32 KiB");
    }
    if (flg & 0x20) {
        return fail(z, PLUM_Z_BAD,
                    "the zlib data needs a preset dictionary, which isn't supported");
    }
    z->check = 1;
    if (!blocks(z)) {
        return false;
    }
    uint32_t adler;
    if (!read_u32(z, true, &adler)) {
        return false;
    }
    if (adler != z->check) {
        return fail(z, PLUM_Z_BAD, "the Adler-32 checksum doesn't match: the data is damaged");
    }
    return true;
}

/* A header byte, added to the header's CRC. */
static bool header_byte(Inflater *z, uint32_t *v, uint32_t *crc) {
    if (!get_bits(z, 8, v)) {
        return false;
    }
    unsigned char c = (unsigned char)*v;
    *crc = plum_crc32(*crc, &c, 1);
    return true;
}

/* A zero-ended name or comment, skipped. */
static bool skip_text(Inflater *z, uint32_t *crc) {
    uint32_t c;
    do {
        if (!header_byte(z, &c, crc)) {
            return false;
        }
    } while (c != 0);
    return true;
}

/* A gzip member after its first byte (0x1f). */
static bool gzip_member(Inflater *z) {
    uint32_t crc = 0, v, flags;
    unsigned char first = 0x1f;
    crc = plum_crc32(crc, &first, 1);
    if (!header_byte(z, &v, &crc)) {
        return false;
    }
    if (v != 0x8b) {
        return fail(z, PLUM_Z_BAD, "this isn't gzip data: it doesn't start with 1f 8b");
    }
    if (!header_byte(z, &v, &crc)) {
        return false;
    }
    if (v != 8) {
        return fail(z, PLUM_Z_BAD, "the gzip data uses a compression method other than deflate");
    }
    if (!header_byte(z, &flags, &crc)) {
        return false;
    }
    if (flags & 0xe0) {
        return fail(z, PLUM_Z_BAD, "the gzip header sets reserved flags");
    }
    for (int i = 0; i < 6; i++) { /* time, extra flags, system */
        if (!header_byte(z, &v, &crc)) {
            return false;
        }
    }
    if (flags & 4) { /* FEXTRA */
        uint32_t lo, hi;
        if (!header_byte(z, &lo, &crc) || !header_byte(z, &hi, &crc)) {
            return false;
        }
        for (uint32_t n = lo | hi << 8; n > 0; n--) {
            if (!header_byte(z, &v, &crc)) {
                return false;
            }
        }
    }
    if ((flags & 8) && !skip_text(z, &crc)) { /* FNAME */
        return false;
    }
    if ((flags & 16) && !skip_text(z, &crc)) { /* FCOMMENT */
        return false;
    }
    if (flags & 2) { /* FHCRC: the low 16 bits of the header's CRC-32 */
        uint32_t lo, hi;
        if (!get_bits(z, 8, &lo) || !get_bits(z, 8, &hi)) {
            return false;
        }
        if ((lo | hi << 8) != (crc & 0xffff)) {
            return fail(z, PLUM_Z_BAD, "the gzip header's checksum doesn't match");
        }
    }
    z->check = 0;
    uint64_t before = z->s->out_total;
    if (!blocks(z)) {
        return false;
    }
    uint32_t want, size;
    if (!read_u32(z, false, &want) || !read_u32(z, false, &size)) {
        return false;
    }
    if (want != z->check) {
        return fail(z, PLUM_Z_BAD, "the CRC-32 checksum doesn't match: the data is damaged");
    }
    if (size != (uint32_t)(z->s->out_total - before)) {
        return fail(z, PLUM_Z_BAD, "the gzip trailer's length doesn't match the data");
    }
    return true;
}

/* The next input byte, if there is one, without the bit buffer's rules:
 * only at a byte boundary. -1 at the end. */
static int peek_byte(Inflater *z) {
    if (z->nbits >= 8) {
        return (int)(z->bits & 0xff);
    }
    int c = next_byte(z);
    if (c < 0) {
        return -1;
    }
    z->bits |= (uint64_t)c << z->nbits;
    z->nbits += 8;
    return c;
}

PlumZStatus plum_z_inflate(PlumZStream *s, PlumZFormat format, bool trailing) {
    Inflater *z = plum_alloc(sizeof *z);
    z->s = s;
    z->status = PLUM_Z_OK;
    z->in_pos = z->in_len = 0;
    z->in_end = false;
    z->bits = 0;
    z->nbits = 0;
    z->out = plum_alloc(OUT_SIZE);
    z->out_pos = z->out_flushed = 0;
    z->format = format;
    z->check = 0;
    s->in_total = s->out_total = 0;
    s->message[0] = '\0';
    bool ok;
    if (format == PLUM_Z_RAW) {
        ok = blocks(z);
    } else if (format == PLUM_Z_ZLIB) {
        ok = zlib_member(z);
    } else {
        int c = peek_byte(z);
        if (c == 0x1f) {
            take(z, 8);
            ok = gzip_member(z);
        } else {
            ok = fail(z, PLUM_Z_BAD,
                      c < 0 ? "the data ends too soon"
                            : "this isn't gzip data: it doesn't start with 1f 8b");
        }
        /* More members may follow, each a gzip stream of its own. */
        while (ok && peek_byte(z) == 0x1f) {
            take(z, 8);
            ok = gzip_member(z);
        }
    }
    if (ok && !trailing && peek_byte(z) >= 0) {
        fail(z, PLUM_Z_BAD,
             format == PLUM_Z_GZIP ? "there is data after the end of the gzip data"
                                   : "there is data after the end of the stream");
    }
    /* What is left in the bit buffer was read but not used. */
    s->in_total -= (uint64_t)(z->nbits / 8);
    PlumZStatus status = z->status;
    plum_free(z->out);
    plum_free(z);
    return status;
}

/* ------------------------------------------------------------------ */
/* Deflate                                                             */
/* ------------------------------------------------------------------ */

#define HASH_BITS     15
#define HASH_SIZE     (1u << HASH_BITS)
#define WMASK         (WSIZE - 1)
#define MIN_LOOKAHEAD (MAX_MATCH + MIN_MATCH + 1)
#define MAX_DIST      (WSIZE - MIN_LOOKAHEAD) /* matches stay this close, so the window can slide */
#define TOO_FAR       4096  /* a 3-byte match farther than this costs more than it saves */
#define SYMBOLS       16384 /* symbols in a block, at most */
#define NIL           (-1)

/* How hard each level looks: zlib's table (good, lazy, nice, chain). */
typedef struct Level {
    uint16_t good, lazy, nice, chain;
} Level;

static const Level levels[10] = {
    {0, 0, 0, 0},         {4, 4, 8, 4},         {4, 5, 16, 8},     {4, 6, 32, 32},
    {4, 4, 16, 16},       {8, 16, 32, 32},      {8, 16, 128, 128}, {8, 32, 128, 256},
    {32, 128, 258, 1024}, {32, 258, 258, 4096},
};

typedef struct Deflater {
    PlumZStream *s;
    PlumZStatus status;
    PlumZFormat format;
    int level;
    Level params;
    unsigned char *win; /* 2 * WSIZE bytes; [strstart, strstart + lookahead) not yet coded */
    int32_t *head;      /* the latest position of each hash, or NIL */
    int32_t *prev;      /* the position before, of the same hash */
    size_t strstart, lookahead;
    size_t block_start; /* where the block being collected starts */
    size_t emitted;     /* the end of what its symbols cover */
    ptrdiff_t match_start;
    bool in_end;
    uint32_t check;
    /* the block's symbols: a literal (dist 0) or a length and a distance */
    uint16_t *sym_len;
    uint16_t *sym_dist;
    size_t nsym;
    /* output */
    uint64_t bitbuf;
    int bitcount;
    unsigned char out[16384];
    size_t out_len;
} Deflater;

static bool dfail(Deflater *d, PlumZStatus status, const char *message) {
    if (d->status == PLUM_Z_OK) {
        d->status = status;
        snprintf(d->s->message, sizeof d->s->message, "%s", message);
    }
    return false;
}

static void out_flush(Deflater *d) {
    if (d->out_len > 0 && d->status == PLUM_Z_OK) {
        if (!d->s->write(d->s->write_ctx, d->out, d->out_len)) {
            dfail(d, PLUM_Z_IO, "the output couldn't be written");
        }
        d->s->out_total += d->out_len;
    }
    d->out_len = 0;
}

static void out_byte(Deflater *d, unsigned char c) {
    if (d->out_len == sizeof d->out) {
        out_flush(d);
    }
    d->out[d->out_len++] = c;
}

/* `n` (at most 32) bits of `value`, lowest first. */
static void put_bits(Deflater *d, uint32_t value, int n) {
    d->bitbuf |= (uint64_t)value << d->bitcount;
    d->bitcount += n;
    while (d->bitcount >= 8) {
        out_byte(d, (unsigned char)d->bitbuf);
        d->bitbuf >>= 8;
        d->bitcount -= 8;
    }
}

/* Pad with zero bits to a byte boundary. */
static void put_align(Deflater *d) {
    if (d->bitcount > 0) {
        put_bits(d, 0, 8 - d->bitcount);
    }
}

/* Read more input into the window, sliding it down by WSIZE when the next
 * position nears its end. */
static void fill_window(Deflater *d);

static int len_code(unsigned len) {
    int c = 28;
    while (len_base[c] > len) {
        c--;
    }
    return c;
}

static int dist_code(unsigned dist) {
    int lo = 0, hi = 29;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (dist_base[mid] <= dist) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    return lo;
}

/*
 * Huffman code lengths for `n` symbols with frequencies `freq`, none
 * longer than `max_bits`: a Huffman tree, built again from halved
 * frequencies while it is too deep (which ends: with all frequencies 1 the
 * tree is balanced, 9 deep for 286 symbols).
 */
static void huff_lengths(const uint32_t *freq_in, int n, int max_bits, uint8_t *len) {
    uint32_t freq[LITLEN_CODES];
    memcpy(freq, freq_in, (size_t)n * sizeof freq[0]);
    memset(len, 0, (size_t)n);
    for (;;) {
        /* the used symbols, by frequency */
        int leaves[LITLEN_CODES];
        int count = 0;
        for (int i = 0; i < n; i++) {
            if (freq[i] != 0) {
                int j = count++;
                while (j > 0 && freq[leaves[j - 1]] > freq[i]) {
                    leaves[j] = leaves[j - 1];
                    j--;
                }
                leaves[j] = i;
            }
        }
        if (count == 0) {
            return;
        }
        if (count == 1) {
            len[leaves[0]] = 1;
            return;
        }
        /* Two queues: the leaves in order, and the inner nodes as they are
         * made (their weights only grow). Nodes 0..count-1 are the leaves. */
        uint64_t weight[2 * LITLEN_CODES];
        int parent[2 * LITLEN_CODES];
        for (int i = 0; i < count; i++) {
            weight[i] = freq[leaves[i]];
        }
        int next_leaf = 0, next_inner = count, made = count;
        for (int k = 0; k < count - 1; k++) {
            int pick[2];
            for (int p = 0; p < 2; p++) {
                if (next_leaf < count &&
                    (next_inner >= made || weight[next_leaf] <= weight[next_inner])) {
                    pick[p] = next_leaf++;
                } else {
                    pick[p] = next_inner++;
                }
            }
            weight[made] = weight[pick[0]] + weight[pick[1]];
            parent[pick[0]] = parent[pick[1]] = made;
            made++;
        }
        int depth[2 * LITLEN_CODES];
        depth[made - 1] = 0;
        for (int i = made - 2; i >= 0; i--) {
            depth[i] = depth[parent[i]] + 1;
        }
        int deepest = 0;
        for (int i = 0; i < count; i++) {
            deepest = depth[i] > deepest ? depth[i] : deepest;
        }
        if (deepest <= max_bits) {
            for (int i = 0; i < count; i++) {
                len[leaves[i]] = (uint8_t)depth[i];
            }
            return;
        }
        for (int i = 0; i < n; i++) {
            freq[i] = freq[i] == 0 ? 0 : (freq[i] + 1) / 2;
        }
    }
}

/* At least two codes, so every decoder takes the code as complete. */
static void two_codes(uint8_t *len, int n) {
    int used = 0, which = 0;
    for (int i = 0; i < n; i++) {
        if (len[i] != 0) {
            used++;
            which = i;
        }
    }
    if (used == 0) {
        len[0] = len[1] = 1;
    } else if (used == 1) {
        len[which] = 1;
        len[which == 0 ? 1 : 0] = 1;
    }
}

/* The canonical codes of `len`, bit-reversed for sending lowest bit first. */
static void huff_codes(const uint8_t *len, int n, uint16_t *code) {
    uint16_t count[16] = {0}, next[16];
    for (int i = 0; i < n; i++) {
        count[len[i]]++;
    }
    count[0] = 0;
    unsigned c = 0;
    for (int bits = 1; bits < 16; bits++) {
        c = (c + count[bits - 1]) << 1;
        next[bits] = (uint16_t)c;
    }
    for (int i = 0; i < n; i++) {
        if (len[i] != 0) {
            unsigned v = next[len[i]]++, rev = 0;
            for (int b = 0; b < len[i]; b++) {
                rev |= ((v >> b) & 1u) << (len[i] - 1 - b);
            }
            code[i] = (uint16_t)rev;
        } else {
            code[i] = 0;
        }
    }
}

static void put_symbols(Deflater *d, const uint8_t *lit_len, const uint8_t *dist_len) {
    uint16_t lit_code[288], dcode[30];
    huff_codes(lit_len, 288, lit_code);
    huff_codes(dist_len, 30, dcode);
    for (size_t i = 0; i < d->nsym; i++) {
        unsigned dist = d->sym_dist[i], v = d->sym_len[i];
        if (dist == 0) {
            put_bits(d, lit_code[v], lit_len[v]);
            continue;
        }
        int lc = len_code(v);
        put_bits(d, lit_code[257 + lc], lit_len[257 + lc]);
        put_bits(d, v - len_base[lc], len_extra[lc]);
        int dc = dist_code(dist);
        put_bits(d, dcode[dc], dist_len[dc]);
        put_bits(d, dist - dist_base[dc], dist_extra[dc]);
    }
    put_bits(d, lit_code[256], lit_len[256]);
}

/* Write the block collected so far, as whichever kind is smallest. */
static void flush_block(Deflater *d, bool last) {
    size_t raw = d->emitted - d->block_start;
    if (raw == 0 && !last) {
        return;
    }
    uint32_t lit_freq[LITLEN_CODES] = {0}, dist_freq[DIST_CODES] = {0};
    uint64_t extra = 0;
    for (size_t i = 0; i < d->nsym; i++) {
        unsigned dist = d->sym_dist[i], v = d->sym_len[i];
        if (dist == 0) {
            lit_freq[v]++;
        } else {
            int lc = len_code(v), dc = dist_code(dist);
            lit_freq[257 + lc]++;
            dist_freq[dc]++;
            extra += len_extra[lc] + dist_extra[dc];
        }
    }
    lit_freq[256] = 1;

    /* dynamic: the code lengths, and those run-length coded */
    uint8_t lit_len[288] = {0}, dist_len[30] = {0};
    huff_lengths(lit_freq, LITLEN_CODES, 15, lit_len);
    huff_lengths(dist_freq, DIST_CODES, 15, dist_len);
    two_codes(lit_len, LITLEN_CODES);
    two_codes(dist_len, DIST_CODES);
    int hlit = LITLEN_CODES, hdist = DIST_CODES;
    while (hlit > 257 && lit_len[hlit - 1] == 0) {
        hlit--;
    }
    while (hdist > 1 && dist_len[hdist - 1] == 0) {
        hdist--;
    }
    uint8_t all[LITLEN_CODES + DIST_CODES];
    memcpy(all, lit_len, (size_t)hlit);
    memcpy(all + hlit, dist_len, (size_t)hdist);
    int total = hlit + hdist;
    uint8_t cl_sym[LITLEN_CODES + DIST_CODES], cl_extra[LITLEN_CODES + DIST_CODES];
    int ncl = 0;
    for (int i = 0; i < total;) {
        uint8_t l = all[i];
        int run = 1;
        while (i + run < total && all[i + run] == l) {
            run++;
        }
        i += run;
        if (l == 0) {
            while (run >= 11) {
                int r = run < 138 ? run : 138;
                cl_sym[ncl] = 18;
                cl_extra[ncl++] = (uint8_t)(r - 11);
                run -= r;
            }
            if (run >= 3) {
                cl_sym[ncl] = 17;
                cl_extra[ncl++] = (uint8_t)(run - 3);
                run = 0;
            }
        } else {
            cl_sym[ncl] = l;
            cl_extra[ncl++] = 0;
            run--;
            while (run >= 3) {
                int r = run < 6 ? run : 6;
                cl_sym[ncl] = 16;
                cl_extra[ncl++] = (uint8_t)(r - 3);
                run -= r;
            }
        }
        while (run-- > 0) {
            cl_sym[ncl] = l;
            cl_extra[ncl++] = 0;
        }
    }
    uint32_t cl_freq[CL_CODES] = {0};
    for (int i = 0; i < ncl; i++) {
        cl_freq[cl_sym[i]]++;
    }
    uint8_t cl_len[CL_CODES];
    huff_lengths(cl_freq, CL_CODES, 7, cl_len);
    two_codes(cl_len, CL_CODES);
    int hclen = CL_CODES;
    while (hclen > 4 && cl_len[cl_order[hclen - 1]] == 0) {
        hclen--;
    }
    uint64_t dyn = 3 + 14 + 3 * (uint64_t)hclen + extra;
    for (int i = 0; i < ncl; i++) {
        dyn += cl_len[cl_sym[i]] + (cl_sym[i] == 16   ? 2
                                    : cl_sym[i] == 17 ? 3
                                    : cl_sym[i] == 18 ? 7
                                                      : 0);
    }
    uint8_t fixed_lit[288], fixed_dist[30];
    fixed_lengths(fixed_lit, fixed_dist);
    uint64_t fixed = 3 + extra;
    for (int i = 0; i < LITLEN_CODES; i++) {
        dyn += (uint64_t)lit_freq[i] * lit_len[i];
        fixed += (uint64_t)lit_freq[i] * fixed_lit[i];
    }
    for (int i = 0; i < DIST_CODES; i++) {
        dyn += (uint64_t)dist_freq[i] * dist_len[i];
        fixed += (uint64_t)dist_freq[i] * 5;
    }
    size_t chunks = raw == 0 ? 1 : (raw + 65534) / 65535;
    uint64_t stored = (uint64_t)chunks * (3 + 7 + 32) + 8 * (uint64_t)raw;

    if (d->level == 0 || (stored <= fixed && stored <= dyn)) {
        const unsigned char *p = d->win + d->block_start;
        size_t left = raw;
        do {
            size_t n = left < 65535 ? left : 65535;
            left -= n;
            put_bits(d, (last && left == 0) ? 1u : 0u, 3);
            put_align(d);
            put_bits(d, (uint32_t)n, 16);
            put_bits(d, (uint32_t)(~n & 0xffff), 16);
            for (size_t i = 0; i < n; i++) {
                out_byte(d, p[i]);
            }
            p += n;
        } while (left > 0);
    } else if (fixed <= dyn) {
        put_bits(d, last ? 1u : 0u, 1);
        put_bits(d, 1, 2);
        put_symbols(d, fixed_lit, fixed_dist);
    } else {
        put_bits(d, last ? 1u : 0u, 1);
        put_bits(d, 2, 2);
        put_bits(d, (uint32_t)(hlit - 257), 5);
        put_bits(d, (uint32_t)(hdist - 1), 5);
        put_bits(d, (uint32_t)(hclen - 4), 4);
        for (int i = 0; i < hclen; i++) {
            put_bits(d, cl_len[cl_order[i]], 3);
        }
        uint16_t cl_code[CL_CODES];
        huff_codes(cl_len, CL_CODES, cl_code);
        for (int i = 0; i < ncl; i++) {
            put_bits(d, cl_code[cl_sym[i]], cl_len[cl_sym[i]]);
            int bits = cl_sym[i] == 16 ? 2 : cl_sym[i] == 17 ? 3 : cl_sym[i] == 18 ? 7 : 0;
            put_bits(d, cl_extra[i], bits);
        }
        put_symbols(d, lit_len, dist_len);
    }
    d->nsym = 0;
    d->block_start = d->emitted;
}

static void fill_window(Deflater *d) {
    while (d->lookahead < MIN_LOOKAHEAD && !d->in_end && d->status == PLUM_Z_OK) {
        if (d->strstart >= WSIZE + MAX_DIST) {
            /* End the block here (so a stored block can still see its
             * bytes), then slide everything down by WSIZE. */
            flush_block(d, false);
            memmove(d->win, d->win + WSIZE, d->strstart + d->lookahead - WSIZE);
            d->strstart -= WSIZE;
            d->block_start -= WSIZE;
            d->emitted -= WSIZE;
            d->match_start -= (ptrdiff_t)WSIZE;
            for (size_t i = 0; i < HASH_SIZE; i++) {
                d->head[i] = d->head[i] >= (int32_t)WSIZE ? d->head[i] - (int32_t)WSIZE : NIL;
            }
            for (size_t i = 0; i < WSIZE; i++) {
                d->prev[i] = d->prev[i] >= (int32_t)WSIZE ? d->prev[i] - (int32_t)WSIZE : NIL;
            }
        }
        size_t end = d->strstart + d->lookahead;
        ptrdiff_t got = d->s->read(d->s->read_ctx, d->win + end, 2 * WSIZE - end);
        if (got < 0 || (size_t)got > 2 * WSIZE - end) {
            dfail(d, PLUM_Z_IO, "the input couldn't be read");
            return;
        }
        if (got == 0) {
            d->in_end = true;
            return;
        }
        d->check = d->format == PLUM_Z_ZLIB ? plum_adler32(d->check, d->win + end, (size_t)got)
                                            : plum_crc32(d->check, d->win + end, (size_t)got);
        d->s->in_total += (uint64_t)got;
        d->lookahead += (size_t)got;
    }
}

/* Add the 3 bytes at `pos` to the hash chains; the position before them. */
static int32_t insert(Deflater *d, size_t pos) {
    const unsigned char *p = d->win + pos;
    unsigned h = ((unsigned)p[0] << 10 ^ (unsigned)p[1] << 5 ^ p[2]) & (HASH_SIZE - 1);
    int32_t before = d->head[h];
    d->prev[pos & WMASK] = before;
    d->head[h] = (int32_t)pos;
    return before;
}

/* The longest match for strstart along the chain from `cur`, if longer
 * than `best`; returns its length (or `best`), its place in match_start. */
static size_t longest_match(Deflater *d, int32_t cur, size_t best) {
    unsigned chain = d->params.chain;
    if (best >= d->params.good) {
        chain >>= 2;
    }
    size_t max = d->lookahead < MAX_MATCH ? d->lookahead : MAX_MATCH;
    size_t nice = d->params.nice < max ? d->params.nice : max;
    const unsigned char *scan = d->win + d->strstart;
    size_t limit = d->strstart > MAX_DIST ? d->strstart - MAX_DIST : 0;
    while (cur != NIL && (size_t)cur >= limit && (size_t)cur < d->strstart && chain-- > 0 &&
           best < max) {
        const unsigned char *m = d->win + cur;
        if (m[best] == scan[best] && m[0] == scan[0] && m[1] == scan[1]) {
            size_t len = 2;
            while (len < max && m[len] == scan[len]) {
                len++;
            }
            if (len > best) {
                best = len;
                d->match_start = cur;
                if (len >= nice) {
                    break;
                }
            }
        }
        int32_t next = d->prev[(size_t)cur & WMASK];
        if (next >= cur) {
            break;
        }
        cur = next;
    }
    return best;
}

static void tally(Deflater *d, unsigned len_or_lit, unsigned dist, size_t covers) {
    d->sym_len[d->nsym] = (uint16_t)len_or_lit;
    d->sym_dist[d->nsym] = (uint16_t)dist;
    d->nsym++;
    d->emitted += covers;
    if (d->nsym == SYMBOLS) {
        flush_block(d, false);
    }
}

/* Insert the positions after a match's first two (already in). */
static void insert_run(Deflater *d, size_t from, size_t to, size_t end) {
    for (size_t pos = from; pos < to; pos++) {
        if (pos + MIN_MATCH <= end) {
            insert(d, pos);
        }
    }
}

static void deflate_stored(Deflater *d) {
    for (;;) {
        fill_window(d);
        if (d->lookahead == 0 || d->status != PLUM_Z_OK) {
            break;
        }
        d->strstart += d->lookahead;
        d->emitted = d->strstart;
        d->lookahead = 0;
    }
}

static void deflate_greedy(Deflater *d) {
    for (;;) {
        fill_window(d);
        if (d->lookahead == 0 || d->status != PLUM_Z_OK) {
            break;
        }
        size_t end = d->strstart + d->lookahead;
        int32_t head = d->lookahead >= MIN_MATCH ? insert(d, d->strstart) : NIL;
        size_t len = 0;
        if (head != NIL && d->strstart - (size_t)head <= MAX_DIST) {
            len = longest_match(d, head, MIN_MATCH - 1);
        }
        if (len >= MIN_MATCH &&
            !(len == MIN_MATCH && d->strstart - (size_t)d->match_start > TOO_FAR)) {
            size_t at = d->strstart;
            tally(d, (unsigned)len, (unsigned)(at - (size_t)d->match_start), len);
            insert_run(d, at + 1, at + len, end);
            d->strstart += len;
            d->lookahead -= len;
        } else {
            tally(d, d->win[d->strstart], 0, 1);
            d->strstart++;
            d->lookahead--;
        }
    }
}

static void deflate_lazy(Deflater *d) {
    size_t len = MIN_MATCH - 1, prev_len;
    ptrdiff_t prev_start = 0;
    bool pending = false; /* the byte before strstart waits to be coded */
    for (;;) {
        fill_window(d);
        if (d->lookahead == 0 || d->status != PLUM_Z_OK) {
            break;
        }
        size_t end = d->strstart + d->lookahead;
        int32_t head = d->lookahead >= MIN_MATCH ? insert(d, d->strstart) : NIL;
        prev_len = len;
        prev_start = d->match_start;
        len = MIN_MATCH - 1;
        if (head != NIL && prev_len < d->params.lazy && d->strstart - (size_t)head <= MAX_DIST) {
            len = longest_match(d, head, prev_len);
            if (len == prev_len) {
                len = MIN_MATCH - 1; /* nothing longer here */
                d->match_start = prev_start;
            } else if (len == MIN_MATCH && d->strstart - (size_t)d->match_start > TOO_FAR) {
                len = MIN_MATCH - 1;
            }
        }
        if (prev_len >= MIN_MATCH && len <= prev_len) {
            /* The match at strstart - 1 is at least as long: take it. */
            size_t at = d->strstart - 1;
            tally(d, (unsigned)prev_len, (unsigned)((ptrdiff_t)at - prev_start), prev_len);
            insert_run(d, at + 2, at + prev_len, end);
            d->lookahead -= prev_len - 1;
            d->strstart = at + prev_len;
            pending = false;
            len = MIN_MATCH - 1;
        } else if (pending) {
            tally(d, d->win[d->strstart - 1], 0, 1);
            d->strstart++;
            d->lookahead--;
        } else {
            pending = true;
            d->strstart++;
            d->lookahead--;
        }
    }
    if (pending && d->status == PLUM_Z_OK) {
        tally(d, d->win[d->strstart - 1], 0, 1);
    }
}

static void put_u32(Deflater *d, uint32_t v, bool big_endian) {
    for (int i = 0; i < 4; i++) {
        int shift = big_endian ? 24 - 8 * i : 8 * i;
        out_byte(d, (unsigned char)(v >> shift));
    }
}

PlumZStatus plum_z_deflate(PlumZStream *s, PlumZFormat format, int level) {
    if (level < 0) {
        level = 0;
    } else if (level > 9) {
        level = 9;
    }
    Deflater *d = plum_alloc(sizeof *d);
    memset(d, 0, offsetof(Deflater, out));
    d->s = s;
    d->status = PLUM_Z_OK;
    d->format = format;
    d->level = level;
    d->params = levels[level];
    d->win = plum_alloc(2 * WSIZE);
    d->head = plum_alloc(HASH_SIZE * sizeof(int32_t));
    d->prev = plum_alloc(WSIZE * sizeof(int32_t));
    for (size_t i = 0; i < HASH_SIZE; i++) {
        d->head[i] = NIL;
    }
    for (size_t i = 0; i < WSIZE; i++) {
        d->prev[i] = NIL;
    }
    d->sym_len = plum_alloc(SYMBOLS * sizeof(uint16_t));
    d->sym_dist = plum_alloc(SYMBOLS * sizeof(uint16_t));
    d->out_len = 0;
    d->check = format == PLUM_Z_ZLIB ? 1 : 0;
    s->in_total = s->out_total = 0;
    s->message[0] = '\0';

    if (format == PLUM_Z_ZLIB) {
        /* CMF: deflate, 32 KiB window; FLG: the level, and the check bits */
        unsigned flevel = level < 2 ? 0 : level < 6 ? 1 : level == 6 ? 2 : 3;
        unsigned cmf = 0x78, flg = flevel << 6;
        flg += 31 - (cmf << 8 | flg) % 31;
        out_byte(d, (unsigned char)cmf);
        out_byte(d, (unsigned char)flg);
    } else if (format == PLUM_Z_GZIP) {
        /* no name, no time (so the same data gives the same bytes), OS unknown */
        unsigned char xfl = level == 9 ? 2 : level == 1 ? 4 : 0;
        const unsigned char header[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, xfl, 255};
        for (size_t i = 0; i < sizeof header; i++) {
            out_byte(d, header[i]);
        }
    }
    if (level == 0) {
        deflate_stored(d);
    } else if (level <= 3) {
        deflate_greedy(d);
    } else {
        deflate_lazy(d);
    }
    if (d->status == PLUM_Z_OK) {
        flush_block(d, true);
        put_align(d);
        if (format == PLUM_Z_ZLIB) {
            put_u32(d, d->check, true);
        } else if (format == PLUM_Z_GZIP) {
            put_u32(d, d->check, false);
            put_u32(d, (uint32_t)s->in_total, false);
        }
        out_flush(d);
    }
    PlumZStatus status = d->status;
    plum_free(d->win);
    plum_free(d->head);
    plum_free(d->prev);
    plum_free(d->sym_len);
    plum_free(d->sym_dist);
    plum_free(d);
    return status;
}

/* ------------------------------------------------------------------ */
/* In memory                                                           */
/* ------------------------------------------------------------------ */

typedef struct MemIn {
    const unsigned char *p;
    size_t left;
} MemIn;

static ptrdiff_t mem_read(void *ctx, unsigned char *buf, size_t size) {
    MemIn *in = ctx;
    size_t n = in->left < size ? in->left : size;
    if (n > 0) {
        memcpy(buf, in->p, n);
    }
    in->p += n;
    in->left -= n;
    return (ptrdiff_t)n;
}

static bool mem_write(void *ctx, const unsigned char *buf, size_t len) {
    PlumZBuffer *b = ctx;
    if (len > b->cap - b->len) {
        size_t cap = b->cap < 4096 ? 4096 : b->cap;
        while (len > cap - b->len) {
            cap = plum_mul_size(cap, 2);
        }
        b->data = plum_realloc(b->data, cap);
        b->cap = cap;
    }
    memcpy(b->data + b->len, buf, len);
    b->len += len;
    return true;
}

PlumZStatus plum_z_inflate_bytes(PlumZStream *s, PlumZFormat format, const void *in, size_t len,
                                 bool trailing, PlumZBuffer *out) {
    MemIn src = {in, len};
    s->read = mem_read;
    s->read_ctx = &src;
    if (out != NULL) {
        s->write = mem_write;
        s->write_ctx = out;
    }
    return plum_z_inflate(s, format, trailing);
}

PlumZStatus plum_z_deflate_bytes(PlumZStream *s, PlumZFormat format, int level, const void *in,
                                 size_t len, PlumZBuffer *out) {
    MemIn src = {in, len};
    s->read = mem_read;
    s->read_ctx = &src;
    s->write = mem_write;
    s->write_ctx = out;
    return plum_z_deflate(s, format, level);
}
