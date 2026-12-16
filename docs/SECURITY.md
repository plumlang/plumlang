# Security Policy

## Supported versions

Before 1.0, only the latest release and `main` get security fixes. From 1.0
on:

| Version | Supported |
|---|:-:|
| latest `v*` release | ✅ |
| previous minor release | ✅ (critical only) |
| older | ❌ |

Patch releases are made from a maintenance branch; see the
[stability policy](stability.md#which-releases-get-fixes).

## Reporting a vulnerability

Please **don't** open a public issue for security problems.

Use one of:

1. **GitHub Security Advisory** (preferred):
   <https://github.com/plumlang/plumlang/security/advisories/new>
2. **Email:** `hello@elixpo.com`

You can expect:

- An acknowledgement within **3 working days**.
- A first triage opinion ("we agree this is X severity") within **7 days**.
- A fix or mitigation plan within **30 days**, faster for high-severity
  issues. We'll keep you in the loop the whole way.
- Credit in the release notes (unless you'd rather stay anonymous).

## Scope

In scope:

- Memory-safety bugs in the runtime reachable from a Plumlang program
  (out-of-bounds access, use-after-free, double free, uninitialised reads).
- Escapes from any sandbox or permission the runtime promises.
- Bugs in the `net` and `http` modules that let a remote peer crash the
  process, read its memory or run code.
- Malicious input to the compiler (a source file) that corrupts memory.
- Tampering with official release binaries or the install scripts.

Out of scope (but still please tell us, just lower priority):

- A Plumlang program that deliberately exhausts memory or loops forever.
- Bugs in third-party programs written in Plumlang.
- What C code does once a program calls it through foreign functions
  ([ffi.md](ffi.md)), which run only with `--allow-ffi`. Foreign functions
  running *without* it, or in a sandboxed run, is in scope.

## Fuzzing

The lexer, parser, checker, compiler and VM, and the modules that read
untrusted input (`json`, `yaml`, `xml`, `markdown`, `template`, `regex`,
`bigint`, `decimal`, `compress`, `net.http`, `websocket`, interpolation
formats) have libFuzzer targets under [`tests/fuzz`](../tests/fuzz/README.md),
built with AddressSanitizer and UndefinedBehaviorSanitizer. CI runs each
one for a minute on every pull request and for an hour every night
([fuzz.yml](../.github/workflows/fuzz.yml)); `make fuzz` runs them locally.

### ClusterFuzzLite

[ClusterFuzzLite](https://google.github.io/clusterfuzzlite/) runs the same
targets in this repository's own CI (issue #253), built by
[`.clusterfuzzlite/`](../.clusterfuzzlite) through `oss-fuzz-build.sh` in
OSS-Fuzz's build image, with AddressSanitizer and with
UndefinedBehaviorSanitizer:

- [cflite-pr.yml](../.github/workflows/cflite-pr.yml): on a pull request
  to `main` that changes the sources, the targets it affects are fuzzed for
  five minutes, starting from the shared corpus.
- [cflite-batch.yml](../.github/workflows/cflite-batch.yml): every day,
  every target is fuzzed for an hour in total, which grows the corpus.
- [cflite-cron.yml](../.github/workflows/cflite-cron.yml): every day, the
  corpus is pruned and a coverage report is made.

The corpus, the latest builds and the coverage reports are kept as GitHub
Actions artifacts of those runs (ClusterFuzzLite's default); a crash fails
the run and its input is uploaded as an artifact, to reproduce with the
target as `tests/fuzz/README.md` says.

### OSS-Fuzz

The repository is ready for Google's [OSS-Fuzz](https://google.github.io/oss-fuzz/),
which fuzzes open-source projects without end and reports what it finds
privately (issue #253). OSS-Fuzz's own files for Plumlang
(`projects/plumlang/` in [google/oss-fuzz](https://github.com/google/oss-fuzz))
only clone this repository and run

```sh
sh tests/fuzz/oss-fuzz-build.sh
```

which builds every target with the compilers, sanitizer flags and fuzzing
engine (libFuzzer, AFL++, Honggfuzz) that OSS-Fuzz sets in `CC`, `CXX`,
`CFLAGS`, `CXXFLAGS` and `LIB_FUZZING_ENGINE`, and puts them in `$OUT` as
`fuzz_NAME`, each with a seed corpus zipped from
[`corpus.sh`](../tests/fuzz/corpus.sh), the libFuzzer options of
`tests/fuzz/run.sh` and, for the targets that read source text, the
dictionary `plum.dict`. The `fuzz / OSS-Fuzz build` CI job runs the script
with the environment of OSS-Fuzz's AddressSanitizer build and runs every
target on its seeds, so a change that would break that build fails here
first.

Plumlang is not in OSS-Fuzz yet: a project joins when OSS-Fuzz accepts the
pull request that adds it. Once it does, a crash OSS-Fuzz finds is a
security report like any other: it is fixed as the [scope](#scope) above
says, and the input, made small, becomes a test under `tests/lang`.

## Verifying a release

Every GitHub release is built and published by the
[Release workflow](../.github/workflows/release.yml) from a signed tag;
nothing is uploaded by hand. Each release carries:

- `SHA256SUMS`: the SHA-256 of every file in the release.
- `SHA256SUMS.sigstore.json`: a keyless [Sigstore](https://www.sigstore.dev)
  signature of `SHA256SUMS`. There is no long-lived key: the signing
  certificate names the workflow and the tag that ran it, and the
  signature is recorded in the public Rekor transparency log.
- A [build attestation](https://docs.github.com/actions/security-for-github-actions/using-artifact-attestations)
  for every file, which proves it was built by the workflow from the tagged
  commit.
- `plum-X.Y.Z.spdx.json`: an [SPDX 2.3](https://spdx.dev) software bill of
  materials for `plum`: Plumlang itself and the third-party code built into
  it, with versions and licences: Mbed TLS and TF-PSA-Crypto from
  `vendor/mbedtls`, SQLite from `vendor/sqlite`, and the other components in
  `LICENSES/notices/notice-board`.

To check a download, put it next to `SHA256SUMS` and
`SHA256SUMS.sigstore.json` from the same release, then:

```sh
# 1. SHA256SUMS was signed by the release workflow for this tag
#    (cosign 3 or later: https://docs.sigstore.dev/cosign/system_config/installation/)
cosign verify-blob SHA256SUMS --bundle SHA256SUMS.sigstore.json \
  --certificate-identity https://github.com/plumlang/plumlang/.github/workflows/release.yml@refs/tags/vX.Y.Z \
  --certificate-oidc-issuer https://token.actions.githubusercontent.com

# 2. the file matches SHA256SUMS
sha256sum --check --ignore-missing SHA256SUMS      # macOS: shasum -a 256 --check --ignore-missing SHA256SUMS

# 3. optionally, the build attestation (GitHub CLI)
gh attestation verify plum-X.Y.Z-linux-x86_64.tar.gz --repo plumlang/plumlang
```

Steps 1 and 2 together, or step 3 alone, are enough to trust a file:
the first needs only `cosign`, the second only `gh`. The install scripts
(`install.sh`, `install.ps1`) check the archive against `SHA256SUMS`
for you, but not the signature.

Tags are signed (`git tag -s`), and the release workflow refuses a tag
that GitHub doesn't show as verified. In a clone,
`git verify-tag vX.Y.Z` checks the signature with the maintainer's key.
Releases up to and including 2.4.0 have attestations but no Sigstore
signature or SBOM.
