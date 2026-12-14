/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * plum.websocket: the byte-level part of the websocket module
 * (src/stdlib/plum/websocket.plum), which is written in Plumlang on top
 * of it. Reading one frame from a Connection, through the same buffer as
 * read_line, so bytes that came in with the HTTP handshake aren't lost;
 * writing a frame; and the bodies of Close frames. An internal module:
 * only modules built into plum can seed it (plum_native_is_internal).
 *
 * A frame read comes back as a str: its first byte is the frame's first
 * header byte (FIN and the opcode), the rest its payload, unmasked. A
 * frame the peer must not send comes back as the first byte 0xFF and the
 * body of the Close frame to answer it with (the code, then the reason),
 * so the Plumlang side closes the connection with the right code.
 */
#include "stdlib/websocket.h"

#include "stdlib/native.h"
#include "stdlib/net.h"

#include "util/alloc.h"

#include <string.h>

#define ARGS PlumNative *n, const PlumValue *args, int argc, PlumValue *result

/* The first byte of a frame read that the peer broke the protocol. */
#define BROKEN 0xFF

/* ------------------------------------------------------------------ */
/* Frames as bytes                                                     */
/* ------------------------------------------------------------------ */

static int bad(int *code, const char **why, int c, const char *text) {
    *code = c;
    *why = text;
    return PLUM_WS_BAD;
}

int plum_ws_parse_header(const unsigned char *data, size_t len, bool server, uint64_t max_frame,
                         PlumWsHeader *f, int *code, const char **why) {
    if (len < 2) {
        return PLUM_WS_MORE;
    }
    memset(f, 0, sizeof *f);
    f->fin = (data[0] & 0x80) != 0;
    f->opcode = data[0] & 0x0F;
    f->masked = (data[1] & 0x80) != 0;
    if ((data[0] & 0x70) != 0) {
        return bad(code, why, PLUM_WS_PROTOCOL_ERROR,
                   "a frame with reserved bits set (no extension was agreed)");
    }
    switch (f->opcode) {
    case PLUM_WS_CONTINUATION:
    case PLUM_WS_TEXT:
    case PLUM_WS_BINARY:
    case PLUM_WS_CLOSE:
    case PLUM_WS_PING:
    case PLUM_WS_PONG:
        break;
    default:
        return bad(code, why, PLUM_WS_PROTOCOL_ERROR, "a frame with an unknown opcode");
    }
    bool control = f->opcode >= PLUM_WS_CLOSE;
    if (control && !f->fin) {
        return bad(code, why, PLUM_WS_PROTOCOL_ERROR, "a fragmented control frame");
    }
    if (server && !f->masked) {
        return bad(code, why, PLUM_WS_PROTOCOL_ERROR, "an unmasked frame from the client");
    }
    if (!server && f->masked) {
        return bad(code, why, PLUM_WS_PROTOCOL_ERROR, "a masked frame from the server");
    }
    uint64_t length = data[1] & 0x7F;
    size_t at = 2;
    if (length == 126) {
        if (len < 4) {
            return PLUM_WS_MORE;
        }
        length = (uint64_t)data[2] << 8 | data[3];
        at = 4;
        if (length < 126) {
            return bad(code, why, PLUM_WS_PROTOCOL_ERROR,
                       "a frame length not in its shortest form");
        }
    } else if (length == 127) {
        if (len < 10) {
            return PLUM_WS_MORE;
        }
        length = 0;
        for (size_t i = 2; i < 10; i++) {
            length = length << 8 | data[i];
        }
        at = 10;
        if (length >> 63 != 0) {
            return bad(code, why, PLUM_WS_PROTOCOL_ERROR, "a frame length with its top bit set");
        }
        if (length <= 0xFFFF) {
            return bad(code, why, PLUM_WS_PROTOCOL_ERROR,
                       "a frame length not in its shortest form");
        }
    }
    if (control && length > 125) {
        return bad(code, why, PLUM_WS_PROTOCOL_ERROR, "a control frame longer than 125 bytes");
    }
    if (length > max_frame) {
        return bad(code, why, PLUM_WS_TOO_BIG, "a frame over the size limit");
    }
    if (f->masked) {
        if (len < at + 4) {
            return PLUM_WS_MORE;
        }
        memcpy(f->mask, data + at, 4);
        at += 4;
    }
    f->length = length;
    f->header_len = at;
    return PLUM_WS_OK;
}

void plum_ws_mask(unsigned char *data, size_t len, const unsigned char key[4], uint64_t offset) {
    for (size_t i = 0; i < len; i++) {
        data[i] ^= key[(offset + i) & 3];
    }
}

size_t plum_ws_write_header(unsigned char out[PLUM_WS_MAX_HEADER], bool fin, unsigned opcode,
                            uint64_t length, const unsigned char *key) {
    size_t at = 2;
    out[0] = (unsigned char)((fin ? 0x80 : 0) | (opcode & 0x0F));
    unsigned char masked = key != NULL ? 0x80 : 0;
    if (length < 126) {
        out[1] = (unsigned char)(masked | length);
    } else if (length <= 0xFFFF) {
        out[1] = (unsigned char)(masked | 126);
        out[2] = (unsigned char)(length >> 8);
        out[3] = (unsigned char)length;
        at = 4;
    } else {
        out[1] = (unsigned char)(masked | 127);
        for (int i = 0; i < 8; i++) {
            out[2 + i] = (unsigned char)(length >> (56 - 8 * i));
        }
        at = 10;
    }
    if (key != NULL) {
        memcpy(out + at, key, 4);
        at += 4;
    }
    return at;
}

bool plum_ws_close_code_ok(int64_t code) {
    return (code >= 1000 && code <= 1003) || (code >= 1007 && code <= 1014) ||
           (code >= 3000 && code <= 4999);
}

bool plum_ws_utf8_valid(const unsigned char *s, size_t len) {
    size_t i = 0;
    while (i < len) {
        unsigned char c = s[i];
        if (c < 0x80) {
            i++;
            continue;
        }
        size_t need = 0;
        uint32_t cp = 0;
        uint32_t least = 0;
        if (c >= 0xC2 && c <= 0xDF) {
            need = 1;
            cp = c & 0x1F;
            least = 0x80;
        } else if (c >= 0xE0 && c <= 0xEF) {
            need = 2;
            cp = c & 0x0F;
            least = 0x800;
        } else if (c >= 0xF0 && c <= 0xF4) {
            need = 3;
            cp = c & 0x07;
            least = 0x10000;
        } else {
            return false;
        }
        if (len - i <= need) {
            return false;
        }
        for (size_t k = 1; k <= need; k++) {
            if ((s[i + k] & 0xC0) != 0x80) {
                return false;
            }
            cp = cp << 6 | (s[i + k] & 0x3F);
        }
        if (cp < least || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            return false;
        }
        i += need + 1;
    }
    return true;
}

int plum_ws_check_close(const unsigned char *data, size_t len, int *code, const char **why) {
    if (len == 0) {
        return PLUM_WS_OK;
    }
    if (len == 1) {
        return bad(code, why, PLUM_WS_PROTOCOL_ERROR, "a close frame with a one-byte body");
    }
    if (!plum_ws_close_code_ok((int64_t)data[0] << 8 | data[1])) {
        return bad(code, why, PLUM_WS_PROTOCOL_ERROR,
                   "a close frame with a code that can't be sent");
    }
    if (!plum_ws_utf8_valid(data + 2, len - 2)) {
        return bad(code, why, PLUM_WS_INVALID_DATA, "a close reason that isn't UTF-8");
    }
    return PLUM_WS_OK;
}

/* ------------------------------------------------------------------ */
/* The module                                                          */
/* ------------------------------------------------------------------ */

/* The frame read that says the peer broke the protocol: 0xFF, the code, the reason. */
static PlumValue broken(int code, const char *why) {
    size_t len = strlen(why);
    PlumString *s = plum_string_alloc(3 + len);
    unsigned char *out = (unsigned char *)s->chars;
    out[0] = BROKEN;
    out[1] = (unsigned char)(code >> 8);
    out[2] = (unsigned char)(code & 0xFF);
    memcpy(out + 3, why, len);
    return plum_obj(&s->obj);
}

/* read_frame(conn, server, max_frame, timeout): the next frame; none at the end. */
static bool w_read_frame(ARGS) {
    PlumHandle *h = plum_as_handle(args[0]);
    bool server = plum_as_bool(args[1]);
    int64_t max_frame = plum_as_int(args[2]);
    double timeout = argc > 3 && !plum_is_none(args[3]) ? plum_num(args[3]) : 0;
    if (h->fd < 0) {
        return plum_native_throw(n, PLUM_ERROR_NET, "websocket: the connection is closed");
    }
    if (max_frame < 0 || (uint64_t)max_frame > PLUM_MAX_STRING - 1) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "websocket: max_frame must be 0 to 1,073,741,823 bytes, not %lld",
                                 (long long)max_frame);
    }
    if (timeout < 0) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "timeout must be 0 (no limit) or more");
    }
    for (;;) {
        PlumWsHeader f;
        memset(&f, 0, sizeof f);
        int code = 0;
        const char *why = "";
        int r = plum_ws_parse_header((const unsigned char *)h->in, h->in_len, server,
                                     (uint64_t)max_frame, &f, &code, &why);
        if (r == PLUM_WS_BAD) {
            h->in_len = 0; /* nothing after it can be read */
            *result = broken(code, why);
            return true;
        }
        size_t need = 0;
        if (r == PLUM_WS_OK) {
            size_t total = f.header_len + (size_t)f.length;
            if (h->in_len >= total) {
                unsigned char *payload = (unsigned char *)h->in + f.header_len;
                if (f.masked) {
                    plum_ws_mask(payload, (size_t)f.length, f.mask, 0);
                }
                if (f.opcode == PLUM_WS_CLOSE &&
                    plum_ws_check_close(payload, (size_t)f.length, &code, &why) == PLUM_WS_BAD) {
                    h->in_len = 0;
                    *result = broken(code, why);
                    return true;
                }
                /* the header's last byte becomes the op byte before the payload */
                payload[-1] = (unsigned char)((f.fin ? 0x80 : 0) | f.opcode);
                *result = plum_str_value((const char *)payload - 1, (size_t)f.length + 1);
                memmove(h->in, h->in + total, h->in_len - total);
                h->in_len -= total;
                return true;
            }
            need = total - h->in_len;
        }
        if (need < 16384) {
            need = 16384; /* a header, or a small frame and what follows it */
        }
        size_t got = 0;
        if (!plum_net_fill(n, h, need, timeout, &got)) {
            return false; /* threw, or gave way: made again when there's more */
        }
        if (got == 0) {
            if (h->in_len == 0) {
                *result = plum_none(); /* the other end closed, between frames */
                return true;
            }
            return plum_native_throw(n, PLUM_ERROR_NET,
                                     "websocket: the connection closed in the middle of a frame");
        }
    }
}

/* frame_op(frame): the first byte of a frame read (FIN and opcode), or 255. */
static bool w_frame_op(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    *result = plum_int(s->len > 0 ? (unsigned char)s->chars[0] : BROKEN);
    return true;
}

/* frame_data(frame): the payload of a frame read. */
static bool w_frame_data(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    *result = s->len > 0 ? plum_str_value(s->chars + 1, s->len - 1) : plum_str_value("", 0);
    return true;
}

/* encode(opcode, data, fin, mask_key): a frame, masked with the 4-byte key unless it is "". */
static bool w_encode(ARGS) {
    (void)argc;
    int64_t opcode = plum_as_int(args[0]);
    const PlumString *data = plum_as_string(args[1]);
    bool fin = plum_as_bool(args[2]);
    const PlumString *key = plum_as_string(args[3]);
    if (opcode < 0 || opcode > 15) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "websocket: an opcode is 0 to 15, not %lld",
                                 (long long)opcode);
    }
    if (key->len != 0 && key->len != 4) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "websocket: a mask key is 4 bytes");
    }
    unsigned char header[PLUM_WS_MAX_HEADER];
    size_t hlen = plum_ws_write_header(header, fin, (unsigned)opcode, data->len,
                                       key->len == 4 ? (const unsigned char *)key->chars : NULL);
    if (data->len > PLUM_MAX_STRING - hlen) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "websocket: a message of %zu bytes is too long", data->len);
    }
    PlumString *out = plum_string_alloc(hlen + data->len);
    memcpy(out->chars, header, hlen);
    memcpy(out->chars + hlen, data->chars, data->len);
    if (key->len == 4) {
        plum_ws_mask((unsigned char *)out->chars + hlen, data->len,
                     (const unsigned char *)key->chars, 0);
    }
    *result = plum_obj(&out->obj);
    return true;
}

/* close_data(code, reason): the body of a Close frame. */
static bool w_close_data(ARGS) {
    (void)argc;
    int64_t code = plum_as_int(args[0]);
    const PlumString *reason = plum_as_string(args[1]);
    if (!plum_ws_close_code_ok(code)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "websocket: close code %lld can't be sent; use 1000 to 1003, "
                                 "1007 to 1014, or 3000 to 4999",
                                 (long long)code);
    }
    if (reason->len > 123) {
        return plum_native_throw(n, PLUM_ERROR_VALUE,
                                 "websocket: a close reason is at most 123 bytes, not %zu",
                                 reason->len);
    }
    if (!plum_ws_utf8_valid((const unsigned char *)reason->chars, reason->len)) {
        return plum_native_throw(n, PLUM_ERROR_VALUE, "websocket: a close reason must be UTF-8");
    }
    PlumString *out = plum_string_alloc(2 + reason->len);
    unsigned char *bytes = (unsigned char *)out->chars;
    bytes[0] = (unsigned char)(code >> 8);
    bytes[1] = (unsigned char)(code & 0xFF);
    memcpy(bytes + 2, reason->chars, reason->len);
    *result = plum_obj(&out->obj);
    return true;
}

/* close_code(data): the code in a Close frame's body; 1005 (none given) if it is empty. */
static bool w_close_code(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    *result =
        plum_int(s->len >= 2 ? (unsigned char)s->chars[0] << 8 | (unsigned char)s->chars[1] : 1005);
    return true;
}

/* close_reason(data): the reason in a Close frame's body. */
static bool w_close_reason(ARGS) {
    (void)n;
    (void)argc;
    const PlumString *s = plum_as_string(args[0]);
    *result = s->len > 2 ? plum_str_value(s->chars + 2, s->len - 2) : plum_str_value("", 0);
    return true;
}

static const PlumNativeFunction functions[] = {
    {"read_frame", "(conn: Connection, server: bool, max_frame: int, timeout: float = 0) -> str?",
     w_read_frame, "the next frame: its first byte, then its payload unmasked; none at the end"},
    {"frame_op", "(frame: str) -> int", w_frame_op,
     "a frame's first byte (FIN and opcode); 255 for a frame the peer mustn't send"},
    {"frame_data", "(frame: str) -> str", w_frame_data, "a frame's payload"},
    {"encode", "(opcode: int, data: str, fin: bool, mask_key: str) -> str", w_encode,
     "a frame, masked with a 4-byte key unless it is empty"},
    {"close_data", "(code: int, reason: str) -> str", w_close_data, "the body of a Close frame"},
    {"close_code", "(data: str) -> int", w_close_code,
     "the code in a Close frame's body; 1005 if there is none"},
    {"close_reason", "(data: str) -> str", w_close_reason, "the reason in a Close frame's body"},
};

const PlumNativeModule plum_module_websocket_core = {
    "plum.websocket",
    "WebSocket frames (internal)",
    functions,
    sizeof functions / sizeof functions[0],
    NULL,
    0,
};
