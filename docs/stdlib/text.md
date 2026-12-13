# text

Formatting text for people: wrap it to a width, indent and dedent it,
cut it short with an ellipsis, and change the case of names between
`snake_case`, `kebab-case`, `camelCase`, `PascalCase` and `Title Case`.

```plum
seed text

for line in text.wrap("The quick brown fox jumps over the lazy dog", 10) {
    drop(line)                                # The quick / brown fox / jumps over / ...
}
drop(text.indent("one\ntwo", "> "))           # > one / > two
drop(text.dedent("    a\n      b\n    c"))      # a /   b / c
drop(text.truncate("Hello, world", 8))        # Hello, …
drop(text.width("你好"), len("你好"))          # 4 2
drop(text.snake_case("parseHTTPRequest"))     # parse_http_request
drop(text.camel_case("user_id"), text.title_case("user-id"))  # userId User Id
```

## Widths

Widths are the columns text takes in a terminal, not its characters:
`text.width("你好")` is 4. East Asian wide and fullwidth characters and
emoji take two columns, combining marks (the accent in `e` + U+0301) and
zero-width characters none, control characters (a tab among them) none,
and the rest one. `wrap` and `truncate` count this way, so a table of
Chinese or Japanese text lines up.

## Wrapping, indenting, cutting

- `wrap` breaks each line of the text at spaces so that no line is wider
  than `width`, and gives the lines as a list. Runs of spaces become one,
  a blank line stays (as `""`), and `wrap("")` is `[]`. A word wider than
  a whole line is broken where it must; a character wider than the width
  gets a line of its own.
- `indent` puts `prefix` before every line that isn't blank (only spaces
  and tabs), and keeps the line ends as they are (`\n` or `\r\n`).
- `dedent` takes off the spaces and tabs that every non-blank line
  starts with, so a block written indented in the source comes out flush
  left; blank lines become empty. Spaces and tabs are different: a line
  starting with a tab and one starting with spaces share no margin.
- `truncate` keeps text that fits in `width` columns as it is. Longer
  text is cut so that it and the ellipsis (`…` unless you give another)
  fit; a combining mark stays with its letter.

## Case

The case functions split the text into words, then join them in the new
style. A word is a run of letters and digits; anything else (spaces,
`_`, `-`, punctuation) separates words and is dropped. A word also ends
where a lowercase letter or a digit meets an uppercase one (`fooBar`,
`v2Beta`), and where a run of capitals meets a capitalized word
(`HTTPRequest` is `HTTP` and `Request`). Digits stay with the word before
them.

| | `"parseHTTPRequest"` | `"Hello world"` | `"user_id2"` |
|---|---|---|---|
| `snake_case` | `parse_http_request` | `hello_world` | `user_id2` |
| `kebab_case` | `parse-http-request` | `hello-world` | `user-id2` |
| `camel_case` | `parseHttpRequest` | `helloWorld` | `userId2` |
| `pascal_case` | `ParseHttpRequest` | `HelloWorld` | `UserId2` |
| `title_case` | `Parse Http Request` | `Hello World` | `User Id2` |

Letters outside ASCII change case too: `text.camel_case("привет_мир")` is
`приветМир`, `text.snake_case("ÉcoleNormale")` is `école_normale`. Case
mapping is one character to one (so `ß` stays `ß`) and covers Latin,
Greek, Cyrillic, Armenian, Georgian and fullwidth letters; letters of
scripts without case are kept as they are.

## Errors

- `ValueError` from `wrap` for a width below 1.
- `ValueError` from `truncate` for a negative width, or an ellipsis
  wider than the width (when the text has to be cut).
- `ValueError` for a result longer than a `str` can hold.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `wrap` | `wrap(text: str, width: int) -> list[str]` | the text as lines of at most width columns, broken at spaces |
| `indent` | `indent(text: str, prefix: str) -> str` | prefix put before every line that isn't blank |
| `dedent` | `dedent(text: str) -> str` | the spaces and tabs that every non-blank line starts with, taken off |
| `truncate` | `truncate(text: str, width: int, ellipsis: str = "…") -> str` | the text cut to at most width columns, ending with the ellipsis if it was cut |
| `width` | `width(text: str) -> int` | the columns the text takes in a terminal: 2 for wide characters, 0 for combining marks |
| `snake_case` | `snake_case(text: str) -> str` | "parseHTTPRequest" gives "parse_http_request" |
| `kebab_case` | `kebab_case(text: str) -> str` | "parseHTTPRequest" gives "parse-http-request" |
| `camel_case` | `camel_case(text: str) -> str` | "parse_http_request" gives "parseHttpRequest" |
| `pascal_case` | `pascal_case(text: str) -> str` | "parse_http_request" gives "ParseHttpRequest" |
| `title_case` | `title_case(text: str) -> str` | "parse_http_request" gives "Parse Http Request" |
<!-- reference:end -->
