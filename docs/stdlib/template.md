# template

Make web pages, emails, configuration files and code from templates and
data. The syntax is small: values, `if`, `for` and `include`, with
nothing in a template that can run code. Output is HTML-escaped by default,
and a template is checked whole before anything is rendered, so a mistake
in it is an error naming its file and line.

```plum
seed template

plant pages = template.load("templates")   # every file in templates/, checked
plant html = template.render(pages, "index.html", {
    "title": "Plants",
    "plants": [{"name": "Plum tree", "tags": ["fruit"]}, {"name": "Fern & moss", "tags": []}],
})

drop(template.render_text(r"Hello, {{ name }}!", {"name": "<Ada>"}))
# Hello, &lt;Ada&gt;!
```

with `templates/index.html`:

```html
{% include "top.html" %}
<h1>{{ title }}</h1>
<ul>
{% for plant in plants %}
  <li>{{ plant.name }}{% if plant.tags %} ({{ plant.tags | join(", ") }}){% end %}</li>
{% else %}
  <li>No plants.</li>
{% end %}
</ul>
```

`examples/http/pages.plum` serves pages like this one with `net.http`.

In Plumlang source, `{` starts an interpolation, so a template written
in the program goes in a raw string: `r"{{ name }}"` or `r"""..."""`.

## Functions

- `load(dir)` reads every file under the directory `dir`, in its
  subdirectories too, into a map from each file's path in `dir`
  (`"index.html"`, `"emails/footer.txt"`) to its text. Names starting
  with `.` are skipped. Every template is checked, and so is every
  `include` in it, before `load` returns.
- `check(templates)` does the same checks for a map of templates made in
  the program.
- `render(templates, name, data)` renders the template called `name`;
  its includes come from the same map.
- `render_text(text, data)` renders one template given as text (it can't
  include others).

`data` is a `Json` value or a map with `str` keys (`map[str, str]`,
`map[str, Json]`, ...); its keys are the names a template reads. Both
render functions take `html: bad` to turn escaping off, for text that
isn't HTML (emails, configuration, code).

## Templates

| Write | For |
|---|---|
| `{{ expr }}` | the value of `expr` |
| `{% if expr %}` ... `{% elif expr %}` ... `{% else %}` ... `{% end %}` | a condition |
| `{% for x in expr %}` ... `{% else %}` ... `{% end %}` | each item of a list, or each key of a map; the `else` part when there are none |
| `{% for key, value in expr %}` ... `{% end %}` | each entry of a map, in order |
| `{% include "name" %}` | another template of the same map, with the same names |
| `{# ... #}` | a comment |

Every block ends with `{% end %}`. Inside a `for`, `loop.index` (from
1), `loop.index0` (from 0), `loop.first`, `loop.last` and `loop.length`
tell where the loop is; a loop's names end with it.

Expressions read the data and change nothing:

- names (`title`), fields (`user.name`), list items (`items.0`,
  `items[i]`) and keys (`user["name"]`);
- `str` (`"..."` or `'...'`, with `\n \t \r \\ \" \' \{ \}`), `int` and
  `float` literals, and `good`, `bad` and `none`;
- `==`, `!=`, `<`, `<=`, `>`, `>=` (numbers with numbers, `str` with
  `str`), `in` and `not in` (an item of a list, a key of a map, a part of
  a `str`), `not`, `and`, `or` and parentheses;
- filters, applied left to right with `|`:

| Filter | Gives |
|---|---|
| `raw` | the value, not escaped: only for HTML you trust |
| `upper`, `lower`, `trim` | the text changed as the `str` methods do |
| `length` | the characters of a `str`, the items of a list or map |
| `join(sep)` | a list's items as text, with `sep` between them |
| `first`, `last` | a list's first or last item |
| `default(value)` | `value` when the name isn't in the data or is none |
| `json` | the value as JSON text |
| `url` | the text percent-encoded for a URL (`str.url_encode`) |

A value prints as Plumlang prints it (`5`, `2.5`, `good`, `[1, 2]`),
and none prints as nothing. In HTML mode, `&`, `<`, `>`, `"` and `'`
in the text of every value are escaped, unless its filters include
`raw`. The template's own text is never changed.

Conditions count none, `bad`, `0`, `0.0`, `""` and empty lists and maps
as false, and a name that isn't in the data as false too. Everything else
is true. To write `{{` itself, write `{{ "{{" }}`.

### Whitespace

A line that holds only a `{% %}` tag or a comment (and spaces) is left
out of the output whole, so blocks can go on lines of their own:

```html
<ul>
  {% for r in rows %}
  <li>{{ r }}</li>
  {% end %}
</ul>
```

gives one `<li>` line for each row and nothing for the tag lines. A `-`
inside a tag's braces removes the whitespace, line breaks too, on its
side: `{%- if x -%}`, `{{- name }}`.

## Limits

Blocks nest at most 100 deep, expressions 64 deep, and includes 32
deep. One render takes at most 10,000,000 steps and writes at most 256 MB:
a template including another twice, which includes another twice, and
so on, stops with an error instead of running on. `load` reads at most
10,000 files of at most 16 MB each, 16 directories deep.

## Errors

- `ParseError` for a template that isn't right, from `load`, `check`,
  `render` and `render_text`, with the template's name, line and column:
  `index.html:12:4: this {% for %} isn't closed with {% end %}`,
  `index.html:3:15: there is no filter 'shout'`, or
  `index.html:2:1: there is no template 'missing.html' to include`.
  Text that isn't UTF-8 or holds a zero byte is one too.
- `ValueError` while rendering, with the template's name and line: a name
  printed or looped over that isn't in the data (`page.html:7:
  'user.nmae' is not in the data`), a `for` over something that isn't a
  list or a map, comparing values that can't be ordered, a filter given
  the wrong kind of value, includes nesting too deep, or a render past
  its limits. Also `render` with a name not in the map.
- `IOError` from `load` when the directory or a file can't be read.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `load` | `load(dir: str) -> map[str, str]` | every file under dir as a template, by its path in dir; each is checked, and a ParseError gives the file and line |
| `check` | `check(templates: map[str, str])` | check templates by name, and that what each includes is there; a ParseError gives the line |
| `render` | `render(templates: map[str, str], name: str, data: Json, html: bool = good) -> str` | the template called name with the data; output is HTML-escaped unless html is bad |
| `render_text` | `render_text(text: str, data: Json, html: bool = good) -> str` | one template from text with the data; output is HTML-escaped unless html is bad |
<!-- reference:end -->
