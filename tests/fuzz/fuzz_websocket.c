/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Fuzz target: any bytes as WebSocket frames. First straight through the
 * frame parser (src/stdlib/websocket.c), as a server and as a client, with
 * its invariants checked: a header read back is written the same, lengths
 * keep to the limit, masking twice gives the bytes back. Then through the
 * websocket module over loopback sockets: sent to its server after a good
 * handshake, and to its client after a good 101.
 */
#include "fuzz.h"

#include "stdlib/websocket.h"

static const char driver[] =
    "seed io\n"
    "seed net\n"
    "seed net.http\n"
    "seed websocket\n"
    "plant input = io.read_all()\n"
    "\n"
    "# the server, reading the input as a client's frames\n"
    "plant app = http.server()\n"
    "app.log_errors = bad\n"
    "app.get(\"/ws\", websocket.handler((ws) => {\n"
    "    try {\n"
    "        plant m = ws.receive(timeout: 5.0)\n"
    "        while m != none {\n"
    "            drop(m, ws.is_open())\n"
    "            m = ws.receive(timeout: 5.0)\n"
    "        }\n"
    "    } catch e: NetError {\n"
    "        drop(e.message, ws.close_code)\n"
    "    }\n"
    "}, max_message: 4096, max_frame: 1024))\n"
    "plant l = net.listen(0, host: \"127.0.0.1\")\n"
    "plant served = spawn (() => app.serve(l.accept()))()\n"
    "plant c = net.connect(\"127.0.0.1\", l.port())\n"
    "c.write(\"GET /ws HTTP/1.1\\r\\nupgrade: websocket\\r\\nconnection: upgrade\\r\\n\" +\n"
    "    \"sec-websocket-key: dGhlIHNhbXBsZSBub25jZQ==\\r\\nsec-websocket-version: "
    "13\\r\\n\\r\\n\")\n"
    "try { c.write(input) } catch e: NetError {}\n"
    "c.close()\n"
    "served.wait()\n"
    "l.close()\n"
    "\n"
    "# the client, reading the input as a server's frames\n"
    "plant raw = net.listen(0, host: \"127.0.0.1\")\n"
    "plant answered = spawn (() => {\n"
    "    plant conn = raw.accept()\n"
    "    plant key = \"\"\n"
    "    plant line = conn.read_line(timeout: 5.0) ?? \"\"\n"
    "    while line != \"\" {\n"
    "        if line.starts_with(\"sec-websocket-key: \") { key = line[19..len(line)] }\n"
    "        line = conn.read_line(timeout: 5.0) ?? \"\"\n"
    "    }\n"
    "    try {\n"
    "        conn.write(\"HTTP/1.1 101 Switching Protocols\\r\\nupgrade: websocket\\r\\n\" +\n"
    "            \"connection: upgrade\\r\\nsec-websocket-accept: "
    "{websocket.accept_key(key)}\\r\\n\\r\\n\")\n"
    "        conn.write(input)\n"
    "    } catch e: NetError {}\n"
    "    conn.close()\n"
    "})()\n"
    "try {\n"
    "    plant ws = websocket.connect(\"ws://127.0.0.1:{raw.port()}/\", timeout: 5.0, max_frame: "
    "1024)\n"
    "    plant m = ws.receive(timeout: 5.0)\n"
    "    while m != none {\n"
    "        drop(m)\n"
    "        m = ws.receive(timeout: 5.0)\n"
    "    }\n"
    "    drop(ws.close_code, ws.close_reason)\n"
    "} catch e: NetError {\n"
    "    drop(e.message)\n"
    "}\n"
    "answered.wait()\n"
    "raw.close()\n";

/* Every frame of data[0..size), as one side or the other, with its invariants. */
static void parse_all(const uint8_t *data, size_t size, bool server, uint64_t max_frame) {
    size_t at = 0;
    for (;;) {
        PlumWsHeader f;
        int code = 0;
        const char *why = NULL;
        int r = plum_ws_parse_header(data + at, size - at, server, max_frame, &f, &code, &why);
        if (r == PLUM_WS_BAD) {
            if (why == NULL || (code != PLUM_WS_PROTOCOL_ERROR && code != PLUM_WS_TOO_BIG)) {
                abort();
            }
            return;
        }
        if (r == PLUM_WS_MORE) {
            return;
        }
        if (f.header_len < 2 || f.header_len > PLUM_WS_MAX_HEADER || f.header_len > size - at ||
            f.length > max_frame || f.masked != server ||
            (f.opcode >= PLUM_WS_CLOSE && (f.length > 125 || !f.fin))) {
            abort();
        }
        /* the shortest form is the only one read, so it writes back the same */
        unsigned char again[PLUM_WS_MAX_HEADER];
        size_t len =
            plum_ws_write_header(again, f.fin, f.opcode, f.length, f.masked ? f.mask : NULL);
        if (len != f.header_len || memcmp(again, data + at, len) != 0) {
            abort();
        }
        at += f.header_len;
        if (f.length > size - at) {
            return;
        }
        size_t n = (size_t)f.length;
        unsigned char *payload = malloc(n > 0 ? n : 1);
        if (payload == NULL) {
            return;
        }
        memcpy(payload, data + at, n);
        plum_ws_mask(payload, n, f.mask, 0);
        if (f.opcode == PLUM_WS_CLOSE) {
            int close_code = 0;
            const char *close_why = NULL;
            if (plum_ws_check_close(payload, n, &close_code, &close_why) == PLUM_WS_BAD &&
                close_why == NULL) {
                abort();
            }
        } else if (f.opcode == PLUM_WS_TEXT) {
            (void)plum_ws_utf8_valid(payload, n);
        }
        plum_ws_mask(payload, n, f.mask, 0);
        if (memcmp(payload, data + at, n) != 0) {
            abort();
        }
        free(payload);
        at += n;
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    parse_all(data, size, true, 1024);
    parse_all(data, size, false, 1024);
    parse_all(data, size, true, UINT64_C(1) << 62);
    fuzz_driver(driver, data, size, false);
    return 0;
}
