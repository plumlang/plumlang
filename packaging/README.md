# Package-manager manifests

The templates here are filled with a release's version and checksums by
`tools/release/packaging.sh`:

```sh
gh release download vX.Y.Z -R plumlang/plumlang -p SHA256SUMS
sh tools/release/packaging.sh X.Y.Z SHA256SUMS out
```

The release workflow runs it for every tag and attaches the result to the
run as the `packaging` artifact; the publish job's summary shows the
checksums and the AUR files. The licence each manifest declares comes from
the version: 2.1.4 and earlier were released under the Plumlang Commercial
License only, later releases are `Apache-2.0 OR
LicenseRef-Plumlang-Commercial-1.0`.

| Directory | Package manager | How it is published | Updates |
|---|---|---|---|
| `homebrew/` | Homebrew tap `plumlang/tap` | The release workflow's `homebrew` job | Each release |
| `winget/` | winget `Elixpo.Plumlang` | The release workflow's `winget` job | Each release |
| `chocolatey/` | Chocolatey `plum` | The release workflow's `chocolatey` job, then the community repository's moderation (below) | Each release |
| `npm/` | npm `@plumlang/plumlang` | `.github/workflows/npm.yml` | Each release |
| `aur/` | AUR `plum-bin` | Pushed by hand (below) | By hand, each release |
| `scoop/` | Scoop | The Extras bucket, once it accepts Plumlang (below) | Scoop's `checkver` / `autoupdate` |
| `aqua/` | aqua and mise (`aqua:plumlang/plumlang`) | In aquaproj/aqua-registry (merged, #65136) | aqua-registry's Renovate |
| `linux/` | `.deb` and `.rpm` on the GitHub release | The release workflow (`tools/release/linux-packages.sh`, nfpm), tested with apt and dnf | Each release |
| `docker/` | Docker Hub `elixpo/plumlang`, GHCR `ghcr.io/plumlang/plum` | `.github/workflows/docker.yml`, after each release | Each release |
| `nix/` | nixpkgs `plum` | NixOS/nixpkgs#592489 (approved, waiting for a merge) | nixpkgs' update bot |
| [asdf-plumlang](https://github.com/plumlang/asdf-plumlang) | asdf and mise plugin `plumlang` | Its own repository; the asdf-vm/asdf-plugins short name is requested by pull request | Reads the release tags, no update needed |

## Chocolatey

`chocolatey/plum.nuspec.in` and `chocolatey/tools/chocolateyinstall.ps1.in`
become the `plum` package on the
[Chocolatey community repository](https://community.chocolatey.org). The
package holds no binary: its install script downloads the release zip from
GitHub over HTTPS, checks it against the SHA-256 from `SHA256SUMS`, and
unzips it into the package folder; Chocolatey puts a `plum` shim on the
PATH, and removes both on `choco uninstall plum`, so there is no uninstall
script. Windows on ARM gets the native `windows-arm64` build (the script
reads the machine's architecture from the registry, so an x64-emulated
PowerShell still picks arm64); other 64-bit Windows gets `windows-x86_64`.
32-bit Windows isn't supported, and Chocolatey says so if asked for it
(`--x86`). The licence (`LICENSE`, `LICENSES/`) comes in the zip, next to
`plum.exe`. `plum upgrade` sees a Chocolatey install and points to
`choco upgrade plum`.

The release workflow tests the package before publishing (the Windows
`install` job packs it, installs it from the new builds, runs `plum` and
uninstalls it), then the `chocolatey` job packs it again from the release
and pushes it when the `CHOCOLATEY_API_KEY` secret is set. The `.nupkg` is
attached to the run as the `chocolatey` artifact either way. To pack or
push it by hand, on Windows with Chocolatey installed:

```powershell
gh release download vX.Y.Z -R plumlang/plumlang -p SHA256SUMS -D out
sh tools/release/packaging.sh X.Y.Z out/SHA256SUMS out    # Git Bash
choco pack out\chocolatey\plum\plum.nuspec --output-directory out
choco install plum --source out -y                        # try it
choco push out\plum.X.Y.Z.nupkg --source https://push.chocolatey.org/ --api-key KEY
```

Every pushed version goes through the community repository's
[moderation](https://docs.chocolatey.org/en-us/community-repository/moderation/):
the package validator checks the metadata and scripts, the verifier
installs and uninstalls it on a clean Windows machine, and for a new
package a moderator reviews it before it is listed. Messages come by email
to the account that pushed it. To fix a version that was sent back, push
the exact same version again. The Chocolatey team can later mark the
package as trusted; then a version is approved as soon as the automated
checks pass.

## AUR: `plum-bin`

The AUR takes any licence, so `plum-bin` can be published now. It installs
the static Linux binary from the release (x86_64, aarch64, riscv64), with
its licence files in `/usr/share/licenses/plum-bin/`. The account that owns
the package needs an SSH key registered on <https://aur.archlinux.org>.

`aur/plum-bin/` holds `PKGBUILD` and `.SRCINFO` for the current release
(2.3.0), generated from the templates by `packaging.sh` and checked on Arch
with `makepkg` (download, checksums, `check()`) and `makepkg
--printsrcinfo`. Regenerate them with each release; edit the `.in`
templates, never these copies.

First upload, and each release after it:

```sh
gh release download vX.Y.Z -R plumlang/plumlang -p SHA256SUMS -D out
sh tools/release/packaging.sh X.Y.Z out/SHA256SUMS out
git clone ssh://aur@aur.archlinux.org/plum-bin.git aur-plum-bin   # empty the first time
cp out/aur/PKGBUILD out/aur/.SRCINFO aur-plum-bin/
cd aur-plum-bin
git add PKGBUILD .SRCINFO
git commit -m "Update to X.Y.Z"    # the first time: "Initial upload: plum-bin X.Y.Z"
git push origin master
```

On Arch, `makepkg -si` in that folder builds and installs it first, and
`makepkg --printsrcinfo` must print the same `.SRCINFO`.

## Scoop

A filled `scoop/plum.json` installs without a bucket:
`scoop install .\plum.json`.

[ScoopInstaller/Extras](https://github.com/ScoopInstaller/Extras) accepts
proprietary software, but asks for a package-request issue first and for
"at least 100 stars and/or 50 forks". Submit when the repository has them,
from a 2.2.0 or later manifest: open the request issue, wait for a
maintainer to accept it, then a pull request titled `plum: Add version
X.Y.Z` with `bucket/plum.json`, and comment `/verify` on it. Version bumps
are then made by Scoop's Excavator from `checkver` and `autoupdate`; it
reads the hashes from the release's `SHA256SUMS`.

## aqua and mise

`aqua/registry.yaml` and `aqua/pkg.yaml` are the files for
`pkgs/plumlang/plumlang/` in
[aquaproj/aqua-registry](https://github.com/aquaproj/aqua-registry),
scaffolded with `argd s plumlang/plumlang` as its guide requires. They are
in the registry (aquaproj/aqua-registry#65136):

```sh
aqua g -i plumlang/plumlang      # aqua
mise use aqua:plumlang/plumlang  # mise
```

aqua-registry's Renovate picks up new releases by itself. mise can also
install from the GitHub releases directly: `mise use
github:plumlang/plumlang`. A short name in mise's own registry (`mise use
plum`) is only given to tools with thousands of stars, and is requested in
a mise Discussion, not a pull request.

## nixpkgs

`nix/package.nix` builds `plum` from source. It is the package submitted to
nixpkgs as `pkgs/by-name/pl/plum/package.nix` in NixOS/nixpkgs#592489 (in
review), except that it leaves `maintainers` empty. Until it is merged,
build it from a clone:

```sh
nix-build -E 'with import <nixpkgs> {}; callPackage ./packaging/nix/package.nix {}'
./result/bin/plum version
```

Once it is in nixpkgs: `nix profile install nixpkgs#plum`, or `plum` in
`environment.systemPackages` on NixOS. Keep this file in step with the
nixpkgs copy when reviewers ask for changes. nixpkgs' contribution policy
requires disclosing automated help in commits (an `Assisted-by:` trailer)
and keeping pull request text and replies the author's own.

## Docker

`docker/Dockerfile` puts the release's static Linux binary on Alpine (a
shell, and the CA certificates HTTPS needs). The `Docker` workflow builds it
for amd64, arm64 and riscv64 after each tagged release, tests the amd64 image
(`plum version`, a program, run from a mounted folder) and pushes it:

```sh
docker run --rm -v "$PWD":/src elixpo/plumlang run app.plum
docker run --rm -it elixpo/plumlang repl
```

Tags: `2.3.0`, `2.3`, `2` and `latest`; the same image is `ghcr.io/plumlang/plum`. Docker Hub needs the
`DOCKERHUB_USERNAME` and `DOCKERHUB_TOKEN` secrets (docs/releasing.md);
GHCR uses the workflow's own token.
