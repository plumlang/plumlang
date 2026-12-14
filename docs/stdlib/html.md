# html

Text made safe to put in an HTML page, and HTML's character references
(`&amp;`, `&eacute;`, `&#233;`) read back as characters. Escape anything
a user typed before it goes into a page, so that `<script>` in a comment
shows as text instead of running.

```plum
seed html

plant name = "<b>Tom & \"Jerry\"</b>"
drop("<p title=\"" + html.escape(name) + "\">" + html.escape(name) + "</p>")
# <p title="&lt;b&gt;Tom &amp; &quot;Jerry&quot;&lt;/b&gt;">&lt;b&gt;Tom &amp; &quot;Jerry&quot;&lt;/b&gt;</p>
drop(html.escape("it's <ok>", quote: bad))     # it's &lt;ok&gt;
drop(html.unescape("caf&eacute; &lt;3 &#x1F351; &copy 2026"))
# café <3 🍑 © 2026
```

## escape

`escape` replaces `&`, `<` and `>` with `&amp;`, `&lt;` and `&gt;`, and
`"` and `'` with `&quot;` and `&#x27;`, which makes the text safe both
between tags and inside an attribute in either kind of quotes. With
`quote: bad` the quotes stay as they are, for text that only goes
between tags. Nothing else changes: other characters, UTF-8 included,
need no escaping in a UTF-8 page.

Escaping is for text in HTML. It doesn't make a value safe in a URL
(`href="javascript:..."`), in a `<script>` or `<style>` element, or in an
attribute without quotes: check URLs with [`url`](url.md) and keep user
text out of scripts.

## unescape

`unescape` reads character references the way a browser reads them in
the text of a page (HTML Living Standard, section 13.2.5.72 and after):

- **Named references**: all 2231 of the standard's list, such as
  `&eacute;`, `&mdash;` and `&NotEqualTilde;` (which is two code points).
  Names are case-sensitive (`&LT;` is `<` but `&Amp;` is nothing). The
  longest name that matches wins, and the hundred or so old ones
  (`&amp`, `&lt`, `&copy`, `&eacute`) work without their `;`, as in
  browsers: `&notit;` is `¬it;`.
- **Numbers**: decimal `&#233;` and hex `&#xE9;` (or `&#XE9;`), with or
  without the `;`. `&#0;`, surrogates (`&#xD800;`) and numbers past
  U+10FFFF become U+FFFD, the replacement character, and 128 to 159 the
  Windows-1252 characters old pages meant by them (`&#150;` is `–`).
- **Anything else** stays as it is: a lone `&`, `&unknown;`, `&#;`.

So `unescape` never fails. It reads text, not attribute values, where
browsers leave `&copy=1` alone; and it doesn't strip or parse tags.

The table of names is the WHATWG's
[entities.json](https://html.spec.whatwg.org/entities.json), built into
`src/stdlib/html_entities.c` by `tools/html-entities.sh`.

## Errors

- `ValueError` from `escape` or `unescape` if the result would be longer
  than a `str` can hold.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `escape` | `escape(text: str, quote: bool = good) -> str` | & < > and the quotes " ' as character references (the quotes unless quote is bad): safe in HTML text and quoted attributes |
| `unescape` | `unescape(text: str) -> str` | every named, decimal and hex character reference as its character, by the HTML standard's rules |
<!-- reference:end -->
