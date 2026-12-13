# xml

Read and write [XML 1.0](https://www.w3.org/TR/xml/) documents with
[namespaces](https://www.w3.org/TR/xml-names/): feeds, configuration
files and the APIs that speak XML. `parse` gives a tree of `Json` values,
the helpers find things in it, and `stringify` writes a tree back with
everything escaped. Parsing is safe by default: there are no DTDs, so no
entity can expand and nothing is loaded from elsewhere.

```plum
seed xml
seed fs

plant feed = xml.parse(fs.read("feed.rss"))
plant channel = xml.child(feed, "channel")
for item in xml.children(channel, "item") {
    drop(xml.text(xml.child(item, "title")), xml.attr(item, "id") ?? "-")
}

plant note: Json = {"name": "note", "attrs": {"lang": "en"}, "children": ["Tom & Jerry"]}
drop(xml.stringify(note))   # <note lang="en">Tom &amp; Jerry</note>
```

## The tree

`parse` gives the document's root element. An element is a map with
four keys, in this order:

| Key | Value |
|---|---|
| `"name"` | the name as written, with its prefix: `"item"`, `"dc:creator"` |
| `"ns"` | the namespace URI the element is in, or null |
| `"attrs"` | a map of the attributes, names as written, values as `str` |
| `"children"` | a list of child elements and text (`str`), in document order |

```plum
seed xml
drop(xml.parse("<a x='1'>hi <b/></a>"))
# {"name": "a", "ns": none, "attrs": {"x": "1"}, "children": ["hi ", {"name": "b", "ns": none, "attrs": {:}, "children": []}]}
```

- **Text** is a `str`. References are replaced by their characters
  (`&amp;`, `&#233;`, `&#x1F351;`), CDATA sections are text, and text
  on either side of a comment or a CDATA section is one string. Line
  breaks are `\n` whatever the file used, and in attribute values tabs
  and line breaks become spaces, as XML says (`&#10;` keeps a newline).
- **Blank text between elements**, the indentation of a file, is
  dropped. Pass `keep_space: good` to keep every text node as it is,
  which mixed content like XHTML needs.
- **Comments, processing instructions** and the XML declaration aren't
  in the tree.
- **Namespaces**: `xmlns` and `xmlns:prefix` declarations are kept in
  `"attrs"` (so `stringify` writes them back), and each element's
  `"ns"` is the URI of its prefix, or of the default namespace for an
  unprefixed name (`xmlns=""` undeclares it). Prefixed attributes keep
  their name as written. A prefix that isn't declared is a
  `ParseError`; `xml:` is always declared.

### Finding things

| Function | Gives |
|---|---|
| `xml.children(el)` | the child elements (not text) |
| `xml.children(el, "item")` | the child elements named `item` |
| `xml.child(el, "title")` | the first child element named `title`, or null |
| `xml.text(el)` | all the text inside, in order (an empty string for null) |
| `xml.attr(el, "href")` | an attribute's value, or `none` |

A name with a prefix matches the name as written (`"dc:creator"`); one
without matches either an unprefixed name or the part after a prefix, so
`"creator"` finds `<dc:creator>` too. Check `get("ns")` when the
namespace matters. The helpers take null and text without complaint
(`xml.child(null, "x")` is null), so lookups chain.

## Writing

`stringify` takes an element map (or a `str`, written as escaped text)
and writes it as XML:

- `"name"` must be a name XML allows; `"attrs"` and `"children"` may
  be left out or null; `"ns"` is ignored, since the `xmlns` attributes
  say where namespaces are declared.
- Text escapes `&`, `<` and `>`; attribute values also `"`, and tab, CR
  and line feed as character references, so they read back unchanged.
- An element with no children is `<name/>`.
- With `indent: n` (1 to 16), an element whose children are all
  elements puts each on a line of its own, indented by `n` spaces per
  level. An element that holds text is written as it is, so the text
  keeps its blanks.
- No XML declaration is written; put `<?xml version="1.0"
  encoding="UTF-8"?>` in front if a reader wants one.

`xml.stringify(xml.parse(t))` reads back as the same tree, and
`xml.escape(text)` escapes `& < > " '` for building XML by hand.

## Safety and limits

- **No DTDs.** A `<!DOCTYPE>` with an internal subset (`[...]`, where
  entities are declared) is a `ParseError`. A DOCTYPE without one is
  allowed and skipped; its external DTD is never loaded. So the only
  entities are the five predefined ones and character references:
  a "billion laughs" document and external entities (XXE) are both
  refused, and a tree is never larger than its text.
- Elements nest at most **512** deep, and at most **256** namespace
  declarations may be in scope at once.
- The text must be UTF-8. An XML declaration naming another encoding is
  a `ParseError`; convert the text first.

Left out: DTD validation and default attribute values, and checking that
two prefixed attributes don't share a namespace and local name.

## Errors

- `ParseError` from `parse`, with the line and column, like
  `xml.parse: line 3, column 1: </confg> doesn't close <config>`. Every
  document that isn't well-formed is one: tags that don't match, a
  second root element or text after it, a repeated attribute, an
  unquoted value, `<` in a value, an unknown entity like `&nbsp;`, a bad
  character reference, `--` in a comment, `]]>` in text, an undeclared
  prefix, a DTD, nesting past 512, a control character, text that isn't
  UTF-8.
- `ValueError` from `stringify` for a node that isn't an element map or
  a `str`, a name XML doesn't allow, attributes that aren't a map of
  `str`, children that aren't a list, text with a character XML 1.0
  can't hold (a control character other than tab, CR and LF, or
  U+FFFE and U+FFFF), and an indent outside 0 to 16.

The module does no I/O, so it works the same in the browser build.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `parse` | `parse(text: str, keep_space: bool = bad) -> Json` | an XML document as its root element: a map of name, ns, attrs and children; blank text between elements is dropped unless keep_space |
| `stringify` | `stringify(element: Json, indent: int = 0) -> str` | an element (or text) as XML, escaped; indent puts elements that hold only elements on lines of their own |
| `escape` | `escape(text: str) -> str` | the text with & < > " and ' as entities, for building XML by hand |
| `children` | `children(element: Json, name: str = "") -> list[Json]` | the child elements, or those with this name (as written, or its part after the prefix) |
| `child` | `child(element: Json, name: str) -> Json` | the first child element with this name, or null |
| `text` | `text(node: Json) -> str` | all the text inside an element, in order |
| `attr` | `attr(element: Json, name: str) -> str?` | an attribute's value, or none if the element hasn't it |
<!-- reference:end -->
