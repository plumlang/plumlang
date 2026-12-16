# Releasing Plumlang

A release is a tag. Pushing `vX.Y.Z` runs
[`.github/workflows/release.yml`](../.github/workflows/release.yml), which
builds every platform, installs each build on a clean machine, and publishes
the GitHub release. Nothing is uploaded by hand.

## Cutting a release

1. Set the version in `include/plum/version.h` (`PLUM_VERSION_MAJOR`,
   `_MINOR`, `_PATCH`) and in `project(plumlang VERSION …)` in
   `CMakeLists.txt`. `sh tools/release/version.sh` checks they agree.
2. In `CHANGELOG.md`, rename `## Unreleased` to `## vX.Y.Z — YYYY-MM-DD` and
   start a new, empty `## Unreleased` above it. The section becomes the
   release notes (`sh tools/release/notes.sh X.Y.Z` prints them).
3. Merge that as a pull request.
4. Tag `main` and push the tag:

   ```sh
   git tag -s vX.Y.Z -m "Plumlang X.Y.Z"
   git push origin vX.Y.Z
   ```

The workflow stops before publishing if the tag isn't signed, if the tag
and the source disagree, if `CHANGELOG.md` has no section for the version,
or if any build, test or install check fails.

Pull requests that change the release files run the same workflow without
publishing, and so does **Actions › Release › Run workflow**.

## Patch releases

A patch release (`vX.Y.Z` with Z above 0) is cut from the maintenance
branch `release-X.Y`, not from `main`, and carries fixes only.
[stability.md](stability.md#how-a-patch-release-is-made) has the steps and
says which releases get fixes.

## What a release contains

Every build is optimised for speed beyond plain `make`: link-time
optimisation everywhere, and profile-guided optimisation where the build
machine can run the training (`make release-pgo`; the gain is in
[bench/README.md](../bench/README.md)).

| File | Built on | Notes |
|---|---|---|
| `plum-X.Y.Z-linux-x86_64.tar.gz` | Alpine (musl), x86_64 | Static: runs on any Linux. LTO + PGO. Full test suite. |
| `plum-X.Y.Z-linux-arm64.tar.gz` | Alpine (musl), arm64 | Static. LTO + PGO. Full test suite. |
| `plum-X.Y.Z-linux-riscv64.tar.gz` | Alpine (musl), riscv64 under QEMU | Static. LTO. Examples only (emulation is slow). |
| `plum-X.Y.Z-macos-universal.tar.gz` | macOS, arm64 + x86_64 | macOS 11 or later. arm64: LTO + PGO, full test suite. x86_64 (cross-compiled): LTO. |
| `plum-X.Y.Z-windows-x86_64.zip` | MSVC, x64 | Static C runtime. LTCG. Full test suite. |
| `plum-X.Y.Z-windows-arm64.zip` | MSVC, ARM64 (cross-compiled) | Static C runtime. LTCG. |
| `plum-X.Y.Z-wasm.tar.gz` | Emscripten (`make wasm`) | `plum.js` and `plum.wasm` for the browser ([playground.md](playground.md)). Checked against the native build under Node. |
| `plum_X.Y.Z-1_amd64.deb`, `_arm64.deb`, `_riscv64.deb` | nfpm, from the Linux archives | Debian and Ubuntu packages (below). |
| `plum-X.Y.Z-1.x86_64.rpm`, `.aarch64.rpm`, `.riscv64.rpm` | nfpm, from the Linux archives | Fedora and RHEL packages (below). |
| `install.sh`, `install.ps1` | | The installers. |
| `plum-X.Y.Z.spdx.json` | `tools/release/sbom.sh` | SPDX 2.3 bill of materials for `plum` (below). |
| `SHA256SUMS` | | Checksums of every file above. |
| `SHA256SUMS.sigstore.json` | Sigstore (cosign) | Keyless signature of `SHA256SUMS` (below). |

Each archive holds one folder with `plum` (or `plum.exe`; for wasm,
`plum.js`, `plum.wasm` and `playground.md`), `LICENSE`, `LICENSES/`,
`README.md` and `CHANGELOG.md`.

The `.deb` and `.rpm` packages hold the same static binary as the Linux
archives, as `/usr/bin/plum`, with `README.md` and `CHANGELOG.md` in
`/usr/share/doc/plum/` and the licence in `/usr/share/doc/plum/copyright`
(`.deb`) or `/usr/share/licenses/plum/` (`.rpm`). They have no
dependencies. They are built by `tools/release/linux-packages.sh` from
[`packaging/linux/nfpm.yaml.in`](../packaging/linux/nfpm.yaml.in) with
[nfpm](https://nfpm.goreleaser.com), and each one is installed with `apt`
or `dnf`, run and removed again in clean containers before publishing
(`tools/release/test-linux-package.sh`): Debian 12 and 13, Ubuntu 24.04
and 26.04 and Fedora 45 on x86_64; Debian 13, Ubuntu 24.04 and Fedora 45
on arm64; Debian 13 on riscv64 under QEMU. The riscv64 `.rpm` is built but
not installed in CI (there is no Fedora riscv64 image).

Every file has a [build attestation](https://docs.github.com/actions/security-for-github-actions/using-artifact-attestations),
which proves it was built by this workflow from the tagged commit:

```sh
gh attestation verify plum-X.Y.Z-linux-x86_64.tar.gz --repo plumlang/plumlang
```

`SHA256SUMS` is also signed with [Sigstore](https://www.sigstore.dev),
keyless: the publish job signs it with `cosign sign-blob` using the
workflow's GitHub OIDC identity, so there is no key to keep, and the
signature (in `SHA256SUMS.sigstore.json`) names the workflow and the tag and
is recorded in the public Rekor log. The job verifies it before
publishing. [SECURITY.md](SECURITY.md#verifying-a-release) shows users how
to check a download with `cosign` or `gh`.

`plum-X.Y.Z.spdx.json` is the software bill of materials: Plumlang and the
third-party code built into `plum`, with versions, licences, the upstream
download and checksum, and CPE/purl identifiers for vulnerability
scanners. `tools/release/sbom.sh` writes it from the source (the Mbed TLS
and TF-PSA-Crypto versions come from `vendor/mbedtls/README.md`, SQLite's
from `vendor/sqlite/README.md`), and the
`sbom` job validates it with the SPDX project's `pyspdxtools`. When a
vendored component is added or updated, update `sbom.sh` along with
`LICENSES/notices/notice-board`.

Tags must be signed: the `version` job stops the release unless the tag is
an annotated tag that GitHub shows as **Verified** (`git tag -s`, with the
signing key added to the maintainer's GitHub account).

## Installing

```sh
curl -fsSL https://plum.elixpo.com/install.sh | sh
```

```powershell
irm https://plum.elixpo.com/install.ps1 | iex
```

The installers pick the build for the machine, check it against
`SHA256SUMS` ([verifying a download by hand](SECURITY.md#verifying-a-release)),
and install into `~/.plum/bin` (Windows:
`%LOCALAPPDATA%\Plumlang\bin`) without administrator rights.
`PLUM_VERSION` picks a version and `PLUM_INSTALL` the folder. Before
publishing, the workflow runs both installers against the new builds on
Linux x86_64, Linux arm64, macOS and Windows. On Windows it also packs the
Chocolatey package from the new builds, installs it with `choco`, runs
`plum` through its shim, and uninstalls it.

On Debian and Ubuntu, or Fedora and RHEL, install the
package from the [release](https://github.com/plumlang/plumlang/releases/latest)
instead (pick `amd64`/`x86_64`, `arm64`/`aarch64` or `riscv64`):

```sh
gh release download vX.Y.Z -R plumlang/plumlang -p 'plum_X.Y.Z-1_amd64.deb'
sudo apt install ./plum_X.Y.Z-1_amd64.deb      # Debian, Ubuntu

gh release download vX.Y.Z -R plumlang/plumlang -p 'plum-X.Y.Z-1.x86_64.rpm'
sudo dnf install ./plum-X.Y.Z-1.x86_64.rpm     # Fedora, RHEL
```

(`curl -fLO https://github.com/plumlang/plumlang/releases/download/vX.Y.Z/<file>`
works as well as `gh`.) There is no apt or yum repository: to upgrade,
install the next release's package the same way; `sudo apt remove plum` or
`sudo dnf remove plum` uninstalls. The packages are not GPG-signed; check
them against `SHA256SUMS` and their attestation (above) instead.

## Signing and package managers

These steps run when their secrets are set on the repository (or the
organisation), and print a notice and skip when they are not.

| Step | Secrets | One-time setup |
|---|---|---|
| macOS signing and notarization | `APPLE_CERTIFICATE` (base64 of a Developer ID Application `.p12`), `APPLE_CERTIFICATE_PASSWORD`, `APPLE_SIGNING_IDENTITY` (e.g. `Developer ID Application: Elixpo (TEAMID)`), `APPLE_ID`, `APPLE_TEAM_ID`, `APPLE_APP_PASSWORD` (an app-specific password) | An Apple Developer Program membership. |
| Windows signing | `WINDOWS_CERTIFICATE` (base64 of a code-signing `.pfx`), `WINDOWS_CERTIFICATE_PASSWORD` | A code-signing certificate (OV or EV). |
| Homebrew | `HOMEBREW_TAP_TOKEN`: a fine-grained token with contents write on `plumlang/homebrew-tap` | Create the `plumlang/homebrew-tap` repository. Users then run `brew install plumlang/tap/plum`. |
| npm | `NPM_TOKEN`: an npm automation token that can publish to the `@plumlang` scope | Create the `plumlang` organisation on npm. The `npm` job (`.github/workflows/npm.yml`) publishes the release's `plum-X.Y.Z-wasm.tar.gz` as [`@plumlang/plumlang`](https://www.npmjs.com/package/@plumlang/plumlang), with provenance. To publish a release again, or one tagged before the secret was set: Actions > npm > Run workflow, with the tag. |
| Docker Hub | `DOCKERHUB_USERNAME` and `DOCKERHUB_TOKEN`: a Docker Hub access token with *Read & Write* for the `elixpo` namespace | The Docker Hub repository is `elixpo/plumlang`. `.github/workflows/docker.yml` runs after each tagged release and pushes `elixpo/plumlang` and `ghcr.io/plumlang/plum` (amd64, arm64, riscv64) from the release's own static binaries, checked against `SHA256SUMS`; without these secrets the image goes to GHCR only. To publish a release again: Actions > Docker > Run workflow, with the version. |
| winget | `WINGET_TOKEN`: a classic token with `public_repo`, for the account that opens pull requests on `microsoft/winget-pkgs` | None; the first submission is reviewed by the winget maintainers. Users then run `winget install Elixpo.Plumlang`. |
| Chocolatey | `CHOCOLATEY_API_KEY`: the API key of the account that owns the `plum` package on community.chocolatey.org | An account on [community.chocolatey.org](https://community.chocolatey.org) ([packaging/README.md](../packaging/README.md#chocolatey)). The `chocolatey` job packs `plum.X.Y.Z.nupkg`, attaches it to the run as the `chocolatey` artifact, and pushes it; every version is moderated before it is listed. The job never fails the release. Users then run `choco install plum`. |

The Homebrew formula, the winget manifests, the Chocolatey package, the AUR
`plum-bin` package and the Scoop manifest are generated from the templates in
[`packaging/`](../packaging/) by `tools/release/packaging.sh`, and attached
to the workflow run as the `packaging` artifact even when the secrets are
missing, so they can be submitted by hand. The AUR has no token: push its
`PKGBUILD` and `.SRCINFO`, which the publish job's summary also shows, as
[`packaging/README.md`](../packaging/README.md) describes, with Scoop,
aqua, mise and nixpkgs.
