# dotenv

Read `.env` files, the `NAME=value` lines that services keep their
settings and secrets in, into the environment or into a map.

```plum
seed dotenv
seed os

dotenv.load()                          # .env in the working directory
plant url = os.env("DATABASE_URL") ?? "sqlite://local.db"

plant env = dotenv.parse(r"""
    # the database
    export DB_HOST=localhost
    DB_PORT = 5432          # the port
    GREETING="Hello\nworld"
    RAW='as $written'
    """)
drop(env["DB_PORT"])                   # 5432
drop(env["GREETING"])                  # Hello, then world on a line of its own
```

`load(path = ".env")` reads the file, sets each variable in the
environment of the program (and of the commands it runs with `os.run`),
and gives the map it read. A variable that is already set keeps its
value, so the real environment wins over the file; `override: good`
lets the file win. `parse(text)` only gives the map.

## The format

- A line is blank, a comment starting with `#`, or `NAME=value`, with
  spaces allowed around the `=`. `export ` in front of the name is
  allowed and ignored, so the file can also be `source`d by a shell.
- A name starts with a letter or `_` and goes on with letters, digits,
  `_` and `.`.
- A bare value is trimmed, and ends at a `#` that follows a space or a
  tab: `A=1 # one` is `1`, `HASH=a#b` is `a#b`. `A=` is the empty value.
- A value in single quotes is exactly what is written, `\` and `$`
  included.
- A value in double quotes understands `\n`, `\t`, `\r`, `\"`, `\\` and
  `\$`; any other backslash stays as it is.
- Quoted values may span lines. After the closing quote only a `#`
  comment may follow.
- `\r\n` line ends and a byte-order mark at the start are fine. When a
  name comes twice, the later value wins.

### Expansion

`$NAME` and `${NAME}` are kept as written unless `expand: good` is given,
since text read from a file shouldn't change by surprise. With it, both
are replaced, in bare and double-quoted values but not single-quoted
ones, by the value of a name earlier in the file, else the environment's,
else nothing. `\$` in double quotes is a `$` that is never replaced.

```plum
seed dotenv

plant env = dotenv.parse(r"""
    HOST=localhost
    URL=http://${HOST}:8080
    """, expand: good)
drop(env["URL"])                       # http://localhost:8080
```

In Plumlang source, write `.env` text with `${...}` in a raw string,
`r"..."` or `r"""..."""`, so `{...}` isn't interpolation.

## Platforms

On Windows an empty value removes the variable instead of setting it to
`""` (the C runtime keeps no empty variables), so `os.env` gives `none`
for it. In the browser build (`make wasm`) there are no files, so `load`
throws an `IOError`; `parse` works everywhere.

## Errors

- `ParseError`, with the line: a line that isn't `NAME=value`, a name
  with other characters, a quote that is never closed (with the line it
  opened on), and text after a closing quote, like
  `dotenv.parse: line 2: expected NAME=value; there is no '=' after the name`.
- `IOError` from `load`: a file that can't be read, a directory, an empty
  path; or a variable the system refused to set.
- `ValueError` from `load`: a value holding a zero byte, which no
  environment variable can.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `parse` | `parse(text: str, expand: bool = bad) -> map[str, str]` | the NAME=value lines of .env text as a map; with expand, $NAME and ${NAME} are replaced |
| `load` | `load(path: str = ".env", override: bool = bad, expand: bool = bad) -> map[str, str]` | read a .env file into the environment (keeping variables already set, unless override) and give its map |
<!-- reference:end -->
