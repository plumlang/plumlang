# Stability policy

This page says what you can rely on across Plumlang 2.x releases, what may
change, and how a change reaches you. It applies from 2.6.0 until 3.0.

The short version: a program that works on 2.x keeps working on later 2.x
releases. When something you use has to change, you get a warning for at
least one minor release first, and the CHANGELOG says what to write
instead. Security fixes are the one exception. 3.0 may break things, and
will come with an upgrade guide.

## Version numbers

A version is `MAJOR.MINOR.PATCH`, for example `2.4.1`.

| Release | Example | What it may contain |
|---|---|---|
| Patch | 2.4.0 → 2.4.1 | Fixes only. No new features. No change in behaviour beyond the fix. |
| Minor | 2.4 → 2.5 | New features, fixes, deprecations, and removals that were deprecated in an earlier minor release. |
| Major | 2.x → 3.0 | Anything, with an upgrade guide. |

Every release is a signed tag and has a section in
[CHANGELOG.md](../CHANGELOG.md). How a release is cut is in
[releasing.md](releasing.md).

## What is stable in 2.x

These are promises. Breaking one in a 2.x release, outside the rules below,
is a bug: please [report it](https://github.com/plumlang/plumlang/issues/new?template=bug_report.yml).

1. **The language.** Syntax and meaning as [spec.md](spec.md) describes
   them. A program that `plum check` accepts keeps being accepted and keeps
   meaning the same thing. Sections marked **(planned for 3.0)** are not
   covered until they are implemented.
2. **The standard library.** Every module, type, function and method in
   [docs/stdlib](stdlib/README.md): its name, its parameters and their
   types, its return type, and the errors it throws. New functions and new
   optional parameters may be added.
3. **The `plum` command.** Commands, flags, exit codes, and output meant for
   programs (`--json` and other machine-readable formats). Flags may be
   added.
4. **Error codes.** As [errors.md](errors.md) already says, a code never
   changes meaning, and a retired code is never reused. The code a mistake
   gets is stable.
5. **Package files.** `plum.toml`, `plum.lock` and the registry formats in
   [orchard.md](orchard.md). A newer `plum` reads the files an older one
   wrote.
6. **The JavaScript API** of the WebAssembly build
   ([playground.md](playground.md#the-api)), published on npm as
   `@plumlang/plumlang`.
7. **The embedding API** (`libplum`, the C headers in `include/plum/`),
   once it ships ([#129](https://github.com/plumlang/plumlang/issues/129)).
   Its own page will say which headers are public. A program written for it
   keeps compiling against later 2.x releases (source compatibility).

## What is not stable

These may change in any minor release, without a deprecation period. A
change that users will notice still gets a CHANGELOG entry.

- **The bytecode.** Instructions, their encoding and the output of
  `plum dis` change whenever the VM gets faster (2.3 added typed instructions, for example).
  Bytecode is never written to disk: `plum` compiles from source every
  time, so nothing you keep depends on it. Don't build tools that parse
  `plum dis`.
- **The wording of messages.** Error and warning text, hints and stack
  trace layout get clearer over time. Match on the error code, not the
  text.
- **New warnings.** A minor release may warn about code it didn't warn
  about before. Warnings never stop a program from running.
- **`plum fmt` output.** The formatter may lay code out differently in a
  minor release (listed under **Changed**), never in a patch release. If
  you check formatting in CI, pin the `plum` version.
- **Performance.** Programs usually get faster, but speed and memory use
  are not part of the contract.
- **The language server.** Features are added and improved in any release.
- **Anything not documented.** C functions in `src/`, undocumented stdlib
  functions, environment variables and files not described in the docs.

## How a stable thing changes

Most changes add something and break nothing. When something stable has to
change or go away, it takes at least two minor releases:

1. **Deprecate (release N).** The old form still works. `plum check` and
   `plum run` print a warning with its own `W` code in
   [errors.md](errors.md). The entry says what to write instead and the
   earliest release that may remove the old form. The CHANGELOG lists it
   under **Deprecated**. The docs and the spec mark it deprecated in the
   same pull request.
2. **Remove (release N+1 or later).** The old form becomes an error, or
   behaves the new way. The CHANGELOG lists it under **Changed**, with a
   migration note: what breaks, and what to write instead.

The release's introduction lists every change of this kind in one place,
as 2.5.0's does under "Some behaviour changes on purpose". Users should be
able to read that list and know whether their code is affected.

A change to the language or to a stable API also needs a proposal and a
maintainer's decision ([GOVERNANCE.md](GOVERNANCE.md)).

### Changes that need no deprecation period

Some changes are allowed in a minor release with only a **Changed** entry
and a migration note:

- **The implementation disagreed with the spec or the docs.** Fixing it is
  a bug fix, even if a program relied on the old behaviour. For example,
  2.4.0 made `join` throw `ValueError`, as spec 11.4 says, instead of
  `IndexError`.
- **A mistake that already failed at run time is now caught by
  `plum check`.** The program was already broken; it now fails earlier.
  2.5.0 did this for calling a function that may be none (E0408).
- **A new built-in name that your own names shadow.** 2.5.0 added `deque`,
  `heap` and `counter`; a program's own names still win.

A minor release does not make an existing valid name a reserved word. New
syntax uses a word that can't clash with existing programs, or waits for
3.0.

### Security fixes

A security fix may break behaviour in any release, patch releases
included, without a deprecation period, when keeping the old behaviour
would leave users exposed. 2.4.0 did this: `net.http` started refusing
header values with CR, LF or NUL to close a header-injection flaw. The
CHANGELOG lists such a fix under **Security**, says what changed and what
to do. Vulnerabilities are reported and handled as
[SECURITY.md](SECURITY.md) describes.

## Which releases get fixes

| Release line | Gets |
|---|---|
| The newest minor (for example 2.5.x while 2.5 is newest) | Patch releases for crashes, memory-safety bugs, wrong results, security problems, and regressions from the previous release. |
| The minor before it | Critical security fixes only. |
| Older | Nothing. Upgrade with `plum upgrade`. |

This matches the supported versions in [SECURITY.md](SECURITY.md). Other
fixes go to `main` and ship in the next minor release.

### How a patch release is made

Patch releases come from a maintenance branch, not from `main`. 2.4.1 was
made this way:

1. The fix lands on `main` first, through a normal pull request.
2. The maintenance branch `release-X.Y` is cut from the signed tag
   `vX.Y.0`, the first time a patch is needed.
3. A pull request into `release-X.Y` cherry-picks the fix
   (`git cherry-pick -x`), bumps the version, and adds the
   `## vX.Y.Z` CHANGELOG section. It carries the fix and nothing else.
4. A maintainer tags `release-X.Y` with `git tag -s vX.Y.Z`. The release
   workflow runs from any tag, as [releasing.md](releasing.md) describes.
5. A second pull request copies the CHANGELOG section to `main`, so
   `main`'s history has every release.

## What 3.0 may break

3.0 ([milestone](https://github.com/plumlang/plumlang/milestone/10)) is
where the spec is frozen and the larger changes land. It may:

- remove everything deprecated in 2.x;
- change the language where the 2.x design turned out wrong, each change
  with a proposal;
- implement the sections of the spec marked **(planned for 3.0)**, such as
  isolates and workers, which may change how tasks and shared values
  behave;
- change the embedding API, including its binary interface;
- re-encode the bytecode (this never affects your programs).

3.0 will ship with an upgrade guide that lists every breaking change and
what to write instead. Where a change can be made by a tool, `plum` will
offer to make it. The last 2.x minor release gets critical security fixes
for six months after 3.0.0.

After 3.0, the same rules apply to 3.x, with this page updated for it.
