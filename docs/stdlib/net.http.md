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
