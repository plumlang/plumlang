# SQLite, vendored

This directory is third-party code: **SQLite 3.55.0**, the amalgamation
(`sqlite3.c` and `sqlite3.h`, the whole library in one source file and
its header). `plum` uses it for the `sqlite` module
([docs/stdlib/sqlite.md](../../docs/stdlib/sqlite.md)). It is built into
the `plum` binary; nothing is linked at run time.

- Upstream: <https://sqlite.org>
- Release: <https://sqlite.org/releaselog/3_55_0.html>
  (`SQLITE_SOURCE_ID` "2026-12-07 14:18:39
  c63252be05c68d554991a6c822b67595ea358916c16f2c27d1c611000e56a985")
- Archive: <https://sqlite.org/2026/sqlite-amalgamation-3550000.zip>,
  SHA3-256 `d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214`
  (checked against the SHA3-256 that <https://sqlite.org/download.html>
  publishes for it), SHA-256
  `c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782`
- Licence: public domain. The authors disclaim copyright; there is no
  licence text, only the blessing at the top of each file. See
  [`LICENSE.md`](LICENSE.md), <https://sqlite.org/copyright.html>,
  `LICENSES/preferred/blessing` and `LICENSES/notices/notice-board`
  (PREAMBLE rule 1.3).

## What is here

| Here | From the archive |
|---|---|
| `sqlite3.c` | `sqlite-amalgamation-3550000/sqlite3.c`, unchanged |
| `sqlite3.h` | `sqlite-amalgamation-3550000/sqlite3.h`, unchanged |
| `LICENSE.md` | written here: the dedication, from sqlite.org/copyright.html |

Left out: `shell.c` (the `sqlite3` command-line shell) and
`sqlite3ext.h` (for loadable extensions, which the build turns off).

## How it is built

`sqlite3.c` is compiled as third-party code, with its own warnings (ours
stay strict for `src/`), and these options (`SQLITE_DEFS` in the
Makefile, `PLUM_SQLITE_DEFS` in CMakeLists.txt):

| Option | Why |
|---|---|
| `SQLITE_THREADSAFE=2` | multi-thread mode: a connection is used by one thread at a time, as an isolate is |
| `SQLITE_OMIT_LOAD_EXTENSION` | no loading of native code from a file, and no `dlopen` |
| `SQLITE_DQS=0` | `"x"` is always a column, never a string by mistake |
| `SQLITE_TRUSTED_SCHEMA=0` | a database file's triggers and views can't call functions with side effects |
| `SQLITE_DEFAULT_FOREIGN_KEYS=1` | `REFERENCES` constraints are enforced |
| `SQLITE_ENABLE_MATH_FUNCTIONS` | `sqrt`, `ln`, `pow` and the rest in SQL |
| `SQLITE_LIKE_DOESNT_MATCH_BLOBS` | `LIKE` and `GLOB` only on text |
| `SQLITE_DEFAULT_MEMSTATUS=0`, `SQLITE_OMIT_DEPRECATED`, `SQLITE_OMIT_SHARED_CACHE` | smaller and faster, as SQLite recommends |

Release builds compile it with `-Os` (a third smaller than at `-O2`).
`src/stdlib/sqlite.c` also turns on `SQLITE_DBCONFIG_DEFENSIVE` for every
connection, and opens paths without URI file names.

`make SQLITE=0` (CMake: `-DPLUM_SQLITE=OFF`) leaves SQLite out; the
WebAssembly build always does. The `sqlite` module is still there, and
`sqlite.available()` is `bad`.

## Updating

Download the new amalgamation zip from <https://sqlite.org/download.html>,
check its SHA3-256 against the one published there, replace `sqlite3.c`
and `sqlite3.h`, and update the version, source id and checksums here.
`tools/release/sbom.sh` reads the version and the SHA3-256 from this file.
