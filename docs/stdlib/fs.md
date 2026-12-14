# fs

Files and directories. Text is read and written as it is (UTF-8, no
newline translation), and paths use `/` on every platform (Windows accepts
it too).

```plum
seed fs

fs.write("notes.txt", "first line\n")
fs.append("notes.txt", "second line\n")
for line in fs.read("notes.txt").lines() {
    drop(line)
}

if not fs.exists("out") {
    fs.make_dir("out")
}
fs.make_dirs("build/cache/today")   # and build/ and build/cache/ if missing
drop(fs.list("."))          # the names here, sorted
```

## Finding files

`glob` gives the paths that match a pattern, sorted; `walk` gives
everything under a directory, with what each entry is and its size.

```plum
seed fs

for file in fs.glob("src/**/*.plum") {
    drop(file)                       # src/main.plum, src/util/text.plum, ...
}
drop(fs.glob(r"docs/*.{md,txt}"))     # {a,b}: either one
drop(fs.glob("**/*.c", ignore: ["build", "vendor"]))

for (path, what, size) in fs.walk("src", ignore: [".git", "*.o"]) {
    if what == "file" {
        drop("{path}: {size} bytes")
    }
}
```

In a `glob` pattern, `*` is any run of characters within one name, `?`
one character, `[abc]`, `[a-z]` and `[!abc]` one of a set or not, and
`{a,b}` either of the alternatives. `**` as a whole part (`src/**/x`)
is any number of directories, none included; at the end (`src/**`) it is
everything below. A `[` with no `]` is itself; to match a `*`, `?` or `[`
literally, put it in a set: `[*]`. Write braces in a raw string,
`r"*.{md,txt}"`, as in an ordinary string they are interpolation.

- **Sorted and stable.** Both give paths sorted by their bytes (so by
  code point), with `/` between parts on every platform, and the same
  list for the same files each time. `walk` lists a directory before
  what is in it.
- **Paths as written.** `glob` keeps the start of the pattern:
  `"./src/*.c"` gives `./src/a.c`, `"/etc/*.conf"` absolute paths.
  `walk("src")` gives `src/a`, `src/a/b`, ..., and `walk(".")` gives
  `a`, `a/b`, ... without the `./`. Neither includes the starting
  directory itself.
- **Hidden files.** In `glob`, a name that starts with `.` matches only
  a pattern part that does too (`src/.*`), and `**` doesn't go into
  hidden directories, as in a shell. `walk` lists everything.
- **Ignoring.** `ignore` takes patterns like `glob`'s. One without a `/`
  (`"node_modules"`, `"*.tmp"`) leaves out every entry with a matching
  name, at any depth; one with a `/` (`"src/generated"`) every entry whose
  path ends that way. An ignored directory isn't looked into.
- **Kinds.** `walk` names each entry `"file"`, `"dir"`, `"link"` (a
  symbolic link; on Windows, any reparse point such as a junction) or
  `"other"` (a device, pipe or socket). The size is in bytes for a file
  and 0 for the rest.
- **Symbolic links** are listed but never followed by `walk` or by `**`,
  so a link that points back up the tree can't make either loop. A link
  in a plain part of a `glob` pattern (`link/*.txt`) is followed.

In the browser (the WebAssembly build behind the playground) there are no
files to look at, and `fs`, with `glob` and `walk`, isn't available.

## Errors

Every function that touches the disk throws `IOError` when the operating
system refuses, with its reason: a missing file, no permission, a
directory that isn't empty, and so on. `exists` and `is_dir` never throw.
An empty path, or one containing a zero byte, is an `IOError` too.

`walk` throws `IOError` when its path doesn't exist or isn't a
directory, or a directory under it can't be read. `glob` throws
`IOError` for an empty pattern; it skips directories it can't read and
gives `[]` when nothing matches. A pattern whose `{,}` alternatives make
more than 1024 patterns is a `ValueError`.

```plum
try {
    plant config = fs.read("config.txt")
} catch e: IOError {
    drop("no config: {e.message}")
}
```

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `read` | `read(path: str) -> str` | the whole file as text |
| `write` | `write(path: str, text: str)` | make or replace the file with text |
| `append` | `append(path: str, text: str)` | add text to the end of the file |
| `exists` | `exists(path: str) -> bool` | is there a file or directory at path? |
| `is_dir` | `is_dir(path: str) -> bool` | is path a directory? |
| `remove` | `remove(path: str)` | delete a file, or an empty directory |
| `rename` | `rename(from: str, to: str)` | move or rename a file or directory |
| `make_dir` | `make_dir(path: str)` | make a directory (fine if it already exists) |
| `make_dirs` | `make_dirs(path: str)` | make a directory and every missing one above it (fine if they exist) |
| `list` | `list(path: str) -> list[str]` | the names in a directory, sorted |
| `temp_dir` | `temp_dir() -> str` | a directory for temporary files |
| `glob` | `glob(pattern: str, ignore: list[str] = []) -> list[str]` | the paths that match a pattern such as src/**/*.plum, sorted |
| `walk` | `walk(path: str, ignore: list[str] = []) -> list[(str, str, int)]` | everything under a directory, depth first and sorted, as (path, kind, size) |
<!-- reference:end -->
