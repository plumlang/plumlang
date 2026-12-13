# ini

Read and write INI files, the `[section]` and `key = value` configuration
files of many tools, as a map of sections, each a map of keys to values.

```plum
seed ini
seed fs

plant config = ini.parse("""
    ; the app
    name = notes

    [server]
    host = example.com
    port: 8080
    """)
drop(config["server"]["port"])        # 8080
drop(config[""]["name"])               # notes: keys before any [section]
plant port = int(config["server"].get("port") ?? "80")

config["server"]["port"] = "9090"
drop(ini.stringify(config))
# name = notes
#
# [server]
# host = example.com
# port = 9090
```

Every value is text; convert with `int()`, `float()` or a comparison as
needed. To read or write a file, use `fs.read` and `fs.write`.

## Reading

- A line is blank, a comment starting with `;` or `#`, a `[section]`, or
  `key = value`. The first `=` or `:` separates the key from the value,
  and both are trimmed: `url = http://a:8080/` has the value
  `http://a:8080/`.
- The value is the rest of the line, as written: quotes are not taken
  off, and a `;` or `#` after it is part of it, since INI dialects
  disagree on both. Put comments on lines of their own.
- Keys before the first section are in the section `""`, which is only
  there when it has keys.
- Section names are trimmed and may hold spaces and dots
  (`[paths.data]` is the section `paths.data`, not a nested one). Names
  are kept as written, so `[A]` and `[a]` are two sections.
- A section that comes twice is one section; a key that comes twice
  keeps its later value. A section with no keys is an empty map.
- Lines end with `\n` or `\r\n`, and a byte-order mark at the start is
  skipped. There are no continuation lines.

## Writing

`stringify` writes the section `""` first, without a header, then each
other section as `[name]` after a blank line, with its keys as
`key = value`. What it writes reads back the same:
`ini.parse(ini.stringify(doc)) == doc`, except that an empty section
`""` isn't written at all. Anything that wouldn't read back the same is a
`ValueError` instead.

## Errors

- `ParseError` from `parse`, with the line: a `[` without its `]`, a
  section with no name, a line that isn't `key = value`, an empty key,
  like `ini.parse: line 3: expected key = value, or a [section]`.
- `ValueError` from `stringify`: a section name with `]`, a line break,
  or a space at either end; a key that is empty, holds `=`, `:` or a line
  break, starts with `[`, `;` or `#`, or has a space at either end; a
  value with a line break or a space at either end.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `parse` | `parse(text: str) -> map[str, map[str, str]]` | INI text as a map of sections, each a map of keys to values; keys before any [section] are in the section "" |
| `stringify` | `stringify(sections: map[str, map[str, str]]) -> str` | sections as INI text: the section "" first without a header, then each [section] |
<!-- reference:end -->
