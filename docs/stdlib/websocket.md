# websocket

WebSocket clients and servers (RFC 6455), over plain TCP (`ws://`) or TLS
(`wss://`). A server is a [`net.http`](net.http.md) route, so the same
server answers HTTP requests and WebSocket connections on one port.

```plum
seed net.http
seed websocket

plant app = http.server()
app.get("/chat/:room", websocket.handler((ws) => {
    ws.send("welcome")
    plant got = ws.receive()
    while got != none {
        plant m = got ?? websocket.Message("")
        ws.send("you said: {m.data}")
        got = ws.receive()
    }
}))
app.start(8080)

plant ws = websocket.connect("ws://localhost:8080/chat/lobby")
drop(ws.receive())          # welcome
ws.send("hello")
drop(ws.receive())          # you said: hello
ws.close()
```

Each connection runs in a task of its own: the server's task for the
connection runs the handler, and waiting for a message lets the other
tasks run (spec section 12), so a quiet client holds up nobody. Tasks
talk to each other through channels; a chat room keeps a `Channel` per
member, or a list of the members' `WebSocket`s to `send` to.

The module is written in Plumlang (`src/stdlib/plum/websocket.plum`) on
top of `net`, `net.http`, `crypto`, `base64` and `utf8`, with the
byte-level part (reading and writing frames, masking) in C
(`src/stdlib/websocket.c`), and built into the binary.

## Connections

`websocket.connect(url)` and a handler's `ws` are both a `WebSocket`:

| Call | What it does |
|---|---|
| `ws.send(text)` | send a text message; a `ValueError` if `text` isn't UTF-8 |
| `ws.send_bytes(data)` | send a binary message: any bytes, in a `str` |
| `ws.receive(timeout = 0) -> Message?` | the next message, waiting for it (at most `timeout` seconds; 0 is no limit); `none` once the connection is closed |
| `ws.ping(data = "")` | send a ping (at most 125 bytes) |
| `ws.close(code = 1000, reason = "")` | the closing handshake (below) |
| `ws.is_open() -> bool` | no Close sent or received yet, and the connection not dropped |
| `ws.remote() -> str` | the other end, as `"host:port"` |

A `Message` has `data` (a `str`) and `binary` (`good` for a binary
message); it prints as its text, or as `<N bytes>` when binary.

A `WebSocket` also has these fields:

| Field | |
|---|---|
| `max_message`, `max_frame` | the largest message and frame `receive` takes, in bytes (16 MB each by default); they can be changed at any time |
| `close_code`, `close_reason` | once closed: the code and reason the other side sent (1005 when it gave no code, 1006 when the connection dropped without a Close), or the code this side closed with after a protocol error |
| `protocol` | the subprotocol agreed in the handshake, or `""` |
| `request` | on a server, the handshake's `http.Request` (its `params`, `query` and `headers`); `none` on a client |
| `server` | `good` on a server's side |

`receive` answers pings with pongs and skips pongs on the way, and puts
a message sent in fragments back together. Text messages are checked to
be UTF-8. Several tasks may send on one connection at once: each frame
is written whole.

Messages are sent as one frame each; any length up to 1 GB can be sent,
and the other side's limits apply.

### Closing

`ws.close(code, reason)` sends a Close frame, waits up to
`websocket.CLOSE_SECONDS` (5) for the other side's Close, dropping the
messages that arrive meanwhile, then closes the socket. The code is 1000
(normal), 1001 (going away), 1002, 1003, 1007 to 1014, or 3000 to 4999
(for applications); the reason is at most 123 bytes of UTF-8. Anything
else is a `ValueError`. Closing a closed connection does nothing.

When the other side closes, `receive` answers its Close and gives
`none`, with its code in `close_code`. Sending on a closed connection is
a `NetError`.

## The client

```plum
websocket.connect(url, headers = {:}, timeout = 30.0, verify = good, ca_file = "",
                  max_message = websocket.MAX_MESSAGE, max_frame = websocket.MAX_FRAME) -> WebSocket
```

URLs are `ws://host[:port]/path` (port 80) or `wss://host[:port]/path`
(port 443), without a `#fragment`. A `wss://` server's certificate is
checked as [`http.get`](net.http.md#the-client) checks it: against the
system's trusted CAs, or those in `ca_file`, unless `verify` is `bad`.
`timeout` limits the connection and the handshake.

`headers` go with the handshake request: `origin`, cookies, an
`authorization`, or `sec-websocket-protocol` to offer subprotocols
(`"chat.v2, chat.v1"`; the one the server picks is in `ws.protocol`).
They are checked as `net.http` checks headers, before anything is sent: a
name that isn't a token, or a CR, LF or NUL in a value, is a
`ValueError`. The handshake's own headers (`upgrade`, `connection`,
`sec-websocket-key`, `sec-websocket-version`, `sec-websocket-accept`,
`sec-websocket-extensions`) can't be set.

The handshake is refused with a `NetError` unless the server answers
`101 Switching Protocols` with `upgrade: websocket`, `connection:
upgrade` and the right `sec-websocket-accept`, and no extension or
subprotocol that wasn't offered.

## The server

```plum
app.get(pattern, websocket.handler(on_open, max_message = websocket.MAX_MESSAGE,
                                   max_frame = websocket.MAX_FRAME, protocols = []))
```

`websocket.handler` gives a `net.http` handler that checks the handshake
request and answers it with a 101 response; the server then hands the
connection to `on_open(ws)`, in the connection's task. When `on_open`
returns, the connection is closed with 1000; when it throws, with 1011
(and the error is logged, as a handler's is, unless `app.log_errors` is
`bad`).

A request that isn't a WebSocket handshake is answered without calling
`on_open`: one without `upgrade: websocket` (a browser opening the page,
say) with 426 Upgrade Required, a version other than 13 with 426 and
`sec-websocket-version: 13`, and one with no `connection: upgrade` or no
single valid `sec-websocket-key` with 400.

`protocols` lists the subprotocols the server speaks; the first of the
client's offers that is in the list is agreed. No extension (such as
compression) is ever agreed.

To check a request before accepting it (its `origin`, a cookie, a
token), call `websocket.accept(req, on_open, ...)`, which takes the same
arguments as `handler` after the request, from a handler of your own:

```plum
app.get("/live", (req) => {
    if req.header("origin") != "https://example.com" {
        return http.status(403)
    }
    return websocket.accept(req, (ws) => ws.send("hi"))
})
```

Middleware sees the 101 response like any other. `app.handle(req)` gives
it too, without the network. (The connection goes to the response's
`upgrade` field, which the `net.http` server runs after sending a 101.)

## Limits and protocol errors

A frame over `max_frame` is refused with 1009 before its payload is
read, and a message over `max_message` as soon as its frames add up to
more. Anything else the other side must not send
closes the connection with the code RFC 6455 gives, and `receive`
throws a `websocket.ProtocolError` (a `NetError`) whose `code` is that
code:

| Code | When |
|---|---|
| 1002 | an unmasked frame from a client, or a masked one from a server; reserved bits set; an unknown opcode; a control frame that is fragmented or over 125 bytes; a continuation with no message to continue, or a new message before the last one ended; a length not in its shortest form; a Close with a one-byte body or a code that can't be sent |
| 1007 | a text message, or a Close reason, that isn't UTF-8 |
| 1009 | a frame over `max_frame`, or a message over `max_message` |

## Errors

- `NetError`: the server can't be reached, the handshake fails or isn't
  answered with a WebSocket upgrade, the connection drops in the middle
  of a frame, a `receive` timeout runs out (the connection stays open),
  sending on a closed connection, or (`wss://`) the certificate doesn't
  verify.
- `websocket.ProtocolError` (a `NetError`, with a `code`): the other side
  broke the protocol (above).
- `ValueError`: a URL that isn't `ws://` or `wss://host[:port]/path`; a
  header that can't be sent; a text message that isn't UTF-8; a ping
  over 125 bytes; a close code or reason that can't be sent.

The WebAssembly build has no sockets, so `connect` throws a `NetError`
there, as `net` does.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `MAX_MESSAGE` | `MAX_MESSAGE: int = 16777216` | The largest message receive() takes, by default: 16 MB. |
| `MAX_FRAME` | `MAX_FRAME: int = 16777216` | The largest frame receive() takes, by default: 16 MB. |
| `CLOSE_SECONDS` | `CLOSE_SECONDS: float = 5.0` | How long close() waits for the other side's Close, in seconds. |
| `ProtocolError` | `tree ProtocolError : NetError` | The other side broke the protocol: the connection is closed, with `code`. |
| `ProtocolError.code` | `ProtocolError.code: int` | The close code the connection was closed with (1002 for a protocol error, 1009 for a message too big, ...). |
| `Message` | `tree Message` | The message receive() gives: text (UTF-8), or bytes when `binary`. |
| `Message.data` | `Message.data: str` | The message: text, or bytes when `binary`. |
| `Message.binary` | `Message.binary: bool = bad` | Was it sent as a binary message? |
| `Message.to_str` | `Message.to_str() -> str` | The text, or `<N bytes>` for a binary message. |
| `accept_key` | `accept_key(key: str) -> str` | The Sec-WebSocket-Accept answer to a Sec-WebSocket-Key. |
| `WebSocket` | `tree WebSocket` | One WebSocket connection, a client's or a server's. |
| `WebSocket.conn` | `WebSocket.conn: Connection` | The connection underneath. |
| `WebSocket.server` | `WebSocket.server: bool` | This end is the server. |
| `WebSocket.max_message` | `WebSocket.max_message: int = MAX_MESSAGE` | The longest message receive() takes; a longer one closes the connection with 1009. |
| `WebSocket.max_frame` | `WebSocket.max_frame: int = MAX_FRAME` | The longest frame receive() takes; a longer one closes the connection with 1009. |
| `WebSocket.request` | `WebSocket.request: http.Request? = none` | On a server: the handshake request. |
| `WebSocket.protocol` | `WebSocket.protocol: str = ""` | The subprotocol agreed, if any. |
| `WebSocket.close_code` | `WebSocket.close_code: int? = none` | Once closed: the code (1005: none given; 1006: the connection dropped). |
| `WebSocket.close_reason` | `WebSocket.close_reason: str = ""` | Once closed: the reason the other side gave, or "". |
| `WebSocket.send` | `WebSocket.send(text: str)` | Send a text message (UTF-8; a ValueError otherwise). |
| `WebSocket.send_bytes` | `WebSocket.send_bytes(data: str)` | Send a binary message. |
| `WebSocket.ping` | `WebSocket.ping(data: str = "")` | Send a ping (at most 125 bytes); the other side answers with a pong, which receive() takes in passing. |
| `WebSocket.receive` | `WebSocket.receive(timeout: float = 0) -> Message?` | The next message, waiting for it (for at most `timeout` seconds, 0: no limit); none once the connection is closed. Pings are answered and pongs skipped on the way. A ProtocolError if the other side breaks the protocol (the connection is then closed with its code). |
| `WebSocket.close` | `WebSocket.close(code: int = 1000, reason: str = "")` | Close the connection: send a Close with the code (1000 to 1003, 1007 to 1014, or 3000 to 4999) and reason (at most 123 bytes), wait for the other side's Close (up to CLOSE_SECONDS), then close the socket. Messages that arrive meanwhile are dropped. Closing twice does nothing. |
| `WebSocket.is_open` | `WebSocket.is_open() -> bool` | Is the connection open: no Close sent or received, and not dropped? |
| `WebSocket.remote` | `WebSocket.remote() -> str` | The other end, as "host:port". |
| `WebSocket.to_str` | `WebSocket.to_str() -> str` | `WebSocket(host:port)`, with the other end. |
| `connect` | `connect(url: str, headers: map[str, str] = {:}, timeout: float = 30.0, verify: bool = good, ca_file: str = "", max_message: int = MAX_MESSAGE, max_frame: int = MAX_FRAME) -> WebSocket` | Connect to a ws:// or wss:// URL and make the opening handshake. A wss:// server's certificate is checked as http.get checks it. `headers` go with the handshake request (origin, cookies, sec-websocket-protocol to offer subprotocols); the handshake's own headers can't be set. |
| `handler` | `handler(on_open: (WebSocket) -> none, max_message: int = MAX_MESSAGE, max_frame: int = MAX_FRAME, protocols: list[str] = []) -> (http.Request) -> http.Response` | The net.http handler for a WebSocket route: it makes the opening handshake and runs `on_open` with the connection, in the server's task for it; when on_open returns, the connection is closed (1000), and if it throws, closed with 1011. `protocols`: the subprotocols this server speaks, the client's first choice among them is agreed. |
| `accept` | `accept(req: http.Request, on_open: (WebSocket) -> none, max_message: int = MAX_MESSAGE, max_frame: int = MAX_FRAME, protocols: list[str] = []) -> http.Response` | The response to a handshake request: a 101 that hands the connection to on_open, or a 400 or 426 that says what is wrong. |
<!-- reference:end -->
