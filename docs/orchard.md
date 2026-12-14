# Orchard: packages

Orchard is Plumlang's package registry. A package is a directory with a
`plum.toml`; Orchard keeps an index of published packages, and the `plum`
command adds them to a project, locks their exact versions and checksums,
and installs them. The language side, `seed weather`, is spec section 9.3.

Orchard begins as a git repository,
[plumlang/registry](https://github.com/plumlang/registry): an index of
JSON files and the packages' bundles, with no server and no accounts. The
client reads one base URL, so a CDN or a hosted API can take its place
later without changing any command.

## Starting a project

```sh
plum new my-app
cd my-app
plum run .        # Hello, world!
plum test         # 1 passed, 0 failed
```

`plum new NAME` makes a directory NAME holding a project that runs,
passes its test, is formatted, and packages as it is:

| File | What |
|---|---|
| `plum.toml` | The package: `name`, `version = "0.1.0"`, `entry = "src/main.plum"`, `lib`, and the `plum` versions it works with |
| `src/main.plum` | The program, what `plum run .` runs |
| `src/NAME.plum` | The library, what `seed NAME` gives a project that depends on it (`-` becomes `_`) |
| `src/NAME_test.plum` | A test of it, run by `plum test` |
| `README.md` | How to run, test, format and add packages |
| `.gitignore` | Ignores the bundles `plum package` writes |
| `.gitattributes` | LF line endings for `.plum` files, so `plum fmt --check` agrees on Windows checkouts |
| `.github/workflows/ci.yml` | GitHub Actions on Linux, macOS and Windows: [setup-plum](https://github.com/plumlang/setup-plum), then `plum check .`, `plum fmt --check .` and `plum test` |

NAME follows the package-name rules below. `plum new` writes nothing if
NAME is invalid or already exists (E0926). The same project is a GitHub
template: [plumlang/template](https://github.com/plumlang/template),
"Use this template".

## Using packages

Run the commands in the project's directory, the one with `plum.toml`:

```sh
plum search weather          # find packages
plum add weather             # add the newest version, as ^VERSION
plum add weather@~1.2        # or a range of your choice
plum install                 # install exactly what plum.lock lists
plum install --locked        # the same, but fail if plum.lock is missing or stale (CI)
plum update                  # move every package to the newest version its range allows
plum update weather          # only this one
plum remove weather
```

`plum add` resolves the package and everything it needs, installs it,
writes `plum.lock`, and only then adds the line to `[dependencies]` in
`plum.toml` (the rest of the file is left as it was). If anything fails,
neither file changes.

Then, in any file of the project:

```plum
seed weather                 # the package's lib file: weather.forecast(...)
seed weather.client          # its client.plum: client.get(...)
seed weather.api.v2          # its api/v2.plum
seed weather { forecast }    # names brought in directly
```

- **Standard modules win.** `seed json` is always the standard module, and
  so is anything under a standard module's name (`seed net.whatever`).
  Orchard refuses packages with those names.
- **`-` is written `_`.** Package names may have `-`, which a `seed`
  can't; seed `hello-orchard` as `seed hello_orchard`. Names never have
  `_`, so this is never ambiguous.
- **Only declared packages.** A module may seed only the packages its
  `plum.toml` lists: a project's files the project's dependencies, a
  package's files that package's own. Anything else is error E0908, with
  the hint `plum add NAME`. A declared package that isn't installed is
  E0909: run `plum install`.
- The project is the nearest directory with a `plum.toml`, from the file
  being run upwards.

Commit `plum.toml` and `plum.lock` (see [Should I commit
plum.lock?](#should-i-commit-plumlock)). Someone who clones the project
runs `plum install` and gets the same versions, checked against the same
checksums.

## The manifest: plum.toml

```toml
[package]
name = "weather"            # required
version = "1.2.0"           # required: MAJOR.MINOR.PATCH
entry = "main.plum"         # required: what `plum run .` runs
lib = "lib.plum"            # what `seed weather` imports (default: entry)
description = "Forecasts from open weather APIs"
license = "MIT"
authors = ["Ada <ada@example.com>"]
repository = "https://github.com/ada/weather"   # needed to publish
keywords = ["weather", "http"]
plum = ">=0.1"              # the Plumlang versions it works with

[dependencies]
colors = "^1.0"

[registries.acme]          # packages from another registry (see "Private registries")
url = "https://orchard.acme.example"
packages = ["acme-auth"]
```

`plum.toml` is read by a small, strict part of TOML: `[tables]`,
`key = "string"` (or `'literal'`), lists of strings, which may run over
several lines, and `#` comments. Every value is a string or a list of
strings; there are no numbers, booleans, inline tables or arrays of
tables. A misspelt key is an error, not ignored. Every problem is
reported at its line and column with a code (E0901 to E0911 in
[errors.md](errors.md)).

- **Names**: 2 to 40 lowercase letters, digits and single `-`, starting
  with a letter and not ending with `-`. Not a standard module's name,
  `plum`, `std`, `stdlib` or `orchard`, and not a keyword once `-`
  becomes `_` (so not `tree`).
- **Versions** are exactly three numbers, `MAJOR.MINOR.PATCH`, without
  leading zeros. There are no pre-release or build labels (`1.0.0-beta`).
- **`entry` and `lib`** name `.plum` files inside the package.
- **Description**: at most 300 bytes. **Keywords**: at most 10, each 1 to
  30 lowercase letters, digits and `-`.
- **`plum`** is a version range: the versions of Plumlang the package
  works with. A version whose range leaves out the running `plum` is never
  chosen, and installing one from `plum.lock` is error E0927.
- **`[registries.NAME]`** names a registry other than Orchard, with its
  `url` and the `packages` that come from it (see
  [Private registries](#private-registries)).

### Version ranges

One range per dependency; a range may join several requirements with
commas, and a version must meet them all:

| Range | Means | Example |
|---|---|---|
| `^1.2.3` | the same left-most non-zero number | `>=1.2.3, <2.0.0`; `^0.2.3` is `<0.3.0`; `^0.0.3` is `<0.0.4` |
| `~1.2.3` | the same minor version | `>=1.2.3, <1.3.0`; `~1` is `<2.0.0` |
| `=1.2.3` | exactly | `=1.2` is any `1.2.x` |
| `>=1.2` | at least | |
| `>1.2` | above | `>=1.3.0`; `>1.2.3` is `>=1.2.4` |
| `<2.0` | below | `<2.0.0` |
| `<=1.2` | at most | `<1.3.0`; `<=1.2.3` is `<1.2.4` |
| `>=1.2, <1.5` | all of them at once | `1.2.0` up to, not including, `1.5.0` |
| `*` | any version | |
| `1.2` | the same as `^1.2` | |

Parts left out are zeros: `^1.2` is `^1.2.0`. The [`semver`](stdlib/semver.md)
module reads ranges with the same code, so a program can check them too.

### Resolution

Each package is installed in one version, shared by everything in the
project that needs it: the whole tree, the project's dependencies and
theirs, is resolved at once. A version can be chosen only if it

- satisfies every requirement on the package: the project's range and
  the range of each chosen package that depends on it;
- isn't yanked, unless it is the version `plum.lock` already has;
- works with the running `plum`, by the `plum` range of that version
  (in the index, from its `plum.toml`).

Packages are chosen in name order. For each, `plum` tries the version in
`plum.lock` first, if there is one and it can be chosen (so adding a
package doesn't upgrade the others), then the rest from the highest
down. When a choice leads to a conflict further on, it goes back and
tries the next version down, so it finds a set of versions that fits if
there is one: with `paint` needing `colors ^1.0` and `easel` 2.0.0
needing `colors ^2.0`, `easel = "*"` resolves to `easel` 1.0.0. The
result depends only on `plum.toml`, the lock and the index, never on the
order of the network or the file system.

When nothing fits, error E0922 lists each requirement with the chain of
packages that leads to it:

```text
plum: error[E0922]: version conflict for 'colors'; no version satisfies them all:
  app -> frame 1.0.0 -> easel 2.0.0 requires colors ^2.0
  app -> paint 1.0.0 requires colors ^1.0
  hint: change one of the ranges so they overlap
```

It says when a yanked version would have fit, and when the only versions
that fit need another `plum` (E0927):

```text
plum: error[E0927]: no version of 'future' that fits works with this plum: 2.0.0 needs plum >=99.0, and this is plum 2.5.0
  app requires future ^2.0
  hint: upgrade plum (see https://plum.elixpo.com), or require an older future
```

## The lock file: plum.lock

Written by `plum add`, `plum remove`, `plum update` and `plum install`;
never edited by hand. TOML, one table per package, in name order, and in
each the same four lines in the same order:

```toml
# plum.lock: the exact packages this project uses, written by plum.
# Commit it with the project; don't edit it by hand.

[packages.acme-auth]
version = "2.1.0"
source = "acme"
sha256 = "0c41...9d"
dependencies = ["colors"]

[packages.colors]
version = "1.0.0"
source = "orchard"
sha256 = "5b0c...e1"
dependencies = []

[packages.paint]
version = "1.0.0"
source = "orchard"
sha256 = "9f3a...07"
dependencies = ["colors"]
```

- **`version`**: the exact version.
- **`source`**: where it comes from: `orchard`, or the name of a
  `[registries.NAME]` table. It is the registry's name, not its URL, so
  two machines that reach the registry by different URLs (a mirror, a
  `PLUM_REGISTRY_NAME_URL`) write the same lock. No token, URL or path
  is ever written to it.
- **`sha256`**: the SHA-256 of the bundle, checked on every download.
- **`dependencies`**: the names of the packages it needs, sorted.

The same packages always give the same bytes: no dates, no machine's
paths, nothing in the order things were downloaded. A change to the
packages is a change of a few lines.

`plum install` installs exactly what the lock lists, from the source it
names, as long as the lock fits `plum.toml`: every dependency in its
range and from its registry, every package's dependencies in the lock,
and nothing in it that nothing needs. It downloads every bundle that
isn't in the cache and checks each against its sha256 before unpacking
any, so a mismatch (E0920) changes nothing at all. A locked version
that needs a newer `plum` is E0927.

When the lock doesn't fit (a dependency added by hand, a range the
locked version is outside, a package moved to another registry),
`plum install` resolves again, keeping every locked version that still
fits, and lists what changed. `plum install --locked` doesn't: it fails
with E0929 and says why, and it never writes `plum.lock`. Use it in CI.

`plum update` resolves again as if there were no lock, so every package
moves to the newest version its range allows; `plum update NAME...`
frees only those packages and keeps the others while they fit. Both
print each change (`colors 1.0.0 -> 1.2.0`, `+ shade 1.0.0`,
`- tint 0.3.0`).

A project without a `plum.lock` keeps working: the first `plum install`
(or `plum add`) resolves and writes one. A lock written by an older
`plum`, without `source` lines, installs as it is (its packages are
Orchard's); the next `plum install` rewrites it with sources, the same
packages and checksums.

### The same tree on every machine

Two machines that install the same project, the same `plum.toml` and
`plum.lock`, get the same packages: the same versions, from the same
registries, checked against the same SHA-256 of the same bundles, so
byte for byte the same files. Nothing is resolved again while the lock
fits, so a version published in between changes nothing, and a yanked
version stays installable from a lock that has it. Resolving itself is
deterministic: two machines with no lock and the same index write the
same `plum.lock`. `plum install --locked` in CI makes sure nobody's lock
is stale.

### Should I commit plum.lock?

**An application: yes.** The lock is what makes a build reproducible:
everyone, CI and the deployment run the same code. Run `plum update` on
purpose, review the diff of `plum.lock`, and commit it.

**A library: yes too, but know what it does.** A library's lock never
reaches its users. `plum package` leaves it out of the bundle, and a
project resolves its whole tree from the ranges in each package's
`plum.toml`, with only the project's own lock. So for a library the lock
pins the versions its own tests and CI run with, and nothing else. That
is worth having: a failing CI run is then about the change, not about a
dependency that moved overnight. What it hides is a newer version
inside your ranges that breaks you, which your users will get. So keep
the lock, and also test against the newest versions: a scheduled CI job
that runs `plum update` and then the tests. The ranges in `plum.toml`
are the promise a library makes; make them as wide as you have tested.

## The cache

Packages are unpacked once and shared by every project:

| | Directory |
|---|---|
| `PLUM_HOME` set | `$PLUM_HOME/orchard/NAME/VERSION/` |
| Linux, macOS | `~/.plum/orchard/NAME/VERSION/` |
| Windows | `%LOCALAPPDATA%\plum\orchard\NAME\VERSION\` (else `%USERPROFILE%\.plum\orchard\...`) |

A version is unpacked into `VERSION.part`, checked, and then renamed into
place, so a failed install leaves nothing half-written. The file
`.orchard-sha256` in each version records the bundle it came from;
`plum install` downloads again when it doesn't match the lock, and
loading a package for `seed` refuses a cached copy that isn't the bundle
the project's lock names (E0909). So two projects that use different
packages of the same name and version, from two registries, never run
each other's: the second to install replaces the cached copy, and the
first, at its next run, asks for `plum install`. The cache can be deleted
at any time.

## The registry

`PLUM_ORCHARD` sets the base URL; the default is
`https://raw.githubusercontent.com/plumlang/registry/main`. It may be
`https://`, `http://` (for tests and mirrors) or `file:///path` (an index
on disk). Redirects are followed, up to five. `PLUM_ORCHARD_TOKEN`, if
set, is sent to it as a bearer token, as for a private registry below:
for a private mirror of Orchard.

```text
index/we/weather.json          the package's index file (first two letters of the name)
packages/weather/1.2.0.plumpkg the bundles
search.json                    every package, for search and the website
```

### Index files

```json
{
  "name": "weather",
  "owners": ["ada"],
  "description": "Forecasts from open weather APIs",
  "repository": "https://github.com/ada/weather",
  "directory": "weather",
  "keywords": ["weather", "http"],
  "versions": [
    {
      "version": "1.2.0",
      "sha256": "64 lowercase hex digits: the bundle's SHA-256",
      "dependencies": {"colors": "^1.0"},
      "plum": ">=0.1",
      "published": "2026-11-15T10:00:00Z",
      "yanked": false,
      "tag": "weather-v1.2.0"
    }
  ]
}
```

`owners` are GitHub logins: the first publisher owns the name, and only
owners publish new versions or yank. `directory` is there only for a
package that isn't at the top of its repository: its path from the top,
as the latest publish named it. Each version's `tag` is the tag it was
built from (versions published before it was recorded have none). `plum`
reads `name` and `versions`; the rest is for people and the website, which
links to `https://github.com/OWNER/REPO/tree/TAG/DIRECTORY`.

### search.json

```json
{"packages": [{"name": "weather", "version": "1.2.0", "description": "...", "keywords": ["weather"], "repository": "https://github.com/ada/weather", "directory": "weather"}]}
```

`version` is the newest version that isn't yanked. `plum search` matches
every word given against the name, description and keywords, ignoring
case.

### Bundles: .plumpkg

A bundle is one UTF-8 JSON object:

```json
{"files":{"lib.plum":"...","plum.toml":"..."},"format":1,"name":"weather","version":"1.2.0"}
```

- **Byte for byte reproducible.** Every object's keys are in byte order,
  with no spaces; files are their text with `\r\n` made `\n`. The same
  source gives the same bytes, and so the same sha256, on every platform.
- **Text only.** `.plum` files anywhere in the package, and `plum.toml`,
  `README.md` and `LICENSE*` at its top; each valid UTF-8. Directories
  starting with `.` (`.git`) and every other file are left out.
- **At most 1 MB** (1,048,576 bytes) in all.
- **Safe paths.** `/` between parts; each part letters, digits, `_`, `-`
  and `.`, not starting with `.` or `-` or ending with `.`; no `..`,
  absolute paths, backslashes, drive letters or device names (`CON`,
  `NUL`); at most 16 levels and 200 characters; no two paths that differ
  only in case.

Installing checks, in order: the bundle's sha256 against the lock (E0920);
its size, format, name and version (E0924); every path (E0921), all before
writing anything; then the unpacked `plum.toml`.

## Private registries

A project can take packages from registries besides Orchard: a company's
own, or a mirror. Each is a table in `plum.toml`, with the packages that
come from it:

```toml
[registries.acme]
url = "https://orchard.acme.example"
packages = ["acme-auth", "acme-billing"]
```

- **Explicit sources.** A package listed under `[registries.NAME]` comes
  from that registry and nowhere else; every other package comes from
  Orchard and nowhere else. `plum` never looks a name up in a second
  place, so nobody can publish `acme-auth` on Orchard and have it
  installed instead of yours (a "dependency confusion" attack), and a
  name means the same package on every machine. A package may be listed
  in one registry only (E0902).
- **The whole tree.** The project's tables decide for every package it
  installs, its dependencies' dependencies too. A private package that
  needs `colors` gets Orchard's `colors` unless the project lists it
  elsewhere. The `[registries]` of an installed package are ignored, so a
  dependency can't move one of your packages to another registry; when
  a library needs a private registry, its users add the table too.
- **The URL** is `url`, or the environment variable
  `PLUM_REGISTRY_NAME_URL` (the name in capitals, `-` as `_`:
  `PLUM_REGISTRY_ACME_URL`), which wins when both are set. So the URL can
  stay out of `plum.toml`, and CI can use a mirror. It is `https://`,
  `http://` or `file://`, and holds no user name or password (E0904).
  NAME is 2 to 40 lowercase letters, digits and single `-`, and not
  `orchard`.
- **The token** comes only from the environment:
  `PLUM_REGISTRY_NAME_TOKEN` (`PLUM_REGISTRY_ACME_TOKEN`), sent as
  `Authorization: Bearer TOKEN`. It goes only to the registry's own
  scheme, host and port: a redirect to another host is followed without
  it. It is never sent over plain `http://` to another machine (E0928;
  `http://localhost` and `http://127.0.0.1` are allowed, for tests), and
  never printed or written to `plum.toml`, `plum.lock` or the cache. A
  401 or 403 answer is E0928, with the variable to set.
- **`plum.lock`** records `source = "acme"` for each of its packages.
  Moving a package to another registry makes the lock stale:
  `plum install` resolves again, and `--locked` fails.
- `plum add acme-auth` adds a package listed in a registry table;
  `plum search --registry acme TEXT` searches that registry's
  `search.json`, if it has one.
- A package that has `[registries]` can't be published to Orchard
  (`plum publish` refuses it, E0925): Orchard's users couldn't install it.

A registry is laid out as Orchard is: `index/NA/NAME.json` and
`packages/NAME/VERSION.plumpkg` under its URL, and `search.json` if you
want `plum search`. Any static file server works: a directory behind an
HTTPS server that checks the bearer token, a bucket, or `file://` on a
shared drive. To add a package, run `plum package` in it, copy the
`.plumpkg` to `packages/NAME/VERSION.plumpkg`, and add a version to its
index file with the sha256 `plum package` printed, its `dependencies`
(from its `plum.toml`) and its `plum` range, as in [Index files](#index-files).

## Publishing

1. Make the package: a `plum.toml` with a name, version, entry, and
   `repository = "https://github.com/OWNER/REPO"`.
2. `plum package` checks it: the manifest, `plum check` on every `.plum`
   file (installing its dependencies first), the file set and the size.
   It writes `NAME-VERSION.plumpkg` and prints its sha256.
3. Tag the release in your repository and push the tag.
4. `plum publish` (or `plum publish --tag TAG`; the default is
   `vVERSION`, or `NAME-vVERSION` for a package below the top of its
   repository) runs the same checks and prints a link that opens a
   prefilled publish request on plumlang/registry: the package, the
   repository, the tag, and the package's directory if it isn't at the
   top. Submit it while signed in to GitHub.

A workflow in plumlang/registry checks out the tag, runs the latest
released `plum package` on it (in the package's directory), checks that the name is free (or that you
own it) and that the version is new and higher than the last, then
commits the bundle and the index, and replies on the issue. The bundle
Orchard serves is the one it built, not one you uploaded.

### Several packages in one repository

A repository can hold many packages, one directory each, each with its
own `plum.toml` whose `repository` is the repository's URL:

```text
packages/                 https://github.com/plumlang/packages
  slugify/plum.toml       name = "slugify"
  weather/plum.toml       name = "weather"
```

Each package is published on its own. Run `plum publish` in the
package's directory: it finds the top of the repository (the nearest
directory above with a `.git`), puts the package's directory
(`slugify`) in the link, and suggests the tag `NAME-vVERSION`
(`slugify-v1.0.0`), so every package has its own tags. `--tag TAG` still
chooses another tag, and `--directory DIR` another directory (a path from
the top, for when `plum publish` runs outside a git checkout).

The registry checks the directory: a relative path of plain parts (no
`..`, no leading `/`, no backslashes, no parts starting with `.`), with no
symbolic link on the way or in the package, and a `plum.toml`. It runs
`plum package` there, and records the directory in the index.
[plumlang/packages](https://github.com/plumlang/packages) is such a
repository, with a script that tags a package and opens its request.

**Yanking.** An owner opens a "yank" issue on plumlang/registry. The
version stays installable from lock files that already have it, but is
never chosen again. Versions are never deleted or replaced.

## How it is built

The commands are a Plumlang program built into `plum`,
`src/stdlib/plum/plum_orchard.plum`, using `net.http`, `json`, `fs` and
`hash`: the registries, the resolver, the lock file and the cache. What must be C is in `src/orchard/`: the TOML subset, the
manifest and lock file, versions, ranges, names and paths, finding a
package for `seed` (`packages.c`, used by the loader), and an internal
module, `plum.pkg`, that gives the program those, plus `plum check`.
Internal modules (`plum.*`) can be seeded only by modules built into
`plum`. The tests are `tests/orchard.sh`, which builds an index from
`tests/orchard/packages` and runs every command against it offline, and
the unit tests in `tests/unit/test_orchard.c`. `tests/orchard.sh` also
serves a private registry that needs a token over local HTTP
(`tests/orchard/serve.py`), when `python3` is there.
