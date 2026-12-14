# mime

Media types (MIME types) for files, and the `multipart/form-data` bodies
that browsers send when a form uploads files. For an HTTP server that
serves files with the right `Content-Type`, or takes uploads.

```plum
seed mime

drop(mime.type_of("photo.JPG"))                              # image/jpeg
drop(mime.type_of("README") ?? "application/octet-stream")   # application/octet-stream
drop(mime.extension("text/html; charset=utf-8"))             # .html
```

## Types and extensions

`type_of` takes a file name, a path (`/` or `\` between folders), an
extension with or without its dot, in any case, and gives the media type
of its last extension (`archive.tar.gz` is `application/gzip`), or
`none` if it doesn't know it. `extension` goes the other way, giving the
usual extension with its dot; it ignores parameters such as `;
charset=utf-8` and case. Both know about a hundred types common on the
web: pages, scripts and data, images, audio, video, fonts, office
documents and archives, by the names of the
[IANA media types registry](https://www.iana.org/assignments/media-types).
The guess is only by name; nothing reads the file.

## multipart/form-data

A form part is a `map[str, str]` with:

| Key | |
|---|---|
| `name` | the form field's name (always) |
| `data` | its value: text, or a file's bytes |
| `filename` | for a file, the name the browser gave it |
| `content_type` | for a file, its type |

```plum
plant boundary = mime.new_boundary()
plant body = mime.build_multipart([
    {"name": "title", "data": "Holiday"},
    {"name": "photo", "filename": "beach.jpg", "data": "...jpeg bytes..."},
], boundary)
plant content_type = "multipart/form-data; boundary=" + boundary

for part in mime.parse_multipart(body, content_type) {
    drop(part["name"], part.get("filename") ?? "-", part.get("content_type") ?? "-", part["data"])
}
# title - - Holiday
# photo beach.jpg image/jpeg ...jpeg bytes...
```

`build_multipart(parts, boundary)` writes the body (RFC 7578), with CRLF
line ends. Send it with the header `Content-Type: multipart/form-data;
boundary=` and the same boundary. `new_boundary()` makes a random one
(`PlumFormBoundary` and 24 random characters); `build_multipart` throws
if a part's data happens to hold it. A part with a `filename` and no
`content_type` gets the type `type_of` gives the file name, or
`application/octet-stream`. In names and file names, `"`, CR and LF are
written `%22`, `%0D` and `%0A`, as browsers write them.

`parse_multipart(body, content_type)` reads a body, given its request's
`Content-Type` header, which names the boundary. It gives every part in
order, with `filename` and `content_type` only when the part has them;
other part headers are ignored. A file name sent as `filename*=UTF-8''...`
(RFC 8187) is decoded. Names and file names are given as sent:
`parse_multipart` doesn't undo the `%22` escapes, as servers don't, and
never use a file name as a path without checking it. Text before the
first boundary and after the last is ignored, as RFC 2046 says, but the
syntax is otherwise strict: lines end with CRLF, and the body must end
with `--boundary--`.

`net.http` doesn't call this module itself yet: in a handler, pass
`req.body` and `req.header("content-type")` to `parse_multipart`.

## Errors

- `ValueError` from `build_multipart` for a boundary that isn't 1 to 70
  letters, digits and `'()+_,-./:=?` and spaces (not at the end); for a
  part without `name`, with a key other than the four above, with a line
  break in its `content_type`, or whose data holds the boundary.
- `ValueError` from `parse_multipart` when the content type isn't
  `multipart/...` or has no valid `boundary` parameter.
- `ParseError` from `parse_multipart` for a body that doesn't hold the
  boundary, has a line break other than CRLF after one, ends inside a
  part or without `--boundary--`, has a header line without a `:`, or a
  part without `Content-Disposition: form-data; name=...`, like
  `mime.parse_multipart: the body ends without its closing boundary
  (--boundary--) (part 0)`. The part is counted from 0, like a list.
- `ValueError` from `new_boundary` if the system's random source fails.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `type_of` | `type_of(name: str) -> str?` | the media type of a file name, path or extension ("photo.JPG" is "image/jpeg"); none if unknown |
| `extension` | `extension(type: str) -> str?` | the usual extension of a media type, with its dot ("image/jpeg" is ".jpg"); none if unknown |
| `new_boundary` | `new_boundary() -> str` | a random boundary for build_multipart, from the system's secure random source |
| `build_multipart` | `build_multipart(parts: list[map[str, str]], boundary: str) -> str` | a multipart/form-data body from parts with name, data, and for files filename and content_type |
| `parse_multipart` | `parse_multipart(body: str, content_type: str) -> list[map[str, str]]` | the parts of a multipart/form-data body, given its Content-Type header: maps with name, data, and filename and content_type when sent |
<!-- reference:end -->
