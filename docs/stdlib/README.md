# The standard library

Modules are imported with `seed` (spec section 9.2):

```plum
seed math                  # math.sqrt(2.0)
seed math as m             # m.sqrt(2.0)
seed math { sqrt, PI }     # sqrt(PI)
```

| Module | Contents |
|---|---|
| [`math`](math.md) | constants and functions on numbers, and random numbers |
| [`str`](str.md) | the methods of strings, always available without `seed` |
| [`list`](list.md), [`map`](map.md), [`set`](set.md), [`deque`](deque.md), [`heap`](heap.md), [`counter`](counter.md) | the methods of collections, always available without `seed` |
| [`io`](io.md) | standard input, output and error |
| [`os`](os.md) | the program's arguments, the environment and running commands |
| [`time`](time.md) | clocks, sleeping and dates |
| [`fs`](fs.md) | files and directories; finding files with `glob` and `walk` |
| [`json`](json.md) | parse and produce JSON; [`Json` values](json.value.md) |
| [`Task` and `Channel`](task.methods.md) | waiting for tasks, channels between them (no `seed`) |
| [`net`](net.md) | TCP and UDP sockets, DNS; [`Listener`](net.listener.md), [`Connection`](net.connection.md), [`UdpSocket`](net.udp.md) |
| [`Pointer`](pointer.md) | addresses from C, which foreign functions give and take ([ffi.md](../ffi.md); no `seed`) |
| [`net.http`](net.http.md) | an HTTP/1.1 server and client, written in Plumlang |
| [`hash`](hash.md) | cryptographic digests: SHA-256 |
| [`path`](path.md) | file paths as text: join them, take them apart |
| [`base64`](base64.md) | bytes as Base64 text (RFC 4648) and back |
| [`hex`](hex.md) | bytes as hexadecimal text and back |
| [`utf8`](utf8.md) | characters as code points; checking and repairing UTF-8 |
| [`csv`](csv.md) | read and write comma-separated values (RFC 4180) |
| [`uuid`](uuid.md) | unique identifiers: random (v4) and time-ordered (v7) |
| [`semver`](semver.md) | semantic versions and the version ranges of `plum.toml` |
| [`url`](url.md) | parse, build and resolve URLs; percent-encoding and query strings |
| [`toml`](toml.md) | read and write TOML 1.0 configuration files |
| [`random`](random.md) | random numbers, choices and shuffles, and secure random numbers |
| [`regex`](regex.md) | regular expressions, matched in linear time: search, replace, split |
| [`datetime`](datetime.md) | dates, times, time zones and durations; ISO 8601, written in Plumlang |
| [`process`](process.md) | run programs with arguments and no shell: output, input, timeouts, streaming; written in Plumlang |
| [`terminal`](terminal.md) | colours, styles, size, prompts, a progress bar and a spinner |
| [`text`](text.md) | formatting text: wrap, indent, truncate by terminal width; snake_case, camelCase and more |
| [`test`](test.md) | helpers for the tests `plum test` runs, written in Plumlang |
| [`crypto`](crypto.md) | hashes (SHA-2, SHA-3), HMAC, PBKDF2 and HKDF, secure random bytes, authenticated encryption |
| [`diff`](diff.md) | line diffs (Myers), unified diffs and a similarity ratio |
| [`stats`](stats.md) | averages, spread and percentiles of lists of numbers |
| [`dotenv`](dotenv.md) | read .env files into a map or the environment |
| [`ini`](ini.md) | read and write INI configuration files |
| [`compress`](compress.md) | gzip, zlib and DEFLATE compression, in memory and file to file, with a limit against decompression bombs |
| [`archive`](archive.md) | tar, tar.gz and zip archives in memory and as files, unpacked only after every entry is checked as safe |
| [`bigint`](bigint.md) | integers of any size: arithmetic, `pow`, `mod_pow`, `gcd`, text in bases 2 to 36; written in Plumlang |
| [`log`](log.md) | levelled messages on standard error, written in Plumlang |
| [`cli`](cli.md) | command-line flags, options, positionals, subcommands and `--help`, written in Plumlang |
| [`decimal`](decimal.md) | exact decimal numbers for money: rounding modes, `quantize`, division to places; written in Plumlang |
| [`html`](html.md) | escape text for HTML; unescape every named and numeric character reference |
| [`mime`](mime.md) | media types and file extensions; multipart/form-data bodies |
| [`yaml`](yaml.md) | read and write YAML: a safe subset of YAML 1.2 into maps and lists |
| [`xml`](xml.md) | read and write XML 1.0 with namespaces, safely: no DTDs, no entity expansion |
| [`markdown`](markdown.md) | CommonMark text as HTML, safe for untrusted text by default |
| [`template`](template.md) | text and HTML from templates: values, loops, conditions and includes, HTML-escaped |
| [`websocket`](websocket.md) | WebSocket clients and servers (RFC 6455), on `net.http`, written in Plumlang |
| [`sqlite`](sqlite.md) | SQL databases in a file or in memory, with SQLite built in: parameters, transactions, prepared statements |

`plum stdlib` lists every module's functions with their signatures, and
`plum stdlib math` one module's (`plum stdlib list` the methods of lists). The reference table on each page is
generated from the same list (`make stdlib-doc`), and `make test` fails if
a page falls behind.

In signatures, `num` means an `int` or a `float`: a `num` result is an
`int` when every `num` argument is an `int`. A parameter written with
`= default` can be left out.

Errors that the functions throw are listed with each module.

To add a module, see [writing a module](writing-a-module.md).
