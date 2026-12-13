# markdown

Turn [CommonMark](https://commonmark.org) text, the Markdown of READMEs
and comments, into HTML. `markdown` is written for Plumlang and follows
version 0.31.2 of the CommonMark specification. It is safe for text from
other people by default: raw HTML is escaped and links that would run
script are dropped.

```plum
seed markdown
seed fs

plant page = markdown.to_html(fs.read("README.md"))
fs.write("site/index.html", "<main>\n" + page + "</main>\n")

drop(markdown.to_html("Hello, *world* <script>x()</script>"))
# <p>Hello, <em>world</em> &lt;script&gt;x()&lt;/script&gt;</p>
```

## What it reads

All of CommonMark, and nothing beyond it:

- headings (`#` and underlined), paragraphs, thematic breaks (`***`),
  block quotes, bullet and ordered lists, tight and loose, indented and
  fenced code blocks (the info string's first word becomes
  `class="language-..."`), HTML blocks;
- emphasis and strong emphasis with `*` and `_`, code spans, links and
  images, inline and by reference (`[text][label]` with `[label]: /url
  "title"`), autolinks (`<https://...>`, `<a@b.co>`), raw inline HTML,
  hard line breaks (two spaces or `\` at the end of a line), backslash
  escapes, and entity and numeric character references (`&copy;`,
  `&#35;`, `&#x1F351;`).

The extensions of GitHub Flavored Markdown (tables, task lists,
strikethrough, bare `www.` links, footnotes) are not read; their text
comes out as it is written. Neither are heading ids, front matter or
smart punctuation.

The HTML is what the specification's reference implementations write:
one element a line for blocks, `<br />` and `<hr />`, and `&amp;`,
`&lt;`, `&gt;` and `&quot;` escaped in text and attributes. Lines may
end with `\n`, `\r\n` or `\r`, tabs count to the next multiple of four,
and a NUL character becomes U+FFFD.

## Safety

`to_html(text)` is meant for text you didn't write:

- raw HTML, both blocks (`<div>...`) and inline tags (`<span ...>`,
  `<!-- -->`), is escaped and shows as text;
- a link or image whose destination starts with `javascript:`,
  `vbscript:`, `file:` or `data:` (in any case) gets an empty `href` or
  `src`, except images with `data:image/png`, `gif`, `jpeg` or `webp`.

`to_html(text, html: good)` passes raw HTML and every destination
through unchanged, as the specification does; use it only for text you
trust, like your own documentation.

In either mode the text of a page can't break out of an attribute or an
element: every `<`, `&` and `"` of text, link destinations, titles and
`alt` text is escaped.

Containers (block quotes and list items) nest at most 100 deep; a `>` or
list marker past that is read as text. Long runs of `[`, `*`, `` ` ``,
`<` or `>`, the inputs that make naive Markdown parsers quadratic, are
read in linear time.

## The CommonMark specification

`tools/commonmark/run.py` runs the specification's examples through
`to_html(text, html: good)`. With version 0.31.2's `spec.json`, all
652 of the 652 examples pass:

```sh
curl -o build/spec.json https://spec.commonmark.org/0.31.2/spec.json
python3 tools/commonmark/run.py build/spec.json ./plum
```

## Errors

`to_html` throws nothing: any text is Markdown, and what isn't
understood comes out as text. Passing something other than a `str` is
an error `plum check` reports.

In the browser build `markdown` works the same.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `to_html` | `to_html(text: str, html: bool = bad) -> str` | CommonMark text as HTML; raw HTML in it is escaped, and javascript: links dropped, unless html is good |
<!-- reference:end -->
