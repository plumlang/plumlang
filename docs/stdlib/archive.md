# archive

Make and unpack tar and zip archives, in memory or as files. Unpacking
checks the whole archive before it writes anything, so an archive from
outside can't write anywhere but where it is told to.

```plum
seed archive

plant data = archive.zip({"README.md": "# a garden\n", "src/main.plum": "drop(1)\n"})
plant files = archive.unzip(data)
drop(files["README.md"])                    # # a garden

for e in archive.entries(data) {
    drop(e["kind"], e["name"], e["size"])   # file README.md 11, ...
}
```

```plum
seed archive

archive.create("site.tar.gz", "public")     # .tar, .tar.gz, .tgz or .zip
plant names = archive.extract("site.tar.gz", "copy")
```

## In memory

- `tar(files)` and `zip(files, level)` make an archive from a map of
  names to contents. A name ending in `/` is a directory, and its content
  must be `""`. The entries go in the map's order. The same map gives the
  same bytes every time: each entry's time is 1980-01-01 and its owner 0.
  For a `.tar.gz`, compress the tar with `compress.gzip`.
- `untar(data, limit)` and `unzip(data, limit)` give the files of an
  archive as a map of names to contents. Directories and symbolic links
  have no content of their own, so they aren't in the map; a hard link
  gives a copy of its file. `untar` also takes a gzip-compressed tar.
- `entries(data)` lists what a tar, tar.gz or zip holds, with nothing
  refused. Each entry is a map with `name` (as the archive has it),
  `kind` (`file`, `dir`, `symlink`, `hardlink` or `other`), `size` and
  `link` (a link's target, else `""`). Use it to look at an archive that
  unpacking refuses.

Names come back with `/` between parts and without `./` parts, so
`./src/./a.txt` is `src/a.txt`.

## Files

- `create(archive, dir, level)` packs everything in `dir` (sorted, depth
  first, with empty directories and symbolic links) into a file whose
  name says the format: `.tar`, `.tar.gz` or `.tgz`, or `.zip`. Names
  are relative to `dir`. A tar.gz streams through gzip, so only one file
  at a time is in memory. On an error the archive file is removed. Don't
  put the archive inside `dir`. If it is already there from an earlier
  run, it is left out only when its path is written as `dir/name`.
- `extract(archive, dir, limit)` unpacks a file into `dir`, making it if
  needed, and gives the names it wrote (directories with a `/` at the
  end). The format comes from the file's content, not its name. A file
  already there is replaced. On Unix-like systems, files that were
  executable in the archive are made executable.

## What unpacking refuses

`untar`, `unzip` and `extract` check every entry before writing anything,
as `plum install` does with an Orchard package. If one entry fails, none
is unpacked. They refuse:

- a name that would land outside the directory: an absolute path, a `..`
  part, or an empty part (`a//b`);
- a name that some system reads differently: a backslash, a `:` (a
  Windows drive or stream), a control character, a device name like `CON`
  or `NUL`, a part ending in `.` or a space (Windows drops those), or a
  name over 1024 bytes or with a part over 255;
- two entries with the same name, even if they differ only in case (on
  a case-insensitive disk, the second would replace the first);
- an entry inside a file or a symbolic link (`link/file` would be written
  through the link);
- a symbolic link whose target is absolute or leads outside the directory,
  or that goes through another link in the archive;
- a hard link to anything but a file earlier in the archive;
- devices, FIFOs and other special entries;
- for `extract`, a symbolic link already on disk on the way to an entry
  (a link where an entry itself goes is replaced, not followed), or a
  directory where the archive has a file.

The data is checked before anything is written too: a zip's CRC-32 of
every file, and a tar.gz's gzip checksum. A damaged archive fails before
the first file. A disk error partway through `extract` can still leave
some files behind.

## The limit

`limit` caps the bytes of all the files together, counting each hard link's
copy: 64 MiB for `untar` and `unzip`, and 1 GiB for `extract` and `entries`.
Exceeding it is a `ValueError` before anything is written. A tiny archive can
claim huge files, so lower the limit for archives from outside and raise it
for large ones you trust.

## Formats

- **tar**: writes POSIX ustar, with a pax header for a name or link
  target that doesn't fit, so any tar reads it. It reads ustar, pax
  (`path`, `linkpath`, `size`), GNU long names and links, GNU base-256
  sizes, and old v7 headers.
- **zip**: writes each file deflated, or stored when that is no larger,
  with Unix modes (`unzip` and Python's `zipfile` keep them). It reads
  stored and deflate entries, zip64 sizes and offsets, and symbolic links
  stored the Unix way. Archives over 4 GiB or 65,535 entries need zip64
  to write, which isn't supported; use tar for those.

## Platforms

On Windows, `create` follows symbolic links instead of storing them, and
`extract` refuses an archive that holds symbolic links, before writing
anything. In the browser build (`make wasm`) there are no files, so
`create` and `extract` throw an `IOError`, but `tar`, `untar`, `zip`,
`unzip` and `entries` work. An archive file is read into memory to be
unpacked, so it may be at most 1 GiB, and so may each file `create`
packs.

## Errors

- `ValueError` for an unsafe entry, as in the list above, like
  `archive.untar: '../evil.txt' is an unsafe name: it has a ".." part,
  which would leave the directory; nothing was unpacked`.
- `ValueError` for a damaged or unsupported archive: a tar header whose
  checksum doesn't match, a tar cut short, damaged gzip data, a zip with
  no end record, a damaged central directory or local header, a CRC-32
  or a size that doesn't match, an encrypted entry, or a compression
  method other than stored and deflate.
- `ValueError` when the files are over the limit, or over a million
  entries; for `unzip` on a tar or `untar` on a zip; for a name `tar` and
  `zip` can't store (the same rules as unpacking); for a level outside 0
  to 9 or a limit under 1; and from `create` for a name that isn't
  `.tar`, `.tar.gz`, `.tgz` or `.zip`.
- `IOError` from `create` and `extract`: a file that can't be read or
  written (with the system's reason), a directory that isn't there, a
  link on disk in the way, or links on Windows.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `tar` | `tar(files: map[str, str]) -> str` | a tar archive of the files, name to content (a name ending in '/' is a directory) |
| `untar` | `untar(data: str, limit: int = 67108864) -> map[str, str]` | the files of a tar or tar.gz archive, checked, as name to content |
| `zip` | `zip(files: map[str, str], level: int = 6) -> str` | a zip archive of the files, each deflated (or stored, when that is smaller) |
| `unzip` | `unzip(data: str, limit: int = 67108864) -> map[str, str]` | the files of a zip archive, checked, as name to content |
| `entries` | `entries(data: str, limit: int = 1073741824) -> list[map[str, str]]` | what a tar, tar.gz or zip archive holds: each entry's name, kind, size and link, unchecked |
| `create` | `create(archive: str, dir: str, level: int = 6)` | pack everything in dir into a .tar, .tar.gz (.tgz) or .zip file |
| `extract` | `extract(archive: str, dir: str, limit: int = 1073741824) -> list[str]` | unpack a tar, tar.gz or zip file into dir, after checking all of it; the names written |
<!-- reference:end -->
