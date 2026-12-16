# API documentation: `plum doc`

`plum doc` makes API documentation of a package or a file from its doc
comments: a static HTML site, a Markdown page per module, one JSON
file, or a Markdown reference table per module. With `--test` it runs the examples in the doc comments instead.

```
plum doc                           # the package here: HTML in doc/
plum doc ../money                  # another package: HTML in ../money/doc/
plum doc shapes.plum               # one file: HTML in ./doc/
plum doc --format md               # a Markdown page per module, for GitHub
plum doc --format json             # doc/doc.json, for the website and Orchard
plum doc --format table            # a Markdown reference table per module
plum doc --format json --out -     # the JSON on standard output
plum doc --out site/api            # anywhere else
plum doc --test                    # run the ```plum examples of the doc comments
plum doc --stdlib                  # the standard library, as `plum stdlib` lists it
```

Nothing is type-checked: `plum doc` lexes and parses each file, so a
package can be documented while it doesn't compile yet. A file with
syntax errors is reported, as by `plum check`, and nothing is written.

## Doc comments

A doc comment is a run of `##` lines directly above a declaration, with
no blank line between (spec section 2.2). The text after each `##` and
one space is Markdown. A file's first `##` lines document the module,
unless they sit right above a declaration.

```plum
## Pots and the plants in them.
##
## ```plum
## seed garden
## drop(garden.Pot("Basil").describe())
## ```

## A pot with a plant in it.
tree Pot {
    ## What grows in it.
    name: str
    ## Litres of soil.
    litres: float = 2.0

    ## A line for the label, like `Basil: 2.0 l`.
    branch describe() -> str => "{self.name}: {self.litres} l"
}
```

What is documented: every `branch`, `tree`, `trait`, `kind` and `root` at
the top of a file, and the fields and methods of trees and traits and the
cases of kinds, with their doc comments. Names starting with `_` are
private (spec 9.4) and left out, as are `plant` variables. A tree's
`init` is shown as its constructor, `Pot(name: str)`.

`plum doc` warns about a doc comment that documents nothing (W0201): one
with a blank line between it and the declaration, one above a `plant` or
a `seed`, one at the end of a file. And about a code block a doc comment
opens and never closes (W0202). A `##` line inside a function's body is
an ordinary comment, so it isn't warned about. The warnings don't stop
the documentation from being written.

## What a package's documentation holds

For a directory with a `plum.toml`, every `.plum` file is a module:
the `lib` file by the package's name (`seed money`), and the others by
their paths (`palette/dark.plum` is `money.palette.dark`), as `seed`
finds them. Left out are test files (`NAME_test.plum`), the `entry` file
when it isn't the `lib` (it's the program), files and directories whose
names start with `.` or `_`, and the `tests` and `examples` directories at
the top. The index page shows the package's name, version, description,
license and repository from `plum.toml`.

## HTML

`doc/index.html` lists the modules and everything in them with the first
sentence of each doc comment, and `doc/MODULE.html` is a module's page:
its doc comment, then its types (trees, traits and kinds, each with its
members), functions and constants, in the order they are written.
Signatures are shown as written in the source, on one line. The types
named in a signature link to their documentation, and so does a code
span in a doc comment that names an item: `` `Pot` ``, `` `Pot.describe` ``,
`` `money.of` ``, or in a tree's docs one of its own members, `` `name` ``.

The pages need nothing else: no stylesheet, font, or script from
anywhere, and they follow the reader's light or dark setting. The index
page has a search box, the only script: it filters an index of every
item inlined in the page. Without JavaScript the box is hidden and the
index lists everything instead.

### The Markdown that's understood

Doc comments are rendered with a small, safe subset of Markdown:

| | |
|---|---|
| Paragraphs | separated by a blank `##` line |
| Code | `` `code` `` spans, and blocks fenced with ```` ``` ```` (`plum` marks Plumlang) |
| Emphasis | `*emphasis*` and `**strong**` |
| Links | `[text](https://...)` and `<https://...>` |
| Lists | lines starting `- `, `* `, `+ ` or `1. ` |
| Headings | `# Heading`: placed under the item's own heading |
| Quotes | lines starting `> ` |

Everything else is text: HTML in a doc comment is shown as written, never
run, and a link keeps its address only for `http`, `https`, `mailto` and
relative addresses (`[x](javascript:...)` is just "x"). Tables, images
and nested lists aren't supported.

## Markdown

`--format md` writes `index.md`, a table of the modules, and `MODULE.md`
for each: the doc comments as written (their headings moved under the
page's, a code block left open closed, and `<` before a tag written
`&lt;`), with each item's signature in a `plum` code block. GitHub shows
them as they are.

## Tables

`--format table` writes `MODULE.md` for each module (and no index): one
Markdown table of its items, to put under a heading of a page written by
hand, as the pages in `docs/stdlib/` do. There is no title and no module
doc comment. Each row is an item, in the order they are written, with
the members of a tree, trait or kind after it: its name (`Pot.describe`),
its signature in a code span (`tree Pot : Waterable`,
`Pot.describe() -> str`, `Pot(name: str)` for a constructor), and the
first paragraph of its doc comment on one line. A doc comment that says
more than its first paragraph follows the table in full, under a
`### Pot` heading. A `|` is written `\|`, so it stays in its cell.

```markdown
| Name | Signature | What it does |
|---|---|---|
| `Pot` | `tree Pot : Waterable` | A pot with a plant in it. |
| `Pot.describe` | `Pot.describe() -> str` | A line for the label, like `Basil: 2.0 l`. |
```

## JSON

`--format json` writes `doc.json` (or, with `--out -`, standard output):

```json
{
  "format": 1,
  "package": {"name": "money", "version": "1.0.0", "description": "...",
              "license": "Apache-2.0", "repository": "https://..."},
  "modules": [
    {
      "name": "money", "file": "money.plum",
      "summary": "...", "doc": "...",
      "items": [
        {
          "kind": "tree", "name": "Money", "id": "Money",
          "signature": "Money", "declaration": "tree Money", "line": 40,
          "summary": "An amount of money.", "doc": "An amount of money. ...",
          "members": [ ... ]
        }
      ]
    }
  ]
}
```

`kind` is one of `function`, `tree`, `trait`, `kind`, `constant`,
`field`, `method` and `case`. `id` names an item within its module
(`Money.add` for a method) and is its anchor in the HTML page. `doc` is
the doc comment's Markdown as written, and `summary` its first sentence;
both are `null` without one. For a single file the package's fields
other than `name` are `null`. `format` changes only when a field changes
meaning or goes away.

## Examples: `plum doc --test`

`plum doc --test` runs every ```` ```plum ```` block in the doc comments,
each as a program of its own, as `plum test` runs a test. An example
passes when it runs to the end without an error. When an ```` ```output ````
block follows it (with only blank lines between), it must also print
exactly that:

```plum
## How acid or alkaline soil with pH `value` is, in words.
##
## ```plum
## seed garden.soil { reading }
## drop(reading(6.5))
## ```
##
## ```output
## slightly acidic
## ```
branch reading(value: float) -> str {
    # ...
}
```

An example seeds the package by its name, `seed money` or
`seed money.palette.dark`, as its users will; `plum doc --test` turns
that into the package's own file. Line numbers in an example's errors are
those of the file the doc comment is in.

| Fence | |
|---|---|
| ```` ```plum ```` | run it |
| ```` ```plum no_run ```` | check it, but don't run it: a server, a loop that never ends, a file it would write |
| ```` ```plum ignore ```` | skip it |
| any other | not an example |

Examples run in the current directory, with its files, network and
environment; an example that changes things should be `no_run`.

```
garden.plum
  ok   line 6     garden
  ok   line 107   pots
soil.plum
  FAIL line 21    reading
    expected:
      neutral
    printed:
      alkaline

2 passed, 1 failed
```

The exit code is 1 when an example failed, as for `plum test`.

## The standard library

`plum doc --stdlib` documents the standard library in the same formats
(in `./doc` by default): every module `plum stdlib` lists, with the
functions and constants of the modules written in C and their one line
of description, the methods of `str`, `list`, `map`, `set` and the other
collections, and the modules written in Plumlang (`net.http`, `datetime`,
`test` and the others) from their doc comments. The Reference section of
each page in `docs/stdlib/` is `plum doc --stdlib --format table`'s table
for its module, between `<!-- reference:begin -->` and
`<!-- reference:end -->`; the prose above it is written by hand.
`make stdlib-doc` (`tools/stdlib-docs.sh`) rewrites the tables, and
`make test` fails when a page is out of date or has no markers.

## Exit codes

0 done (also with warnings); 1 a file has syntax errors, or an example
failed; 2 wrong usage; 3 a path that can't be read, a directory without a
`plum.toml`, or output that can't be written.
