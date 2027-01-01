<p align="center">
  <a href="https://plum.elixpo.com"><img src="https://raw.githubusercontent.com/plumlang/plum.elixpo/main/public/banner.jpg" alt="Elixpo x Plumlang: a new programming language, built in the open" width="100%"></a>
</p>

<h1 align="center">Plumlang</h1>

<p align="center">
  <strong>Reads like English. Runs fast. Ships as one binary.</strong><br>
  A statically typed, memory-safe programming language written in C, with no garbage-collector pauses,<br>
  an HTTP server built in, and every tool in a single dependency-free <code>plum</code> binary. An <a href="https://elixpo.com">Elixpo</a> production.
</p>

<p align="center">
  <a href="https://plum.elixpo.com"><img alt="Website" src="https://img.shields.io/badge/Website-plum.elixpo.com-6b3fa0?style=for-the-badge&logo=googlechrome&logoColor=white"></a>
  <a href="https://plum.elixpo.com/docs/"><img alt="Documentation" src="https://img.shields.io/badge/Docs-read_the_guide-6b3fa0?style=for-the-badge&logo=readthedocs&logoColor=white"></a>
  <a href="https://plum.elixpo.com/playground/"><img alt="Playground" src="https://img.shields.io/badge/Playground-try_it_now-ff7a59?style=for-the-badge&logo=webassembly&logoColor=white"></a>
  <a href="https://plum.elixpo.com/docs/install/"><img alt="Install" src="https://img.shields.io/badge/Install-one_command-24292f?style=for-the-badge&logo=gnubash&logoColor=white"></a>
</p>

<p align="center">
  <a href="https://github.com/plumlang/plumlang/actions/workflows/build.yml"><img alt="Build" src="https://github.com/plumlang/plumlang/actions/workflows/build.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/plumlang/plumlang/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/plumlang/plumlang?style=flat-square&label=release&color=6b3fa0"></a>
  <a href="https://github.com/plumlang/plumlang/blob/main/LICENSE"><img alt="Licence: Apache-2.0" src="https://img.shields.io/badge/licence-Apache--2.0-6b3fa0?style=flat-square"></a>
  <a href="https://marketplace.visualstudio.com/items?itemName=plum-lang.plum-lang"><img alt="VS Code extension" src="https://img.shields.io/badge/VS_Code-extension-007acc?style=flat-square&logo=data:image/svg%2bxml;base64,PHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI+PHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0xNyAyIDcgMTEgMyA4IDEgOXY2bDIgMSA0LTMgMTAgOSA0LTJWNHoiLz48L3N2Zz4="></a>
  <a href="https://github.com/plumlang/plumlang/discussions"><img alt="Discussions" src="https://img.shields.io/badge/discussions-join-24292f?style=flat-square&logo=github"></a>
  <a href="https://discord.gg/j22vEqEy4b"><img alt="Discord" src="https://img.shields.io/badge/discord-chat-5865f2?style=flat-square&logo=discord&logoColor=white"></a>
</p>

---

## About

Plumlang (Plum for short) is a statically typed programming language with a
syntax that reads like plain English, written from scratch in C11 with no dependencies. Programs
are checked for type errors before they run, compiled to typed bytecode, and
run on a small virtual machine. Memory is managed by reference counting with
copy-on-write values, so it is freed the moment it is no longer used: no
garbage collector, no pauses, no manual `free`.

New here? The [FAQ](https://plum.elixpo.com/docs/faq/) answers what people ask first.

```plum
seed net.http

root GREETING = "Hello"

tree Greeter {
    name: str
    branch greet() -> str => "{GREETING}, {self.name}!"
}

plant app = http.server()
app.get("/hello/:name", (req) => http.text(Greeter(req.params["name"]).greet()))
app.listen(8080)
```

## Features

| | |
|---|---|
| **Easy to read and write** | A small set of keywords, and error messages with the file, line, column, what is wrong and how to fix it. |
| **Statically typed** | Types are inferred; optionals (`T?`, `??`, `?.`) take the place of null crashes. |
| **Memory-safe** | Bounds-checked collections and a runtime no program can corrupt; tested under AddressSanitizer and UndefinedBehaviorSanitizer. |
| **Object-oriented** | Classes (`tree`), single inheritance, traits, operator methods, `to_str` and `equals`. |
| **Expressive** | Closures, `map` / `filter` / `reduce`, kinds with `match`, `try` / `catch` / `finally`, modules. |
| **Concurrent** | Tasks (`spawn`) and channels on one thread, with an event loop over epoll, kqueue or WSAPoll. |
| **Batteries included** | `math`, `str`, `io`, `os`, `time`, `fs`, `path`, `json`, `toml`, `csv`, `base64`, `hex`, `utf8`, `hash`, `uuid`, `semver`, `url`, `crypto`, `diff`, `html`, `mime`, `net` (TCP, UDP, DNS, TLS), and an HTTP server and client. |
| **One binary** | A single `plum` for Linux, macOS and Windows, built with GCC, Clang or MSVC. |

## Install

```bash
curl -fsSL https://plum.elixpo.com/install.sh | sh     # Linux and macOS
irm https://plum.elixpo.com/install.ps1 | iex          # Windows (PowerShell)
brew install plumlang/tap/plum                         # Homebrew
sudo apt install ./plum_X.Y.Z-1_amd64.deb              # Debian, Ubuntu (.deb from the release)
sudo dnf install ./plum-X.Y.Z-1.x86_64.rpm             # Fedora, RHEL (.rpm from the release)
docker run --rm -v "$PWD":/src elixpo/plumlang run app.plum   # Docker
```

The installers check every download against the release's `SHA256SUMS`; see
[the install guide](https://plum.elixpo.com/docs/install/) for versions and
install locations. The `.deb` and `.rpm` packages for x86_64, arm64 and
riscv64 are attached to every
[release](https://github.com/plumlang/plumlang/releases/latest)
([how to install them](docs/releasing.md#installing)).
Every release is signed with Sigstore, has build
attestations and an SPDX bill of materials:
[how to verify a download](docs/SECURITY.md#verifying-a-release). To try Plumlang without installing anything, use the
[playground](https://plum.elixpo.com/playground/). To build from source you
need a C11 compiler and `make`:

```bash
git clone https://github.com/plumlang/plumlang
cd plumlang
make                         # builds ./plum
./plum run examples/bank.plum
```

On Windows with MSVC, use CMake: `cmake -B build && cmake --build build --config Release`.

## Usage

```bash
plum                                # the interactive prompt (REPL), see docs/repl.md
plum run program.plum [args...]     # run a program (or a directory with a plum.toml)
plum check program.plum             # report every error without running
plum fmt .                          # format every .plum file here (--check: only list them)
plum fmt --stdin < program.plum     # format standard input to standard output, for editors
plum test                           # run the test_ functions in every *_test.plum, see docs/test.md
plum doc                            # API docs from ## comments, as HTML in doc/, see docs/doc.md
plum stdlib [module]                # list the standard library
plum explain E0402                  # the full explanation of an error code, see docs/errors.md
plum lsp                            # the language server for editors, see docs/lsp.md
plum doctor                         # check the installation: PATH, package cache, TLS, see docs/doctor.md
plum upgrade                        # install the newest release over this plum (--check: only ask), see docs/upgrade.md
plum run --check-leaks program.plum # report objects left alive in reference cycles
plum run --mem-stats program.plum   # report how much memory the program used
```

## Documentation

| | |
|---|---|
| [Specification](docs/spec.md) | The language, section by section. The contract every change follows. |
| [Standard library](docs/stdlib/README.md) | Every module and function, generated from the code. |
| [Error codes](docs/errors.md) | Every compile error, with examples and fixes. |
| [Examples](examples/README.md) | Small complete programs, including a REST API and a multi-file package. |
| [Bytecode](docs/bytecode.md) | The instruction set of the virtual machine. |
| [REPL](docs/repl.md) | The interactive prompt: entries, commands and keys. |
| [Packages](docs/orchard.md) | Orchard: `plum add`, `plum update`, `plum.toml`, `plum.lock` and how it resolves, private registries, publishing, and the registry's formats. |
| [Testing](docs/test.md) | `plum test`: writing tests, running them, and reading the report. |
| [API documentation](docs/doc.md) | `plum doc`: HTML, Markdown and JSON docs of a package from its doc comments, and running their examples. |
| [Language server](docs/lsp.md) | `plum lsp`: what editors get, and how to set it up in each. |
| [pre-commit](docs/pre-commit.md) | The `plum-fmt` and `plum-check` hooks, and a sample `.pre-commit-config.yaml`. |
| [Stability](docs/stability.md) | What stays the same across 2.x releases, how deprecations work, and which releases get fixes. |
| [Playground](docs/playground.md) | Plumlang in the browser: `make wasm`, the npm package [`@plumlang/plumlang`](https://www.npmjs.com/package/@plumlang/plumlang), and the JavaScript API for embedding it. |
| [Embedding](docs/embedding.md) | libplum: running Plumlang inside a C or C++ program, calling its functions and giving it C functions to call. |

The same documentation, with a guided tour, is published at [plum.elixpo.com](https://plum.elixpo.com/docs/).

## Performance

Plumlang runs 1.2 to 2.6 times faster than Python 3.14 on loops, floating-point
arithmetic and text, and about even on deep recursion and method calls
([benchmarks](bench/README.md)). Its HTTP server answers about 120,000
requests a second on one thread, and 10,000 idle connections open in 0.16 s.

How the VM gets its speed from static types, with measurements against
CPython and Node.js, is the subject of the paper
[*Static Types, Fast Bytecode: Compile-Time Specialisation in a
Reference-Counted Virtual Machine*](https://arxiv.org/abs/2612.35530) (arXiv:2612.35530).

## Releases

The current release, **2.6.0**, is on [Releases](https://github.com/plumlang/plumlang/releases):
eight builds for Linux, macOS and Windows, `.deb` and `.rpm` packages, with
`SHA256SUMS`, its Sigstore signature, an SPDX bill of materials and build
attestations, plus the WebAssembly build on npm and a container image on
[Docker Hub](https://hub.docker.com/r/elixpo/plumlang). It is the embedding
and trust release: libplum runs Plumlang inside C and C++ programs
([docs/embedding.md](docs/embedding.md)), the standard library reference is
generated by `plum doc`, `choco install plum` works on Windows, fuzzing runs on
every pull request through ClusterFuzzLite, and there is a
[stability policy](docs/stability.md) and a [proposal process](docs/proposals/README.md).
Nothing changes behaviour; [CHANGELOG.md](CHANGELOG.md) has the details.

## Roadmap

The language, its runtime and its standard library are complete. What comes
next is staged in milestones, each a set of issues with a "done when":

| Milestone | Scope |
|---|---|
| [2.2: Ship and polish](https://github.com/plumlang/plumlang/milestone/7) | The 2.2.0 release, `plum test`, a deeper language server, benchmarks in CI |
| [2.3: Fast VM](https://github.com/plumlang/plumlang/milestone/8) | Typed opcodes, fixed field offsets, cheaper calls: at least 5x Python |
| [2.4: Language polish](https://github.com/plumlang/plumlang/milestone/11) | `throw` as an expression, tuples, ranges that count down, raw strings, list helpers, clearer errors |
| [2.5: Batteries](https://github.com/plumlang/plumlang/milestone/9) | `regex`, `datetime`, `process`, `crypto` and twenty more modules, a C FFI, Orchard 1.0, `plum doc` |
| [2.6: Embedding and trust](https://github.com/plumlang/plumlang/milestone/12) | The embedding API (libplum), stdlib reference pages from `plum doc`, a stability policy and proposal process, Chocolatey, ClusterFuzzLite, a Discord |
| [2.7: Signing and badges](https://github.com/plumlang/plumlang/milestone/13) | Signed Windows builds through SignPath, the OpenSSF Best Practices badge |
| [3.0: Native and ready](https://github.com/plumlang/plumlang/milestone/10) | A native compiler, multicore tasks, a debugger and profiler, a frozen spec |

[#137](https://github.com/plumlang/plumlang/issues/137) is the checklist for
calling Plumlang ready for production; the whole roadmap is
[#36](https://github.com/plumlang/plumlang/issues/36).

## Ecosystem

<p>
  <a href="https://open-vsx.org/extension/plum-lang/plum-lang"><img alt="Open VSX" src="https://img.shields.io/open-vsx/v/plum-lang/plum-lang?style=flat-square&label=Open%20VSX&color=a60ee5"></a>
  <a href="https://github.com/plumlang/homebrew-tap"><img alt="Homebrew" src="https://img.shields.io/badge/brew-plumlang%2Ftap%2Fplum-fbb040?style=flat-square&logo=homebrew&logoColor=white"></a>
  <a href="https://hub.docker.com/r/elixpo/plumlang"><img alt="Docker Hub" src="https://img.shields.io/docker/v/elixpo/plumlang?style=flat-square&label=docker&color=2496ed&logo=docker&logoColor=white&sort=semver"></a>
  <a href="https://www.npmjs.com/package/@plumlang/tree-sitter-plum"><img alt="tree-sitter-plum on npm" src="https://img.shields.io/npm/v/@plumlang/tree-sitter-plum?style=flat-square&label=tree-sitter&color=cb3837&logo=npm"></a>
  <a href="https://www.npmjs.com/package/@plumlang/highlightjs-plum"><img alt="highlightjs-plum on npm" src="https://img.shields.io/npm/v/@plumlang/highlightjs-plum?style=flat-square&label=highlight.js&color=cb3837&logo=npm"></a>
  <a href="https://pypi.org/project/pygments-plum/"><img alt="pygments-plum on PyPI" src="https://img.shields.io/pypi/v/pygments-plum?style=flat-square&label=pygments&color=3775a9&logo=pypi&logoColor=white"></a>
  <a href="https://github.com/plumlang/setup-plum"><img alt="setup-plum" src="https://img.shields.io/badge/setup--plum-v1-2088ff?style=flat-square&logo=githubactions&logoColor=white"></a>
</p>

| | |
|---|---|
| **VS Code** | [Plumlang extension](https://marketplace.visualstudio.com/items?itemName=plum-lang.plum-lang) on the Marketplace: highlighting, errors as you type, hover, go to definition, completion, formatting. |
| **VSCodium, Cursor, Windsurf** | The same extension on [Open VSX](https://open-vsx.org/extension/plum-lang/plum-lang), from the verified `plum-lang` publisher: for every VS Code-based editor that installs from Open VSX (VSCodium, Cursor, Windsurf, Gitpod, Eclipse Theia). |
| **Zed** | [zed-plum](https://github.com/plumlang/zed-plum), in review for Zed's extension gallery; install it now as a dev extension. |
| **Helix** | Built-in support in review ([helix#16493](https://github.com/helix-editor/helix/pull/16493)). |
| **Emacs** | [plum-mode](https://github.com/plumlang/plum-mode): `plum-mode` and the tree-sitter `plum-ts-mode` (Emacs 29+), formatting with `plum fmt`, the language server through Eglot or lsp-mode. Install from GitHub with `package-vc-install` or use-package `:vc`. |
| **Sublime Text** | [sublime-plum](https://github.com/plumlang/sublime-plum): syntax, comment toggling and a build system; the language server through the LSP package. Package Control listing in review ([package_control_channel#9710](https://github.com/sublimehq/package_control_channel/pull/9710)). |
| **JetBrains IDEs** | [jetbrains-plum](https://github.com/plumlang/jetbrains-plum): highlighting and the language server (through LSP4IJ) in IntelliJ IDEA, PyCharm, CLion, GoLand and the other IntelliJ-based IDEs, including the free editions. Install it from the [JetBrains Marketplace](https://plugins.jetbrains.com/plugin/37310-plumlang). |
| **Other editors** | Any editor with LSP support can run `plum lsp`; see [the language server guide](https://plum.elixpo.com/docs/tools/lsp/). Listed among Microsoft's [language server implementations](https://microsoft.github.io/language-server-protocol/implementors/servers/). |
| **Tree-sitter** | [tree-sitter-plum](https://github.com/plumlang/tree-sitter-plum): the grammar for Neovim, Helix, Zed and others; npm `@plumlang/tree-sitter-plum`; listed in Tree-sitter's [List of parsers](https://github.com/tree-sitter/tree-sitter/wiki/List-of-parsers). |
| **Highlighting on the web** | [highlightjs-plum](https://github.com/plumlang/highlightjs-plum) for highlight.js (npm `@plumlang/highlightjs-plum`, listed in highlight.js's [supported languages](https://github.com/highlightjs/highlight.js/blob/main/SUPPORTED_LANGUAGES.md)) and [pygments-plum](https://github.com/plumlang/pygments-plum) for Pygments, Sphinx and MkDocs (PyPI `pygments-plum`). |
| **In JavaScript** | [`@plumlang/plumlang`](https://www.npmjs.com/package/@plumlang/plumlang) on npm: run, check and format Plumlang in Node or the browser (WebAssembly). |
| **CI** | [setup-plum](https://github.com/plumlang/setup-plum): `uses: plumlang/setup-plum@v1` installs a verified `plum` in GitHub Actions. |
| **Packages** | [Orchard](https://plum.elixpo.com/packages/), the package registry: `plum search`, `plum add NAME`. The project's own packages are in [plumlang/packages](https://github.com/plumlang/packages), starting with [`slugify`](https://github.com/plumlang/packages/tree/main/slugify). |
| **pre-commit** | `plum-fmt` and `plum-check` hooks for [pre-commit](https://pre-commit.com), from 2.4.0; see [docs/pre-commit.md](docs/pre-commit.md). |
| **Packages** | [Orchard](https://plum.elixpo.com/packages/), the package index: `plum add`, `plum publish`. |
| **Examples** | Plumlang on [Rosetta Code](https://rosettacode.org/wiki/Category:Plumlang), starting with [Hello world](https://rosettacode.org/wiki/Hello_world/Text#Plumlang) and [FizzBuzz](https://rosettacode.org/wiki/FizzBuzz#Plumlang); listed on [PLDB](https://pldb.io/concepts/plumlang.html). |
| **Try it online** | The [playground](https://plum.elixpo.com/playground/) (with "Open in CodePen"), and soon [Attempt This Online](https://github.com/attempt-this-online/attempt-this-online/pull/176) (in review). |

Published packages (the full list is at [plum.elixpo.com/docs/ecosystem](https://plum.elixpo.com/docs/ecosystem/)):

| Package | Registry | What |
|---|---|---|
| [`@plumlang/tree-sitter-plum`](https://www.npmjs.com/package/@plumlang/tree-sitter-plum) | npm | The Tree-sitter grammar |
| [`tree-sitter-plumlang`](https://crates.io/crates/tree-sitter-plumlang) | crates.io | The Tree-sitter grammar for Rust |
| [`tree-sitter-plum`](https://pypi.org/project/tree-sitter-plum/) | PyPI | The Tree-sitter grammar for Python |
| [`@plumlang/highlightjs-plum`](https://www.npmjs.com/package/@plumlang/highlightjs-plum) | npm | highlight.js support, also on [jsDelivr](https://cdn.jsdelivr.net/npm/@plumlang/highlightjs-plum/dist/plum.min.js) |
| [`pygments-plum`](https://pypi.org/project/pygments-plum/) | PyPI | The Pygments lexer |
| [`@plumlang/plumlang`](https://www.npmjs.com/package/@plumlang/plumlang) | npm | `plum` as WebAssembly for Node and the browser |
| [Plumlang](https://marketplace.visualstudio.com/items?itemName=plum-lang.plum-lang) | VS Code Marketplace, [Open VSX](https://open-vsx.org/extension/plum-lang/plum-lang) (verified) | The editor extension |
| [`plumlang/tap/plum`](https://github.com/plumlang/homebrew-tap) | Homebrew | `brew install plumlang/tap/plum` |
| `Elixpo.Plumlang` | winget | `winget install Elixpo.Plumlang`, in review ([winget-pkgs#490397](https://github.com/microsoft/winget-pkgs/pull/490397)) |
| `plum` | Chocolatey | `choco install plum` ([community repository](https://community.chocolatey.org/packages/plum)) |
| [`elixpo/plumlang`](https://hub.docker.com/r/elixpo/plumlang) | Docker Hub, also `ghcr.io/plumlang/plum` | `docker run --rm -v "$PWD":/src elixpo/plumlang run app.plum` (amd64, arm64, riscv64) |
| [`plumlang/plumlang`](https://github.com/aquaproj/aqua-registry/tree/main/pkgs/plumlang/plumlang) | aqua, mise | `aqua g -i plumlang/plumlang`, `mise use aqua:plumlang/plumlang` |
| `plum` | Nix / NixOS | In review ([NixOS/nixpkgs#592489](https://github.com/NixOS/nixpkgs/pull/592489)); build today with [`packaging/nix`](packaging/README.md#nixpkgs) |
| [`plumlang`](https://github.com/plumlang/asdf-plumlang) | asdf, mise plugin | `asdf plugin add plumlang https://github.com/plumlang/asdf-plumlang.git`, `mise plugin install plumlang https://github.com/plumlang/asdf-plumlang.git`; in asdf's plugin index: coming |
| `plum-bin` | AUR | Coming: the files are ready in [`packaging/aur/plum-bin`](packaging/aur/plum-bin) |
| [`plumlang/setup-plum@v1`](https://github.com/marketplace/actions/setup-plumlang) | GitHub Marketplace | Installs `plum` in CI |

## Repositories

| Repository | Contents |
|---|---|
| [plumlang](https://github.com/plumlang/plumlang) | The language: compiler, virtual machine, standard library, language server, specification and tests (this repository). |
| [plum.elixpo](https://github.com/plumlang/plum.elixpo) | The website at plum.elixpo.com: documentation, packages and the playground. |
| [registry](https://github.com/plumlang/registry) | Orchard, the package index. |
| [packages](https://github.com/plumlang/packages) | Packages kept by the project, one directory each, published on Orchard. |
| [branding](https://github.com/plumlang/branding) | Logos, icons, colours and the VS Code extension. |
| [tree-sitter-plum](https://github.com/plumlang/tree-sitter-plum) | The Tree-sitter grammar. |
| [zed-plum](https://github.com/plumlang/zed-plum) | The Zed extension. |
| [plum-mode](https://github.com/plumlang/plum-mode) | The Emacs major modes. |
| [sublime-plum](https://github.com/plumlang/sublime-plum) | The Sublime Text package. |
| [jetbrains-plum](https://github.com/plumlang/jetbrains-plum) | The JetBrains IDE plugin. |
| [highlightjs-plum](https://github.com/plumlang/highlightjs-plum) | The highlight.js grammar. |
| [pygments-plum](https://github.com/plumlang/pygments-plum) | The Pygments lexer plugin. |
| [setup-plum](https://github.com/plumlang/setup-plum) | The GitHub Action that installs `plum`. |
| [asdf-plumlang](https://github.com/plumlang/asdf-plumlang) | The asdf and mise plugin. |
| [homebrew-tap](https://github.com/plumlang/homebrew-tap) | The Homebrew formula. |

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md) and the rules in
[PREAMBLE.md](PREAMBLE.md); coding agents start at [AGENTS.md](AGENTS.md).
Issues labelled [good first issue](https://github.com/plumlang/plumlang/issues?q=is%3Aopen+label%3A%22good+first+issue%22)
are a good place to begin, and [writing a standard module](docs/stdlib/writing-a-module.md)
walks through adding to the library. Larger changes start with a
[proposal](docs/proposals/README.md); how decisions are made is in
[GOVERNANCE.md](docs/GOVERNANCE.md). Questions go to
[Discussions](https://github.com/plumlang/plumlang/discussions) or
**hello@elixpo.com**; see [SUPPORT.md](SUPPORT.md).

For help in real time, join the [Elixpo Discord](https://discord.gg/j22vEqEy4b).

## Licence

Plumlang is licensed under the [Apache License 2.0](LICENSE), or, as an
alternative, the
[Plumlang Commercial License 1.0](LICENSES/preferred/LicenseRef-Plumlang-Commercial-1.0)
(`Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0`). Anyone may use, modify
and redistribute it under Apache-2.0, commercially or not. The commercial
licence is for those who want a written agreement with Elixpo, for example
for warranty, support, indemnity or trademark terms that Apache-2.0 does not
give: write to **hello@elixpo.com**. Programs you write in Plumlang are
yours. The names and logos are not licensed by either; see
[TRADEMARKS.md](TRADEMARKS.md). Third-party code it includes is listed in
[LICENSES/](LICENSES/). See also [PREAMBLE.md](PREAMBLE.md).

---

<p align="center"><sub>© 2026 Elixpo. Plumlang and the Plumlang logo are trademarks of Elixpo.</sub></p>
