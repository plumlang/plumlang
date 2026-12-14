# net.http

An HTTP/1.1 server and client, over plain TCP or TLS (HTTPS).
`seed net.http` makes it `http`.

```plum
seed net.http

plant app = http.server()
app.get("/hello/:name", (req) => http.text("Hello, {req.params["name"]}!"))
app.listen(8080)
```

Each connection is served by a task of its own (spec section 12), so a
slow client holds up nobody. The module is written in Plumlang
(`src/stdlib/plum/net_http.plum`) on top of `net`, tasks and `json`, and
built into the binary.

## The server

| Call | What it does |
|---|---|
| `http.server() -> Server` | a server with no routes yet |
| `app.get(pattern, handler)`, `post`, `put`, `patch`, `delete` | a route; `handler` is `(Request) -> Response` |
| `app.route(method, pattern, handler)` | a route for any method |
| `app.use(middleware)` | `(req, next) => ...` runs around every request; call `next(req)` to go on, or return a response yourself |
| `app.static(prefix, dir)` | `GET prefix/a.css` serves `dir/a.css`; `index.html` for a directory; nothing outside `dir` |
| `app.listen(port = 8080, host = "0.0.0.0")` | serve until the program ends |
| `app.start(port = 8080, host = "0.0.0.0") -> int` | serve in the background; the port (0 picks a free one) |
| `app.listen_tls(port, cert_file, key_file, host = "0.0.0.0")` | `listen` over HTTPS, with a certificate chain and private key from PEM files |
| `app.start_tls(port, cert_file, key_file, host = "0.0.0.0") -> int` | `start` over HTTPS |
| `app.stop()` | stop accepting connections |
| `app.handle(req) -> Response` | the response to a request, without any network: for tests. A query in the path (`Request("GET", "/q?a=5")`) is split off into `req.query`, as for a request from the network; entries given in `query` win over the path's |
| `app.log_errors` | print handlers' errors to standard error (default `good`) |

Patterns match whole paths, part by part: `/users/:id/posts/:post`
fills `req.params["id"]` and `req.params["post"]`. A path that matches
no route is 404; one that matches with another method is 405. `HEAD` is
answered by the `GET` route, without the body. An error a handler doesn't
catch becomes a 500 response (and is logged).

Middleware sees every response on its way out, the 500 of a handler's
error too, with the error in the response's `error` field, so a logging
or metrics middleware counts failures:

```plum
app.use((req, next) => {
    plant res = next(req)
    if plant e = res.error {
        drop("{req} failed: {type_of(e)}: {e.message}")
    }
    return res
})
```

An error thrown by a middleware itself is a 500 too, which the middleware
around it doesn't see.

Connections are kept alive between requests (HTTP/1.1), and closed after
30 seconds without one. Over HTTPS, each connection's TLS handshake is made
in its own task (see [net](net.md#tls)). Bodies are limited to 16 MB and requests to 100
headers.

### Request

| Field or method | |
|---|---|
| `method`, `path` | `"GET"`, `"/users/7"` |
| `query` | `map[str, str]` of `?a=1&b=two`, decoded; a key given more than once has its last value |
| `params` | `map[str, str]` from the route pattern |
| `headers` | `map[str, str]`, names in small letters; a header given more than once has its last value |
| `body` | the body as text |
| `remote` | the client, as `"host:port"` |
| `header(name) -> str?` | one header, any case (the last value) |
| `headers_all(name) -> list[str]` | every value of a header, any case, in the order they came; `[]` if there is none |
| `query_all(key) -> list[str]` | every value of a query key: `?tag=a&tag=b` gives `["a", "b"]`; `[]` if there is none |
| `json() -> Json` | the body parsed as JSON (a `ParseError` if it isn't) |

The earlier values of a repeated key or header are kept in the fields
`repeated_query` and `repeated_headers` (`map[str, list[str]]`), which
`query_all` and `headers_all` read; `query` and `headers` keep working as
before.

### Responses

| Call | |
|---|---|
| `http.text(body, status = 200)` | `text/plain` |
| `http.html(body, status = 200)` | `text/html` |
| `http.json(value, status = 200)` | `value` (any `Json`) as `application/json` |
| `http.redirect(to, status = 302)` | a `location` header |
| `http.status(code, message = "")` | just a status, with its reason or `message` as the body |
| `Response(status, body, headers)` | anything else |

A `Response` has `status`, `body`, `headers` and `error` (the `Error?` a
handler didn't catch, for a 500 made by the server; it is never sent), and:

| Method | |
|---|---|
| `header(name) -> str?` | one header, any case (the last value) |
| `headers_all(name) -> list[str]` | every value of a header, in order; `[]` if there is none |
| `with_header(name, value) -> Response` | set a header, replacing every value it had; returns itself, for chaining |
| `add_header(name, value) -> Response` | add a value, keeping the ones the header has; each value is sent as a line of its own |
| `json() -> Json` | the body parsed as JSON |
| `ok() -> bool` | a 2xx status |

It prints as `404 Not Found`. A response that sets several cookies adds
one `set-cookie` header for each:

```plum
app.post("/login", (req) => {
    plant res = http.redirect("/")
    res.add_header("set-cookie", "session=abc123; HttpOnly; Secure")
    res.add_header("set-cookie", "theme=dark")
    return res   # two set-cookie lines
})
```

`headers` holds the last value of each header, and the field
`repeated_headers` the earlier ones of a header added more than once.
Writing `res.headers[name] = value` replaces the last value only;
`with_header` replaces them all, and removing a name from `headers`
removes the header.

### Header checks

A header name must be an HTTP token (letters, digits and
``!#$%&'*+-.^_`|~``), and a value must not hold a carriage return, a line
feed or a NUL character, so text from a user (a redirect target, a file
name, a cookie) can't add headers of its own or split a response in two
(CWE-113). Nothing is removed or replaced silently:

- `with_header` and `add_header` throw a `ValueError` at once.
- A response that has such a header anyway (put in `headers` by hand, or
  made with `http.redirect`) is answered with a 500 and the `ValueError`
  is logged, as for a handler's error; `app.handle` gives that 500 too.
  The middleware doesn't see it.

Encode text before it goes in a header, for example with `url.encode`.

### Switching protocols

A `Response` with status 101 and a function in its `upgrade` field
(`((Connection) -> none)?`) switches the connection to another protocol:
the server sends the response's headers (checked as above, with no
`content-length`), then calls `upgrade(conn)` in the connection's task
and stops reading HTTP requests on it; the connection is closed when the
function returns, and its error is logged like a handler's.
[`websocket.handler`](websocket.md#the-server) is built on it.

## The client

| Call | |
|---|---|
| `http.get(url, headers = {:}, timeout = 30.0, verify = good, ca_file = "") -> Response` | |
| `http.post(url, body, content_type = "text/plain; charset=utf-8", headers = {:}, timeout = 30.0, verify = good, ca_file = "")` | |
| `http.post_json(url, value, headers = {:}, timeout = 30.0, verify = good, ca_file = "")` | `value` (any `Json`) as the JSON body |
| `http.request(method, url, body = "", headers = {:}, timeout = 30.0, verify = good, ca_file = "")` | any method |

URLs are `http://host[:port]/path` (port 80) or `https://host[:port]/path`
(port 443). An `https://` server's certificate is checked against the
system's trusted CAs and the host name, as `net.tls_connect` does:
`ca_file` trusts the CAs in a PEM file instead, and `verify: bad` turns
the check off.

They give the response whatever its status (check `res.ok()` or
`res.status`). Bodies sent with a length, in chunks, or up to the end of
the connection are all read. A header the server sends more than once,
such as `set-cookie`, has every value in `res.headers_all(name)`.

The request is checked before anything is sent: header names and values
as for the server, the method (a token), and the URL, which must not hold
a CR, LF or NUL character, nor a space or tab in its path (write `%20`).
Any of these is a `ValueError`.

```plum
plant res = http.post_json("http://localhost:8080/notes", {"text": "water the plants"})
if res.ok() {
    drop(res.json().get("id").int())
}
```

## Errors

- `NetError`: the server can't be reached, the connection breaks, a time
  limit runs out, the answer isn't HTTP, or (`https://`) the server's
  certificate doesn't verify or the TLS handshake fails.
- `ValueError`: a URL that isn't `http://` or `https://host[:port]/path`,
  or a request or response that can't be sent safely (see
  [Header checks](#header-checks)): a header name that isn't a token, a
  CR, LF or NUL in a header value or the URL, a space in the URL's path,
  or a method that isn't a token.

## Speed

`bench/net/http_load.py` drives `bench/net/http_server.plum` with 8
keep-alive connections (Python clients, one process each; Linux x86_64,
GCC `-O2`): about 127,000 text responses and 112,000 JSON responses a
second, 0.06 to 0.07 ms per request at the median, 0.12 to 0.16 ms at
the 99th percentile. The server is one thread; the Python clients are
the limit at one connection (about 20,000 a second).

## Examples

`examples/http/hello.plum` and `examples/http/rest_api.plum` (a JSON API
storing notes in a file, with an API-key middleware).

## Reference

Entries whose description starts with "Internal" are helpers that the
server and `websocket` use. A program can call them, but they aren't part
of the API: they may change or go in any release. The server's fields
`routes`, `middleware`, `static_prefixes` and `static_dirs` are internal
too; use `route`, `use` and `static` to set them.

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `MAX_HEADERS` | `MAX_HEADERS: int = 100` | The most header lines a request or response may have. |
| `MAX_BODY` | `MAX_BODY: int = 16777216` | The largest body read, in bytes: 16 MB. |
| `IDLE_SECONDS` | `IDLE_SECONDS: float = 30.0` | How long a kept-alive connection waits for its next request, in seconds. |
| `Request` | `tree Request` | A request, as a handler gets it. Make one yourself to test a server with `Server.handle`. |
| `Request.method` | `Request.method: str` | The method in capitals: GET, POST, ... |
| `Request.path` | `Request.path: str` | The path, without its query: /users/7. |
| `Request.query` | `Request.query: map[str, str] = {:}` | The query's keys and values, decoded; a key given more than once: its last value. |
| `Request.params` | `Request.params: map[str, str] = {:}` | The parts the route names: /users/:id gives params["id"]. |
| `Request.headers` | `Request.headers: map[str, str] = {:}` | The headers, by name in small letters; a repeated header: its last value. |
| `Request.body` | `Request.body: str = ""` | The body, as bytes; "" if there is none. |
| `Request.remote` | `Request.remote: str = ""` | The client, as "host:port". |
| `Request.repeated_query` | `Request.repeated_query: map[str, list[str]] = {:}` | The values before the last of each query key given more than once. |
| `Request.repeated_headers` | `Request.repeated_headers: map[str, list[str]] = {:}` | The values before the last of each header given more than once. |
| `Request.header` | `Request.header(name: str) -> str?` | A header's value (its last, if it was given more than once), or none. The name is in any case. |
| `Request.headers_all` | `Request.headers_all(name: str) -> list[str]` | Every value of a header, in order; [] if there is none. |
| `Request.query_all` | `Request.query_all(key: str) -> list[str]` | Every value of a query key (?tag=a&tag=b), in order; [] if there is none. |
| `Request.json` | `Request.json() -> Json` | The body parsed as JSON; a ParseError if it isn't. |
| `Request.to_str` | `Request.to_str() -> str` | The method and the path: GET /users/7. |
| `Response` | `tree Response` | A response: what a handler returns, and what the client gets back. |
| `Response.status` | `Response.status: int = 200` | The status code: 200, 404, ... |
| `Response.body` | `Response.body: str = ""` | The body, as bytes. |
| `Response.headers` | `Response.headers: map[str, str] = {:}` | The headers, by name in small letters; a repeated header: its last value. |
| `Response.error` | `Response.error: Error? = none` | A 500's error that a handler didn't catch; never sent. |
| `Response.repeated_headers` | `Response.repeated_headers: map[str, list[str]] = {:}` | The values before the last of each header given more than once. |
| `Response.upgrade` | `Response.upgrade: ((Connection) -> none)? = none` | A 101 Switching Protocols response's new protocol: the server sends the response, then hands the connection to it (websocket.handler). |
| `Response.header` | `Response.header(name: str) -> str?` | A header's value (its last, if it was given more than once), or none. The name is in any case. |
| `Response.headers_all` | `Response.headers_all(name: str) -> list[str]` | Every value of a header, in order (several set-cookie lines); [] if there is none. |
| `Response.json` | `Response.json() -> Json` | The body parsed as JSON; a ParseError if it isn't. |
| `Response.with_header` | `Response.with_header(name: str, value: str) -> Response` | Set a header, replacing every value it had. |
| `Response.add_header` | `Response.add_header(name: str, value: str) -> Response` | Add a value to a header, keeping the ones it has: each is sent as a line of its own, as set-cookie needs. |
| `Response.ok` | `Response.ok() -> bool` | Is the status 200 to 299? |
| `Response.to_str` | `Response.to_str() -> str` | The status and its reason: 404 Not Found. |
| `reason` | `reason(status: int) -> str` | The reason phrase of a status code: "Not Found" for 404; "Status" for one it doesn't know. |
| `text` | `text(body: str, status: int = 200) -> Response` | A plain text response (text/plain; charset=utf-8). |
| `html` | `html(body: str, status: int = 200) -> Response` | An HTML response (text/html; charset=utf-8). |
| `json` | `json(value: Json, status: int = 200) -> Response` | A JSON response: `value` as JSON text, with content-type application/json. |
| `redirect` | `redirect(to: str, status: int = 302) -> Response` | A redirect to `to`: 302 Found, unless `status` is another. |
| `status` | `status(code: int, message: str = "") -> Response` | A text response with the status `code` and `message`, or the status's reason when there is none: `status(404)`. |
| `all_values` | `all_values(last: map[str, str], earlier: map[str, list[str]], name: str) -> list[str]` | Internal: not part of the API, and it may change in any release. Every value of a name: the earlier ones, then the last. |
| `Fields` | `tree Fields` | Internal: not part of the API, and it may change in any release. Names and their values as they arrive: the last value of each name, and the earlier values of a name given more than once. |
| `Fields.last` | `Fields.last: map[str, str] = {:}` | The last value of each name. |
| `Fields.earlier` | `Fields.earlier: map[str, list[str]] = {:}` | The values before the last of each name given more than once. |
| `Fields.add` | `Fields.add(name: str, value: str)` | Add a value of `name`, keeping the ones it had in `earlier`. |
| `TOKEN_EXTRA` | `` TOKEN_EXTRA: str = "!#$%&'*+-.^_`\|~" `` | Internal: not part of the API, and it may change in any release. The characters besides letters and digits that a token may hold. |
| `is_token` | `is_token(text: str) -> bool` | Is `text` an HTTP token (RFC 9110 5.6.2), as header names and methods are? |
| `breaks_line` | `breaks_line(text: str) -> bool` | Is there a CR, LF or NUL in `text`? Any of them would end a line of the message early, and let the text after it add headers or a body. |
| `check_header` | `check_header(name: str, value: str)` | A ValueError unless `name` is a token and `value` has no CR, LF or NUL. Nothing is stripped: a header that would split the message isn't sent. |
| `check_headers` | `check_headers(headers: map[str, str], repeated: map[str, list[str]])` | Internal: not part of the API, and it may change in any release. `check_header` on every header and every earlier value of a repeated one. |
| `parse_query_fields` | `parse_query_fields(text: str) -> Fields` | Internal: not part of the API, and it may change in any release. "a=1&b=two&a=3" with %XX and + decoded: the last value of each key, and the earlier ones of a key given more than once. |
| `parse_query` | `parse_query(text: str) -> map[str, str]` | "a=1&b=two" as a map, with %XX and + decoded; a key given more than once has its last value. |
| `read_headers` | `read_headers(conn: Connection, timeout: float) -> Fields?` | Internal: not part of the API, and it may change in any release. Header lines up to the empty one; none if the connection ends first. |
| `read_exactly` | `read_exactly(conn: Connection, size: int, timeout: float) -> str` | Internal: not part of the API, and it may change in any release. Exactly `size` bytes of body. |
| `read_chunked` | `read_chunked(conn: Connection, timeout: float) -> str` | Internal: not part of the API, and it may change in any release. A body sent in chunks: each a hex size line, the bytes, and a line break. |
| `read_body` | `read_body(conn: Connection, headers: map[str, str], timeout: float, to_end: bool) -> str` | Internal: not part of the API, and it may change in any release. A message's body from `conn`: chunked, as long as its content-length says, or, with `to_end`, up to the end of the connection. |
| `write_message` | `write_message(conn: Connection, first_line: str, headers: map[str, str], body: str, repeated: map[str, list[str]] = {:}, with_length: bool = good)` | Internal: not part of the API, and it may change in any release. Each header a line, a repeated one a line per value; a ValueError (and nothing sent) if a name or value could split the message. A message without a body (a 101) can leave out its content-length. |
| `Route` | `tree Route` | Internal: not part of the API, and it may change in any release. A route of a server: the method, the pattern split at /, and its handler. |
| `Route.method` | `Route.method: str` | The method in capitals. |
| `Route.parts` | `Route.parts: list[str]` | The pattern's parts: /users/:id is ["", "users", ":id"]. |
| `Route.handler` | `Route.handler: (Request) -> Response` | What answers a request on this route. |
| `match_route` | `match_route(parts: list[str], path: str) -> map[str, str]?` | Internal: not part of the API, and it may change in any release. The pattern /users/:id against /users/7: the params, or none. |
| `content_type` | `content_type(path: str) -> str` | Internal: not part of the API, and it may change in any release. The content type for a file name's extension (text/css for .css), or application/octet-stream. |
| `Server` | `tree Server` | An HTTP server: routes, middleware and static directories. Make one with `server()`. |
| `Server.routes` | `Server.routes: list[Route] = []` | Internal: not part of the API, and it may change in any release. The routes, in the order they were added; the first that matches answers. |
| `Server.middleware` | `Server.middleware: list[(Request, (Request) -> Response) -> Response] = []` | Internal: not part of the API, and it may change in any release. The middleware, in the order `use` added it; the first runs outermost. |
| `Server.static_prefixes` | `Server.static_prefixes: list[str] = []` | Internal: not part of the API, and it may change in any release. The prefixes `static` serves, beside their directories in `static_dirs`. |
| `Server.static_dirs` | `Server.static_dirs: list[str] = []` | Internal: not part of the API, and it may change in any release. The directories `static` serves. |
| `Server.log_errors` | `Server.log_errors: bool = good` | Print handlers' errors to standard error (the default). |
| `Server.listener` | `Server.listener: Listener? = none` | What the server listens on once started; none before. |
| `Server.route` | `Server.route(method: str, pattern: str, handler: (Request) -> Response)` | A route for any method: `pattern` like /users/:id, and the handler that answers it. |
| `Server.get` | `Server.get(pattern: str, handler: (Request) -> Response)` | A GET route (it answers HEAD too, without the body). |
| `Server.post` | `Server.post(pattern: str, handler: (Request) -> Response)` | A POST route. |
| `Server.put` | `Server.put(pattern: str, handler: (Request) -> Response)` | A PUT route. |
| `Server.patch` | `Server.patch(pattern: str, handler: (Request) -> Response)` | A PATCH route. |
| `Server.delete` | `Server.delete(pattern: str, handler: (Request) -> Response)` | A DELETE route. |
| `Server.use` | `Server.use(m: (Request, (Request) -> Response) -> Response)` | use(m): m(req, next) runs around every request; call next(req) to go on. |
| `Server.static` | `Server.static(prefix: str, dir: str)` | static("/files", "public"): GET /files/a.css serves public/a.css. |
| `Server.handle` | `Server.handle(req: Request) -> Response` | The response to a request: middleware, then the routes. A path with "?a=1" has its query split off, as one from the network does. A response with a header that can't be sent (a CR, LF or NUL in a value, or a name that isn't a token) becomes a 500. |
| `Server.dispatch_or_500` | `Server.dispatch_or_500(req: Request) -> Response` | Internal: not part of the API, and it may change in any release. The routes' response; a handler's error is a 500 that the middleware sees, with the error in its `error` field. |
| `Server.failed` | `Server.failed(req: Request, e: Error) -> Response` | Internal: not part of the API, and it may change in any release. The 500 for a handler's error `e`, which it logs when `log_errors` is on. |
| `Server.dispatch` | `Server.dispatch(req: Request) -> Response` | Internal: not part of the API, and it may change in any release. The routes' response, or a static file: 404 if no route matches the path, 405 if one does with another method. |
| `Server.serve_file` | `Server.serve_file(dir: str, rest: str) -> Response` | Internal: not part of the API, and it may change in any release. The file `rest` under `dir` (index.html for a directory), or a 404; nothing outside `dir` is served. |
| `Server.serve` | `Server.serve(conn: Connection)` | Internal: not part of the API, and it may change in any release. Serve one connection: requests one after another while it's kept alive. |
| `Server.switch` | `Server.switch(conn: Connection, req: Request, res: Response, takeover: (Connection) -> none)` | Internal: not part of the API, and it may change in any release. Send a 101 response, then give the connection to the new protocol, which has it until it returns; its error is logged like a handler's. |
| `Server.accept_all` | `Server.accept_all(l: Listener)` | Internal: not part of the API, and it may change in any release. Take connections on l, each served by a task of its own. (Over TLS, the handshake is made in that task, so a slow client holds up nobody.) |
| `Server.run_in_background` | `Server.run_in_background(l: Listener) -> int` | Internal: not part of the API, and it may change in any release. Serve on `l` in a task of its own; the port it listens on. |
| `Server.start` | `Server.start(port: int = 8080, host: str = "0.0.0.0") -> int` | Start serving in the background; the port (0 picks a free one). |
| `Server.start_tls` | `Server.start_tls(port: int, cert_file: str, key_file: str, host: str = "0.0.0.0") -> int` | start, over HTTPS: the certificate chain and private key are PEM files. |
| `Server.listen` | `Server.listen(port: int = 8080, host: str = "0.0.0.0")` | Serve until the program ends. |
| `Server.listen_tls` | `Server.listen_tls(port: int, cert_file: str, key_file: str, host: str = "0.0.0.0")` | listen, over HTTPS. |
| `Server.stop` | `Server.stop()` | Stop taking connections: close the listener. |
| `server` | `server() -> Server` | A server with no routes yet. |
| `io_log` | `io_log(line: str)` | Internal: not part of the API, and it may change in any release. Write a line to standard error. |
| `Url` | `tree Url` | An http:// or https:// URL, taken apart by `parse_url`. |
| `Url.host` | `Url.host: str` | The host name or address. |
| `Url.port` | `Url.port: int` | The port: the one given, else 80, or 443 for https://. |
| `Url.path` | `Url.path: str` | The path and query, / when there is none. |
| `Url.secure` | `Url.secure: bool = bad` | Is it an https:// URL? |
| `parse_url` | `parse_url(url: str) -> Url` | `http://host[:port]/path` or `https://...` taken apart; a ValueError for any other URL, a bad port, or a CR, LF or NUL in it. |
| `request` | `request(method: str, url: str, body: str = "", headers: map[str, str] = {:}, timeout: float = 30.0, verify: bool = good, ca_file: str = "") -> Response` | A request to a server: its response (any status, 404 included). An https:// server's certificate is checked against the system's trusted CAs, or ca_file's, unless verify is bad. |
| `get` | `get(url: str, headers: map[str, str] = {:}, timeout: float = 30.0, verify: bool = good, ca_file: str = "") -> Response` | A GET request: its response. |
| `post` | `post(url: str, body: str, content_type: str = "text/plain; charset=utf-8", headers: map[str, str] = {:}, timeout: float = 30.0, verify: bool = good, ca_file: str = "") -> Response` | A POST request with `body`, sent as `content_type`: its response. |
| `post_json` | `post_json(url: str, value: Json, headers: map[str, str] = {:}, timeout: float = 30.0, verify: bool = good, ca_file: str = "") -> Response` | A POST request with `value` as its JSON body: its response. |
<!-- reference:end -->
