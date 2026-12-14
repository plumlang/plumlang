/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * DEFLATE (RFC 1951) and its two wrappers, zlib (RFC 1950) and gzip
 * (RFC 1952), written from the RFCs: the codec under the compress and
 * archive modules, and the inflate fuzz target. It knows nothing of the
 * VM, so it can be used on its own.
 *
 * Both directions stream: they pull input through a reader and push
 * output through a writer, holding at most a 64 KiB window, so a file of
 * any size goes through in constant memory. plum_z_*_bytes do the same
 * between buffers in memory.
 *
 * Inflate treats its input as hostile: every read is bounds-checked, every
 * code table is checked before use, and it stops with PLUM_Z_LIMIT before
 * it writes more than `limit` bytes (a decompression bomb).
 */
#ifndef PLUM_STDLIB_DEFLATE_H
#define PLUM_STDLIB_DEFLATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum PlumZFormat {
    PLUM_Z_RAW,  /* bare DEFLATE blocks */
    PLUM_Z_ZLIB, /* a 2-byte header, DEFLATE, the Adler-32 of the data */
    PLUM_Z_GZIP, /* a gzip header, DEFLATE, CRC-32 and length; members may follow */
} PlumZFormat;

typedef enum PlumZStatus {
    PLUM_Z_OK,
    PLUM_Z_BAD,   /* the input isn't valid data of its format */
    PLUM_Z_LIMIT, /* the output would pass the limit */
    PLUM_Z_IO,    /* the reader or the writer failed */
} PlumZStatus;

/* Read up to `size` bytes into `buf`: how many, 0 at the end, -1 on an error. */
typedef ptrdiff_t (*PlumZRead)(void *ctx, unsigned char *buf, size_t size);
/* Take `len` bytes; false on an error. */
typedef bool (*PlumZWrite)(void *ctx, const unsigned char *buf, size_t len);

typedef struct PlumZStream {
    PlumZRead read;
    void *read_ctx;
    PlumZWrite write;
    void *write_ctx;
    uint64_t limit; /* inflate: the most bytes it may write; 0 for no limit */
    /* Set by inflate and deflate: */
    uint64_t in_total;  /* input bytes used (inflate: up to the end of the stream) */
    uint64_t out_total; /* output bytes written */
    char message[128];  /* why, when the status isn't PLUM_Z_OK */
} PlumZStream;

/*
 * Decompress `format` data from s->read to s->write. With `trailing`,
 * input after the end of the stream is left unread; without it, it's an
 * error. Gzip input may hold several members, one after the other, and
 * gives all of their data.
 */
PlumZStatus plum_z_inflate(PlumZStream *s, PlumZFormat format, bool trailing);

/* Compress at `level` 0 (stored, no compression) to 9 (smallest). */
PlumZStatus plum_z_deflate(PlumZStream *s, PlumZFormat format, int level);

/* A growable buffer for the in-memory forms. */
typedef struct PlumZBuffer {
    unsigned char *data;
    size_t len, cap;
} PlumZBuffer;

void plum_z_buffer_free(PlumZBuffer *b);

/* The same, from `len` bytes at `in` to `out` (appended; free it with
 * plum_z_buffer_free, also after an error). `s` holds the message and
 * totals; its read is set here, its limit used. Inflating with a NULL
 * `out` writes through s->write instead. */
PlumZStatus plum_z_inflate_bytes(PlumZStream *s, PlumZFormat format, const void *in, size_t len,
                                 bool trailing, PlumZBuffer *out);
PlumZStatus plum_z_deflate_bytes(PlumZStream *s, PlumZFormat format, int level, const void *in,
                                 size_t len, PlumZBuffer *out);

/* Running checksums: start CRC-32 at 0 and Adler-32 at 1. */
uint32_t plum_crc32(uint32_t crc, const void *data, size_t len);
uint32_t plum_adler32(uint32_t adler, const void *data, size_t len);

#endif /* PLUM_STDLIB_DEFLATE_H */
