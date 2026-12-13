# compress

Compress and decompress data in the three DEFLATE formats: gzip (`.gz`
files, HTTP `Content-Encoding: gzip`), zlib (PNG, many protocols), and
raw DEFLATE (inside zip files). Plumlang has its own implementation, written
from RFC 1950, 1951 and 1952, so it needs no outside library. What it writes
reads back with `gzip`, `zlib` and every other DEFLATE tool, and it reads
what they write.

```plum
seed compress

plant packed = compress.gzip("a garden of plums ".repeat(100))
drop(packed.byte_len())                       # 52
drop(compress.gunzip(packed).byte_len())      # 1800

plant z = compress.compress("hello", format: "zlib", level: 9)
drop(compress.decompress(z, format: "zlib"))  # hello
```

`compress(data, format, level)` and `decompress(data, format, limit)` take
the format as `"gzip"` (the default), `"zlib"` or `"deflate"`; `gzip` and
`gunzip` are the gzip ones by name. Data is a `str` of bytes, which needn't
be UTF-8 text: compressed data never is.

The level goes from 0 (stored as it is, no compression, quickest) to 9
(smallest, slowest); 6 is the default, as in gzip. The output is the same
for the same input and level on every platform. A gzip header holds no
file name and no time, so the output is reproducible.

`gunzip` reads every member of gzip data made of several (as `cat a.gz
b.gz` gives), one after the other, and the header fields other tools write
(name, comment, extra data, header checksum).

## Files

`compress_file(source, target)` and `decompress_file(source, target)`
stream from one file to another a piece at a time, so a file of any size
needs only a little memory:

```plum
seed compress

compress.compress_file("access.log", "access.log.gz")
compress.decompress_file("access.log.gz", "access-copy.log")
```

If decompressing fails partway, the target file is removed, so no
half-written file is left behind.

## The limit

Decompressing stops with a `ValueError` before the output passes `limit`
bytes: 64 MiB (`compress.LIMIT`) in memory and 1 GiB
(`compress.FILE_LIMIT`) for `decompress_file`. A few hundred bytes of
gzip can hold gigabytes of zeros, so data from outside the program should
be decompressed under a limit that fits what it is for. When the data is
trusted and larger, raise the limit:

```plum
seed compress
seed fs

plant data = compress.gunzip(fs.read("dump.json.gz"), limit: 512 * 1024 * 1024)
```

A `str` holds at most 1 GiB, which also bounds the in-memory functions.

## Checksums

`crc32` (the checksum of gzip and zip) and `adler32` (zlib's) give the
checksum of some bytes as an `int`. Pass the result back in to go on with
more data: `crc32(b, crc: crc32(a))` is `crc32(a + b)`.

## Platforms

Everything works the same everywhere. In the browser build (`make wasm`)
there are no files, so `compress_file` and `decompress_file` throw an
`IOError`; the rest works there too.

## Errors

- `ValueError` when the data is damaged or isn't in the format named,
  with what is wrong: it doesn't start like gzip or zlib data, it ends
  too soon, a checksum (CRC-32 or Adler-32) or the gzip length doesn't
  match, there is data after the end, the header uses another method or
  a preset dictionary, or the DEFLATE blocks break a rule (an invalid
  code or table, a match reaching back before the start), like
  `compress.gunzip: the CRC-32 checksum doesn't match: the data is damaged`.
  Nothing is given back from damaged data.
- `ValueError` when the output would pass the limit:
  `compress.gunzip: the output is over the limit of 67108864 bytes; pass
  a larger limit if the data is trusted`.
- `ValueError` for a format other than gzip, zlib or deflate, a level
  outside 0 to 9, a limit under 1, and a checksum's running value outside
  0 to 4294967295.
- `IOError` from `compress_file` and `decompress_file`: a file that
  can't be read or written (with the system's reason), an empty path, or
  the same path for the source and the target.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `compress` | `compress(data: str, format: str = "gzip", level: int = 6) -> str` | the bytes compressed as gzip, zlib or deflate (raw DEFLATE), at level 0 (stored) to 9 (smallest) |
| `decompress` | `decompress(data: str, format: str = "gzip", limit: int = 67108864) -> str` | the bytes of gzip, zlib or deflate data; a ValueError if it is damaged or would be over limit bytes |
| `gzip` | `gzip(data: str, level: int = 6) -> str` | the bytes compressed as gzip |
| `gunzip` | `gunzip(data: str, limit: int = 67108864) -> str` | the bytes of gzip data (every member, if there are several) |
| `compress_file` | `compress_file(source: str, target: str, format: str = "gzip", level: int = 6)` | compress a file into another, a piece at a time, however large |
| `decompress_file` | `decompress_file(source: str, target: str, format: str = "gzip", limit: int = 1073741824)` | decompress a file into another, a piece at a time; nothing is left at target on an error |
| `crc32` | `crc32(data: str, crc: int = 0) -> int` | the CRC-32 of the bytes (as gzip and zip use), going on from crc |
| `adler32` | `adler32(data: str, adler: int = 1) -> int` | the Adler-32 of the bytes (as zlib uses), going on from adler |
| `LIMIT` | `LIMIT: int` | the most bytes decompress and gunzip give unless told otherwise: 64 MiB |
| `FILE_LIMIT` | `FILE_LIMIT: int` | the most bytes decompress_file writes unless told otherwise: 1 GiB |
<!-- reference:end -->
