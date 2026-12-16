# Maintaining Plumlang

For the people who take Plumlang forward: where everything is, how a change
gets from a branch to users, what needs a person, and what comes next.
[CONTRIBUTING.md](../CONTRIBUTING.md) covers building, testing and the pull
request checks; this page assumes it.

State at the time of writing (December 2026): **2.3.0** is released (the
fast-VM release). Next are the milestones
[2.4: Language polish](https://github.com/plumlang/plumlang/milestone/11) and
[2.5: Batteries](https://github.com/plumlang/plumlang/milestone/9); the
public launch comes with 2.5, and its checklist is
[#206](https://github.com/plumlang/plumlang/issues/206). The long-term plan
is the [roadmap](https://github.com/plumlang/plumlang/issues/36).

## The repositories

| Repository | What | Published as |
|---|---|---|
| [plumlang](https://github.com/plumlang/plumlang) | Compiler, VM, standard library, `plum` CLI, LSP, spec, tests, benchmarks | GitHub releases (archives, .deb, .rpm), Homebrew, winget, Chocolatey, npm (WebAssembly), Docker |
| [plum.elixpo](https://github.com/plumlang/plum.elixpo) | The website: docs (a synced snapshot of this repo's `docs/`), tour, playground, Orchard browser, FAQ | plum.elixpo.com (Cloudflare Pages) |
| [registry](https://github.com/plumlang/registry) | Orchard, the package index | read by `plum add` / `plum install` |
| [branding](https://github.com/plumlang/branding) | Logos, colours, social cards, and the VS Code extension | VS Code Marketplace and Open VSX, publisher `plum-lang` |
| [tree-sitter-plum](https://github.com/plumlang/tree-sitter-plum) | Tree-sitter grammar | npm `@plumlang/tree-sitter-plum` |
| [highlightjs-plum](https://github.com/plumlang/highlightjs-plum) | highlight.js grammar | npm `@plumlang/highlightjs-plum` |
| [pygments-plum](https://github.com/plumlang/pygments-plum) | Pygments lexer | PyPI `pygments-plum` (trusted publishing) |
| [zed-plum](https://github.com/plumlang/zed-plum) | Zed extension | Zed's extension gallery (in review) |
| [setup-plum](https://github.com/plumlang/setup-plum) | GitHub Action | GitHub Marketplace, `plumlang/setup-plum@v1` |
| [homebrew-tap](https://github.com/plumlang/homebrew-tap) | Homebrew formula | `brew install plumlang/tap/plum`, updated by each release |
| [template](https://github.com/plumlang/template) | "Use this template" project, the same as `plum new` | GitHub template |
| [.github](https://github.com/plumlang/.github) | The organisation profile README | github.com/plumlang |
| paper-static-types (private) | The research paper on the 2.3 VM work | arXiv, then a venue |

When a grammar changes (new keyword, new literal form), the same change goes
to tree-sitter-plum, the VS Code grammar in branding, highlightjs-plum,
pygments-plum, the Zed extension, sublime-plum and plum-mode (Emacs);
`tests/highlight.sh` checks them against one shared sample.

## Inside plumlang

The pipeline is lexer → parser → checker → bytecode compiler → VM, one
directory each under `src/` (CONTRIBUTING.md has the table). Things that are
easy to miss:

- **The bytecode is typed.** The checker has proven every operand's type, so
  the compiler picks typed instructions and the VM never checks a type.
  `docs/bytecode.md` lists every instruction; `tests/bytecode-documented.sh`
  fails if an instruction isn't emitted, run and documented, or if the
  liveness pass (`src/compiler/moves.c`) doesn't know an instruction that
  reads a local.
- **Bytecode never changes while it runs.** No quickening, no inline caches,
  nothing on the C stack between instructions, no thread-locals. This keeps
  the planned isolates (#133, spec section on concurrency) possible: several
  threads will share compiled code.
- **Memory is reference counting with copy-on-write.** `plum_obj_unique()`
  (count 1, not frozen) is the one test for "may change in place".
- **Two value layouts.** 16-byte values are the default; `make NANBOX=1`
  builds 8-byte NaN-boxed values. CI tests both. Code reads values only
  through the accessors in `src/vm/value.h`.
- **Some of the CLI is written in Plumlang.** `plum new`, `add`, `install`,
  `package`, `publish`, `search` live in `src/stdlib/plum/plum_orchard.plum`,
  embedded into the binary: after editing a file in `src/stdlib/plum/`, run
  `make stdlib-embed` (CI checks it is current).
- **Error messages are a contract.** Golden tests compare messages, lines and
  stack traces byte for byte. Every error code is documented in
  `docs/errors.md` (`tests/errors-documented.sh` checks).
- **Performance work is measured, kept or rejected, and written down** in
  `bench/README.md`, including what didn't work ("What was tried"). The
  `bench` CI check times a pull request against `main` built in the same job
  and fails on a 15% (and 0.02 s) regression.

## Getting a change to users

1. Pull request to `main`, with DCO sign-off (`git commit -s`), a line under
   `## Unreleased` in CHANGELOG.md, docs and tests in the same PR. CI runs
   builds on Linux, macOS and Windows, sanitizers, fuzzers, WebAssembly, both
   value layouts, formatting and the paired benchmark.
2. Squash-merge when green. Two bot checks, `review / review` and
   `remember / remember`, come from the Elixpoo workflows (`elixpo/agent.elixpo`)
   and have known crashes; they don't block a merge.
3. **Release**: follow [docs/releasing.md](releasing.md). In short: bump
   `include/plum/version.h` and `CMakeLists.txt`, turn `## Unreleased` into
   `## vX.Y.Z — date` with a short introduction, merge, then
   `git tag -s vX.Y.Z && git push origin vX.Y.Z`. The Release workflow
   builds eight archives and the .deb and .rpm packages, checks each on a
   clean runner or container, publishes the
   release, updates Homebrew, opens the winget PR, pushes the Chocolatey
   package for moderation, publishes npm; the Docker
   workflow then pushes `elixpo/plumlang` and `ghcr.io/plumlang/plum`.
   Run a dry run first: Actions › Release › Run workflow on the release branch.
4. **Website**: in plum.elixpo, `node scripts/sync-docs.mjs <plumlang checkout at the tag>`
   (put `plum.js`/`plum.wasm` from the release's `plum-X.Y.Z-wasm.tar.gz`
   into the checkout's `build/wasm/` first to update the playground), open a
   PR, merge, then `npm run build && npm run deploy`.
5. Announce in [Discussions](https://github.com/plumlang/plumlang/discussions)
   (Announcements).

Things that have gone wrong before:

- **winget**: "the forked repository could not be synced" means the
  publishing account's fork of `microsoft/winget-pkgs` is behind. Sync it
  (`gh repo sync OWNER/winget-pkgs --force`) and re-run the failed job.
- **Chocolatey**: the `chocolatey` job never fails the release. If it
  didn't push (Chocolatey down, or the secret missing), push the `.nupkg`
  from the run's `chocolatey` artifact by hand (packaging/README.md), or
  re-run the job. Each version waits in moderation before it is listed.
- **npm** can take a few minutes to show a new version after publishing.
- **GHCR** packages are private when first created; set
  `ghcr.io/plumlang/plum` public in the package settings (done for 2.3.0).

## Accounts, secrets and what needs a person

Secret *names* only; the values are with the organisation owners.

| Where | Secrets | Used for |
|---|---|---|
| Org secrets | `NPM_TOKEN` | npm `@plumlang/*` |
| | `DOCKERHUB_USERNAME`, `DOCKERHUB_TOKEN` | Docker Hub `elixpo/plumlang` |
| | `CLOUDFLARE_ACCOUNT_ID`, `CLOUDFLARE_API_TOKEN` | the website |
| | `ELIXPOO_*`, `ELIXPO_POLLINATIONS_API_KEY`; variables `ELIXPO_GITHUB_PROJECT_*` | the Elixpoo triage/review bots and the org project board |
| plumlang repo | `HOMEBREW_TAP_TOKEN`, `WINGET_TOKEN`, `CHOCOLATEY_API_KEY` | the release workflow's Homebrew, winget and Chocolatey steps |
| branding, `vscode` environment | `VSCE_PAT`, `OVSX_PAT` | publishing the VS Code extension |
| pygments-plum, `pypi` environment | (trusted publishing, no token) | PyPI |

The website's `.env` is committed encrypted with sops/age; the plaintext
`.env.local` is never committed.

Decisions that need the lead maintainer (GOVERNANCE.md): licensing and
commercial terms, security disclosures, publication (including the paper),
repository transfers and project status. Language changes, and the other
larger changes listed in [proposals/README.md](proposals/README.md), go
through a proposal in `docs/proposals/`; language changes then land as a
change to `docs/spec.md`.

## Outside the organisation

Plumlang is listed or submitted in other projects; the authoritative tracker
is kept by the lead maintainer. As of this writing:

- **Live**: VS Code Marketplace, Open VSX (verified namespace), Homebrew tap,
  npm, PyPI, Docker Hub and GHCR, aqua and mise, the GitHub Marketplace,
  Tree-sitter's list of parsers, highlight.js's supported languages,
  Microsoft's list of language servers, PLDB, Rosetta Code (category and the
  first tasks; 48 solutions are prepared).
- **In review**: nixpkgs (approved, waiting to be merged), winget, Zed,
  Helix, Attempt This Online, awesome-c, awesome-programming-languages.
- **Upstream bug** found while building Plumlang: LLVM
  [#245675](https://github.com/llvm/llvm-project/issues/245675), a Mach-O LTO
  symbol clash.
- **Waiting for more users** (about 100 stars or real usage): Neovim
  (nvim-lspconfig, nvim-treesitter, mason), GitHub Linguist, Shiki, Pygments
  core, Homebrew core.

Several of these projects have rules about AI-assisted contributions (Zed,
nixpkgs, LLVM and others): read a project's AI policy and contributing guide
before opening a PR there, and answer reviewers yourself.

## What comes next

- **2.4: Language polish** (14 open issues, #190–#203): `throw` as an
  expression, tuples, one-line `match`, ranges that count down, raw strings,
  list helpers, better diagnostics. Most came from writing real programs.
- **2.5: Batteries** (14 issues): `regex`, `datetime`, `process`/`env`,
  `random`/`log`/`cli`, `sqlite`, compression, `yaml`, `collections`,
  `template`, `markdown`, a C FFI, the embedding API (`libplum`), Orchard 1.0
  and `plum doc`.
- **3.0: Native and ready**: a native compiler, isolates (multicore without a
  global lock), a debugger, a profiler, and a frozen spec. #123's write-up in
  bench/README.md recommends register-form arithmetic as part of 3.0's
  bytecode re-encoding rather than a separate register VM.
