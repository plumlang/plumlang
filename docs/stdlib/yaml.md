# yaml

Read and write [YAML](https://yaml.org/spec/1.2.2/), the format of CI
workflows, Kubernetes manifests and the front matter of documents. `yaml`
reads a safe subset of YAML 1.2 into the same `Json` values `json.parse`
gives, and writes them back in block style.

```plum
seed yaml
seed fs

plant workflow = yaml.parse(fs.read(".github/workflows/ci.yml"))
for name in workflow.get("jobs").keys() {
    drop(name, workflow.get("jobs").get(name).get("runs-on"))
}

drop(yaml.stringify({"name": "notes", "ports": [8080, 8443]}))
# name: notes
# ports:
#   - 8080
#   - 8443
```

## Reading

`parse` reads one document and `parse_all` every document of a stream
(documents are split by `---` and may end with `...`). Empty text, or a
document with nothing in it, is null. `parse` throws a `ParseError` when
the text holds a second document.

| YAML | Plumlang |
|---|---|
| mapping (block or `{flow}`) | `map[str, Json]`, keys in the order they came |
| sequence (block or `[flow]`) | `list[Json]` |
| `null`, `Null`, `NULL`, `~`, nothing | null (`none`) |
| `true`, `True`, `TRUE`, `false`, `False`, `FALSE` | `bool` |
| integer: `12`, `-3`, `+5`, `0x1F`, `0o17` | `int` (a decimal too large for 64 bits is a `float`, as in `json.parse`) |
| float: `1.5`, `.5`, `1e3`, `.inf`, `-.inf`, `.nan` | `float` |
| any other plain scalar, and every quoted or block scalar | `str` |

Plain scalars resolve by the YAML 1.2 core schema. YAML 1.1's extra
booleans aren't: `yes`, `no`, `on` and `off` are strings, so `country: NO`
stays `"NO"`. Dates are strings too. Quote a value to keep it a string:
`version: "1.10"`.

A mapping's keys are text, as written: `1: one` has the key `"1"`, and
`true: yes` the key `"true"`. A key that is null, a list or a map is a
`ParseError`, since a map's keys are `str` (YAML allows them; JSON and
Plumlang maps don't). A key repeated in one mapping is a `ParseError`,
as the YAML specification says.

### What is read

- Block mappings and sequences, including a list at its key's own
  indentation (`key:` then `- item` lines) and compact nesting
  (`- - a`, `- key: value`).
- Explicit keys (`? key` then `: value`).
- Flow collections, nested and over several lines: `[a, b]`,
  `{a: 1, b}`, pairs in a list (`[a: 1]` is a list holding the map
  `{"a": 1}`), JSON itself (`{"a":1}`).
- Plain scalars over several lines (folded into one with spaces),
  single-quoted (`''` is a quote) and double-quoted scalars with every
  YAML escape (`\n \t \\ \" \x41 é \U0001F351 \0 \e \N \_ \L \P`,
  and `\` at the end of a line).
- Literal (`|`) and folded (`>`) block scalars, with chomping (`|-`
  strips the last line break, `|+` keeps every one) and an indentation
  indicator (`|2`).
- Comments, `%YAML` directives, a byte-order mark, and CRLF line breaks.
- Anchors and aliases (`&name` and `*name`). An alias is the anchored
  value itself, shared, not a copy.
- Merge keys: `<<: *defaults` (or a list of mappings) adds the keys of
  those mappings that the mapping doesn't set itself.
- The standard tags `!!str`, `!!int`, `!!float`, `!!bool`, `!!null`,
  `!!seq` and `!!map` (also as `!<tag:yaml.org,2002:str>`), and `!`. A
  tag says how to read a scalar (`!!str 42` is `"42"`, `!!int "42"` is
  `42`) and is checked: `!!int abc` is a `ParseError`.

### What isn't

YAML can describe objects to construct (`!!python/object`, `!Ref`,
`!!binary`, `!!set`, `!!omap`); a safe reader must not make them. `yaml`
makes nothing but the values above: **any other tag is a `ParseError`**,
and so is a `%TAG` directive. Keys that are collections or null aren't
read (see above).

### Limits

- **Aliases may repeat at most 1,000,000 values and 16 MB of text** in
  one call. A "billion laughs" document, whose anchors each repeat the
  one before many times, is a `ParseError` at the alias that passes the
  limit, rather than a value too large to print or write.
- Collections nest at most 512 deep.

### Front matter

A Markdown page's front matter is the YAML between its first two `---`
lines. Take it out and read it:

```plum
seed yaml
seed fs

plant page = fs.read("post.md")         # starts with "---\n"
plant end = page.find("\n---\n") ?? 0
plant meta = yaml.parse(page[4..end + 1])
plant body = page[end + 5..len(page)]
drop(meta.get("title"))
```

### The yaml-test-suite

`tools/yaml-test-suite/run.py` runs `parse_all` over the
[yaml-test-suite](https://github.com/yaml/yaml-test-suite) (its data
release of 2022-01-17). Every case that has an expected JSON value (279)
must give it, and every invalid case (94) must be a `ParseError`. All of
them pass but 17 that use tags other than the standard ones (`!foo`,
`!!set`, `%TAG`), which `yaml` refuses on purpose. Cases with no JSON
form (keys that are collections or null) aren't run.

## Writing

`stringify` writes a value as one YAML document in block style, two
spaces to a level, ending with a line break:

- maps as `key: value` lines and lists as `- item` lines; a map or list
  inside a list starts on the item's line (`- name: x`); empty ones are
  `{}` and `[]`;
- null as `null`, bools as `true` and `false`, floats with a `.` or an
  exponent (`2.0`), and `.inf`, `-.inf`, `.nan`;
- strings plain when they would read back as the same string, as a
  literal block (`|`) when they have several lines, and else
  double-quoted with escapes. So `"true"`, `"12"`, `""`, `"a: b"` and
  `" padded"` are quoted.

`yaml.parse(yaml.stringify(v)) == v` for every value `stringify` takes
(a `.nan` reads back as a NaN, which equals nothing).

## Errors

- `ParseError` from `parse` and `parse_all`, with the line and column,
  like `yaml.parse: line 3, column 3: this line is indented more than
  the keys of its mapping`. Every malformed document is one, and so is
  everything left out above: other tags, a key that isn't a scalar, a
  repeated key, an alias without its anchor, too many repeated values,
  nesting past 512, a tab used to indent, text that isn't UTF-8 or holds
  control characters.
- `ValueError` from `stringify` for a map with keys that aren't `str`,
  a string that isn't valid UTF-8, nesting past 512, or a value with no
  YAML form (a function, a tree object).

In the browser build `yaml` works the same; only reading the files is up
to the page.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `parse` | `parse(text: str) -> Json` | one YAML document as a Json value (none for empty text); a ParseError says where it went wrong |
| `parse_all` | `parse_all(text: str) -> list[Json]` | every document of a YAML stream (documents split by ---), as a list |
| `stringify` | `stringify(value: Json) -> str` | a value as a YAML document in block style, which parse reads back as the same value |
<!-- reference:end -->
