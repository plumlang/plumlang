/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * WebSocket frames (RFC 6455 section 5): reading a frame's header,
 * masking, writing a header, and checking a Close frame's body. Pure
 * functions on bytes, with no I/O, so the fuzz target can call them
 * directly; websocket.c builds the internal module plum.websocket on
 * them, and src/stdlib/plum/websocket.plum the websocket module.
 */
#ifndef PLUM_STDLIB_WEBSOCKET_H
#define PLUM_STDLIB_WEBSOCKET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The opcodes. */
enum {
    PLUM_WS_CONTINUATION = 0x0,
    PLUM_WS_TEXT = 0x1,
    PLUM_WS_BINARY = 0x2,
    PLUM_WS_CLOSE = 0x8,
    PLUM_WS_PING = 0x9,
    PLUM_WS_PONG = 0xA,
};

/* Close codes (RFC 6455 section 7.4.1) the module sends itself. */
enum {
    PLUM_WS_PROTOCOL_ERROR = 1002,
    PLUM_WS_INVALID_DATA = 1007,
    PLUM_WS_TOO_BIG = 1009,
};

/* What plum_ws_parse_header found. */
enum {
    PLUM_WS_MORE = 0, /* the header isn't all there yet */
    PLUM_WS_OK = 1,   /* a header, in *f */
    PLUM_WS_BAD = -1, /* a frame the peer mustn't send: *code and *why say why */
};

/* The most bytes a header takes: 2, 8 of length, 4 of mask. */
#define PLUM_WS_MAX_HEADER 14

typedef struct PlumWsHeader {
    bool fin;
    unsigned opcode;
    bool masked;
    unsigned char mask[4];
    uint64_t length;   /* of the payload */
    size_t header_len; /* 2 to 14 */
} PlumWsHeader;

/*
 * The header at the start of data[0..len). `server`: this end is the
 * server, so frames must come masked (and unmasked on a client).
 * `max_frame`: the largest payload allowed. Checks the reserved bits (no
 * extension is ever agreed), the opcode, control frames (not fragmented,
 * at most 125 bytes), masking, and the length (64-bit lengths with the
 * top bit set, and lengths that don't use the fewest bytes, are refused).
 */
int plum_ws_parse_header(const unsigned char *data, size_t len, bool server, uint64_t max_frame,
                         PlumWsHeader *f, int *code, const char **why);

/* XOR data[0..len) with the key, the byte at data[0] being payload byte `offset`. */
void plum_ws_mask(unsigned char *data, size_t len, const unsigned char key[4], uint64_t offset);

/* A header into out; its length. `key` is NULL for an unmasked frame. */
size_t plum_ws_write_header(unsigned char out[PLUM_WS_MAX_HEADER], bool fin, unsigned opcode,
                            uint64_t length, const unsigned char *key);

/* May an endpoint send this close code? (1000-1003, 1007-1014, 3000-4999) */
bool plum_ws_close_code_ok(int64_t code);

/*
 * A Close frame's payload: empty, or a code that may be sent and a UTF-8
 * reason. PLUM_WS_OK, or PLUM_WS_BAD with *code (1002 or 1007) and *why.
 */
int plum_ws_check_close(const unsigned char *data, size_t len, int *code, const char **why);

/* Is data[0..len) valid UTF-8 (no overlongs, no surrogates, at most U+10FFFF)? */
bool plum_ws_utf8_valid(const unsigned char *data, size_t len);

#endif /* PLUM_STDLIB_WEBSOCKET_H */
