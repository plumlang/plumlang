/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * The compress module: gzip, zlib and raw DEFLATE data, in memory and
 * file to file, through the codec in deflate.c. Decompressing stops at a
 * limit the caller can raise, so a small hostile input can't fill memory
 * or a disk.
 */
#include "stdlib/native.h"

#include "stdlib/deflate.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

#define LIMIT      ((int64_t)64 << 20) /* in memory: 64 MiB */
#define FILE_LIMIT ((int64_t)1 << 30)  /* to a file: 1 GiB */

static bool get_format(PlumNative *n, const char *fn, const PlumValue *args, int argc, int at,
                       PlumZFormat *out) {
    if (argc <= at || plum_is_none(args[at])) {
        *out = PLUM_Z_GZIP;
        return true;
    }
    const PlumString *s = plum_as_string(args[at]);
    if (strcmp(s->chars, "gzip") == 0 && s->len == 4) {
        *out = PLUM_Z_GZIP;
    } else if (strcmp(s->chars, "zlib") == 0 && s->len == 4) {
        *out = PLUM_Z_ZLIB;
    } else if (strcmp(s->chars, "deflate") == 0 && s->len == 7) {
        *out = PLUM_Z_RAW;
    } else {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the format is gzip, zlib or deflate, not '%.40s'", fn,
                                 s->chars);
    }
    return true;
}

static bool get_level(PlumNative *n, const char *fn, const PlumValue *args, int argc, int at,
                      int *out) {
    int64_t v = argc <= at || plum_is_none(args[at]) ? 6 : plum_as_int(args[at]);
    if (v < 0 || v > 9) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the level must be 0 (none) to 9 (smallest), not %lld", fn,
                                 (long long)v);
    }
    *out = (int)v;
    return true;
}

static bool get_limit(PlumNative *n, const char *fn, const PlumValue *args, int argc, int at,
                      int64_t fallback, uint64_t *out) {
    int64_t v = argc <= at || plum_is_none(args[at]) ? fallback : plum_as_int(args[at]);
    if (v < 1) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the limit must be at least 1 byte, not %lld", fn,
                                 (long long)v);
    }
    *out = (uint64_t)v;
    return true;
}

/* Throw for a failed inflate or deflate. */
static bool z_fail(PlumNative *n, const char *fn, PlumZStatus status, const PlumZStream *s) {
    if (status == PLUM_Z_LIMIT) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: %s; pass a larger limit if the data is trusted", fn,
                                 s->message);
    }
    return plum_native_throw(n, status == PLUM_Z_IO ? PLUM_ERROR_IO : PLUM_ERROR_VALUE, "%s: %s",
                             fn, s->message);
}

/* A buffer as a str, or a ValueError if it's longer than a str can be. */
static bool buffer_result(PlumNative *n, const char *fn, PlumZBuffer *b, PlumValue *result) {
    if (b->len > PLUM_MAX_STRING) {
        plum_z_buffer_free(b);
        return plum_native_throw(n, PLUM_ERROR_VALUE, "%s: the result is longer than a str can be",
                                 fn);
    }
    *result = plum_str_value(b->data != NULL ? (const char *)b->data : "", b->len);
    plum_z_buffer_free(b);
    return true;
}

static bool pack(PlumNative *n, const char *fn, PlumValue data, PlumZFormat format, int level,
                 PlumValue *result) {
    const PlumString *s = plum_as_string(data);
    PlumZStream z = {0};
    PlumZBuffer out = {0};
    PlumZStatus status = plum_z_deflate_bytes(&z, format, level, s->chars, s->len, &out);
    if (status != PLUM_Z_OK) {
        plum_z_buffer_free(&out);
        return z_fail(n, fn, status, &z);
    }
    return buffer_result(n, fn, &out, result);
}

static bool unpack(PlumNative *n, const char *fn, PlumValue data, PlumZFormat format,
                   uint64_t limit, PlumValue *result) {
    const PlumString *s = plum_as_string(data);
    PlumZStream z = {0};
    /* never more than a str can hold */
    z.limit = limit < PLUM_MAX_STRING ? limit : PLUM_MAX_STRING;
    PlumZBuffer out = {0};
    PlumZStatus status = plum_z_inflate_bytes(&z, format, s->chars, s->len, false, &out);
    if (status != PLUM_Z_OK) {
        plum_z_buffer_free(&out);
        return z_fail(n, fn, status, &z);
    }
    return buffer_result(n, fn, &out, result);
}

/* compress(data, format = "gzip", level = 6) */
static bool c_compress(ARGS) {
    const char *fn = "compress.compress";
    PlumZFormat format = PLUM_Z_GZIP;
    int level = 6;
    if (!get_format(n, fn, args, argc, 1, &format) || !get_level(n, fn, args, argc, 2, &level)) {
        return false;
    }
    return pack(n, fn, args[0], format, level, result);
}

/* decompress(data, format = "gzip", limit = LIMIT) */
static bool c_decompress(ARGS) {
    const char *fn = "compress.decompress";
    PlumZFormat format = PLUM_Z_GZIP;
    uint64_t limit = 0;
    if (!get_format(n, fn, args, argc, 1, &format) ||
        !get_limit(n, fn, args, argc, 2, LIMIT, &limit)) {
        return false;
    }
    return unpack(n, fn, args[0], format, limit, result);
}

static bool c_gzip(ARGS) {
    const char *fn = "compress.gzip";
    int level = 6;
    if (!get_level(n, fn, args, argc, 1, &level)) {
        return false;
    }
    return pack(n, fn, args[0], PLUM_Z_GZIP, level, result);
}

static bool c_gunzip(ARGS) {
    const char *fn = "compress.gunzip";
    uint64_t limit = 0;
    if (!get_limit(n, fn, args, argc, 1, LIMIT, &limit)) {
        return false;
    }
    return unpack(n, fn, args[0], PLUM_Z_GZIP, limit, result);
}

/* ---- Files ----------------------------------------------------------- */

/* A path argument, refusing empty paths and zero bytes. */
static const char *path_of(PlumNative *n, const char *fn, PlumValue v) {
    const PlumString *s = plum_as_string(v);
    if (s->len == 0) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s: a path is empty", fn);
        return NULL;
    }
    if (memchr(s->chars, '\0', s->len) != NULL) {
        plum_native_throw(n, PLUM_ERROR_IO, "%s: a path contains a zero byte", fn);
        return NULL;
    }
    return s->chars;
}

static ptrdiff_t file_read(void *ctx, unsigned char *buf, size_t size) {
    FILE *f = ctx;
    size_t got = fread(buf, 1, size, f);
    return ferror(f) ? -1 : (ptrdiff_t)got;
}

static bool file_write(void *ctx, const unsigned char *buf, size_t len) {
    return fwrite(buf, 1, len, (FILE *)ctx) == len;
}

/* Stream `source` through the codec into `target`; on any failure the
 * target is removed, so no half-written file is left behind. */
static bool file_to_file(PlumNative *n, const char *fn, const PlumValue *args, bool inflate,
                         PlumZFormat format, int level, uint64_t limit, PlumValue *result) {
    const char *source = path_of(n, fn, args[0]);
    const char *target = source != NULL ? path_of(n, fn, args[1]) : NULL;
    if (target == NULL) {
        return false;
    }
    if (strcmp(source, target) == 0) {
        return plum_native_throw(n, PLUM_ERROR_IO,
                                 "%s(\"%s\"): the source and the target are the "
                                 "same file",
                                 fn, source);
    }
    FILE *in = fopen(source, "rb");
    if (in == NULL) {
        return plum_native_throw(n, PLUM_ERROR_IO, "%s(\"%s\"): %s", fn, source, strerror(errno));
    }
    FILE *out = fopen(target, "wb");
    if (out == NULL) {
        int err = errno;
        fclose(in);
        return plum_native_throw(n, PLUM_ERROR_IO, "%s(\"%s\"): %s", fn, target, strerror(err));
    }
    PlumZStream z = {0};
    z.read = file_read;
    z.read_ctx = in;
    z.write = file_write;
    z.write_ctx = out;
    z.limit = limit;
    PlumZStatus status =
        inflate ? plum_z_inflate(&z, format, false) : plum_z_deflate(&z, format, level);
    fclose(in);
    bool closed = fclose(out) == 0;
    if (status == PLUM_Z_OK && !closed) {
        status = PLUM_Z_IO;
        snprintf(z.message, sizeof z.message, "the output couldn't be written");
    }
    if (status != PLUM_Z_OK) {
        remove(target);
        return z_fail(n, fn, status, &z);
    }
    *result = plum_none();
    return true;
}

static bool c_compress_file(ARGS) {
    const char *fn = "compress.compress_file";
    PlumZFormat format = PLUM_Z_GZIP;
    int level = 6;
    if (!get_format(n, fn, args, argc, 2, &format) || !get_level(n, fn, args, argc, 3, &level)) {
        return false;
    }
    return file_to_file(n, fn, args, false, format, level, 0, result);
}

static bool c_decompress_file(ARGS) {
    const char *fn = "compress.decompress_file";
    PlumZFormat format = PLUM_Z_GZIP;
    uint64_t limit = 0;
    if (!get_format(n, fn, args, argc, 2, &format) ||
        !get_limit(n, fn, args, argc, 3, FILE_LIMIT, &limit)) {
        return false;
    }
    return file_to_file(n, fn, args, true, format, 0, limit, result);
}

/* ---- Checksums ------------------------------------------------------- */

static bool get_start(PlumNative *n, const char *fn, const PlumValue *args, int argc,
                      int64_t fallback, uint32_t *out) {
    int64_t v = argc <= 1 || plum_is_none(args[1]) ? fallback : plum_as_int(args[1]);
    if (v < 0 || v > 0xFFFFFFFF) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "%s: the running value must be 0 to 4294967295, not %lld", fn,
                                 (long long)v);
    }
    *out = (uint32_t)v;
    return true;
}

static bool c_crc32(ARGS) {
    uint32_t start = 0;
    if (!get_start(n, "compress.crc32", args, argc, 0, &start)) {
        return false;
    }
    const PlumString *s = plum_as_string(args[0]);
    *result = plum_int((int64_t)plum_crc32(start, s->chars, s->len));
    return true;
}

static bool c_adler32(ARGS) {
    uint32_t start = 0;
    if (!get_start(n, "compress.adler32", args, argc, 1, &start)) {
        return false;
    }
    const PlumString *s = plum_as_string(args[0]);
    *result = plum_int((int64_t)plum_adler32(start, s->chars, s->len));
    return true;
}

static const PlumNativeFunction functions[] = {
    {"compress", "(data: str, format: str = \"gzip\", level: int = 6) -> str", c_compress,
     "the bytes compressed as gzip, zlib or deflate (raw DEFLATE), at level 0 (stored) to 9 "
     "(smallest)"},
    {"decompress", "(data: str, format: str = \"gzip\", limit: int = 67108864) -> str",
     c_decompress,
     "the bytes of gzip, zlib or deflate data; a ValueError if it is damaged or would be over "
     "limit bytes"},
    {"gzip", "(data: str, level: int = 6) -> str", c_gzip, "the bytes compressed as gzip"},
    {"gunzip", "(data: str, limit: int = 67108864) -> str", c_gunzip,
     "the bytes of gzip data (every member, if there are several)"},
    {"compress_file", "(source: str, target: str, format: str = \"gzip\", level: int = 6)",
     c_compress_file, "compress a file into another, a piece at a time, however large"},
    {"decompress_file",
     "(source: str, target: str, format: str = \"gzip\", limit: int = 1073741824)",
     c_decompress_file,
     "decompress a file into another, a piece at a time; nothing is left at target on an error"},
    {"crc32", "(data: str, crc: int = 0) -> int", c_crc32,
     "the CRC-32 of the bytes (as gzip and zip use), going on from crc"},
    {"adler32", "(data: str, adler: int = 1) -> int", c_adler32,
     "the Adler-32 of the bytes (as zlib uses), going on from adler"},
};

static const PlumNativeConstant constants[] = {
    {"LIMIT", PLUM_NATIVE_INT, LIMIT, 0, NULL,
     "the most bytes decompress and gunzip give unless told otherwise: 64 MiB"},
    {"FILE_LIMIT", PLUM_NATIVE_INT, FILE_LIMIT, 0, NULL,
     "the most bytes decompress_file writes unless told otherwise: 1 GiB"},
};

const PlumNativeModule plum_module_compress = {
    "compress", "gzip, zlib and DEFLATE compression, in memory and file to file",
    functions,  sizeof functions / sizeof functions[0],
    constants,  sizeof constants / sizeof constants[0],
};
