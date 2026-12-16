<!-- SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 -->
# Fuzz targets

libFuzzer targets that feed `plum` arbitrary input, under AddressSanitizer
and UndefinedBehaviorSanitizer (issue #86). No input may crash, hang, leak
or corrupt memory; every failure must be a clear error.

| Target | Input | Through |
|---|---|---|
| `lexer` | source text | the lexer |
| `parser` | source text | lexer, parser, `plum ast` printer |
| `check` | source text | name resolution, type checking, flow checks, compiler, `plum dis` |
| `run` | source text | all of the above, then the VM: sandboxed, at most 200,000 steps and 256 MB |
| `json` | JSON text | `json.parse`, the `Json` methods, `json.stringify` (which must read back) |
| `format` | a value and a format | interpolation formats (`"{x:>10.2f}"`, spec 4.10) |
| `http` | network bytes | the `net.http` server (as requests), its client (as a response), `parse_url`, `parse_query` |
| `inflate` | gzip, zlib or DEFLATE data (the first byte picks the format) | the inflater of `compress` and `archive`, under a 1 MiB output limit; what decompresses must compress and read back the same |
| `bigint` | the text of an integer | `bigint.parse` in bases 2 to 36, printing and reading back, and the arithmetic on what parses |
| `regex` | a pattern line, then text | every `regex` function, which must agree with each other |
| `decimal` | the text of a decimal number | `Decimal(text)`, printing and reading back, the arithmetic and every rounding mode on what parses |
| `yaml` | YAML text | `yaml.parse_all`, `yaml.parse`, `yaml.stringify` (which must read back) |
| `xml` | XML text | `xml.parse` (with and without `keep_space`), the tree helpers, `xml.stringify` (which must read back) |
| `markdown` | Markdown text | `markdown.to_html`, safe (no raw tag or `javascript:` link may come out) and with `html: good` |
| `template` | template text | `template.render_text`, and `check` and `render` with includes |
| `websocket` | network bytes | the frame parser in C (`src/stdlib/websocket.c`) with its invariants, then the `websocket` server (as a client's frames) and client (as a server's frames) |

Run them with clang (Linux or macOS):

```bash
make fuzz                         # each target for 60 s
make fuzz FUZZ_TIME=600           # longer
make fuzz FUZZ_TARGETS="run json" # some of them
make fuzz FUZZ_CC=clang-18        # another clang
make fuzz-build                   # only build build/fuzz/fuzz-NAME
```

Seeds come from the repository's tests and examples (`corpus.sh`); what a
run finds is kept in `build/fuzz/corpus/NAME` for the next one. A failure
is saved in `build/fuzz/crashes/NAME/` and its log in
`build/fuzz/fuzz-NAME.log`. Reproduce one with
`build/fuzz/fuzz-NAME build/fuzz/crashes/NAME/crash-...`; then fix the
code, never the target, and add the input (made small) as a golden test
under `tests/lang`.

`oss-fuzz-build.sh` builds the same targets for
[OSS-Fuzz](https://google.github.io/oss-fuzz/), with the compilers, flags
and fuzzing engine it sets in the environment, into `$OUT` with their
seed corpora, options and dictionaries; see
[docs/SECURITY.md](../../docs/SECURITY.md#oss-fuzz). The Makefile takes the
same knobs: `FUZZ_CFLAGS` and `FUZZ_LDFLAGS` for the sanitizers,
`LIB_FUZZING_ENGINE` for the engine (`-fsanitize=fuzzer` by default) and
`FUZZ_LD` for the linker.

[ClusterFuzzLite](https://google.github.io/clusterfuzzlite/) uses the
same script (`.clusterfuzzlite/build.sh`) to fuzz pull requests and to
fuzz every day in CI, keeping its corpus between runs; see
[docs/SECURITY.md](../../docs/SECURITY.md#clusterfuzzlite).

The `run` target uses `PlumRunOptions` limits that the command line does
not offer: `max_steps`, `max_memory` and `sandbox` (no files, network,
commands or sleeping), so a fuzzed program can neither touch the machine
nor run forever.
