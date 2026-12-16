# Upgrading plum: `plum upgrade`

`plum upgrade` replaces the running plum with a newer release from
[GitHub](https://github.com/plumlang/plumlang/releases), in place.

```
plum upgrade                    # the newest release
plum upgrade --check            # only say whether a newer release is out
plum upgrade --version 2.5.1    # that release (also: plum upgrade 2.5.1)
plum upgrade --version 2.4.0 --force   # go back to an older one
plum upgrade --attest           # also verify the build attestation (needs gh)
```

```text
$ plum upgrade
Downloading plum 2.5.0 (plum-2.5.0-linux-x86_64.tar.gz)
Checked against SHA256SUMS: sha256 86f4bb33872fa5b64c3ad15b76fb091cda4c3ef5d749436248fccc7b1a47bda0
plum 2.5.0 (1a2b3c4) linux-x86_64, gcc 14.2.0
Upgraded /home/ada/.plum/bin/plum from 2.4.0 to 2.5.0.
```

## What it does

It follows the same steps as the install scripts
([install.sh](../tools/install/install.sh),
[install.ps1](../tools/install/install.ps1)):

1. Finds the version: the one you name, or the newest release from GitHub's
   API.
2. Compares it with this plum. If it's the same version, there is nothing to do
   (`--force` reinstalls it). If it's older, plum upgrade stops unless you add
   `--force`: it never downgrades on its own.
3. Downloads the release's archive for this system
   (`plum-X.Y.Z-linux-x86_64.tar.gz`, `-macos-universal.tar.gz`,
   `-windows-x86_64.zip`, ...) and its `SHA256SUMS`, and checks the archive's
   sha256. A mismatch stops it with nothing changed.
4. With `--attest`, it also runs
   `gh attestation verify ARCHIVE --repo plumlang/plumlang`, which checks the
   build attestation that the release workflow publishes for every file.
   This needs the [GitHub CLI](https://cli.github.com), signed in.
5. Unpacks the archive with the system's `tar`. On Windows it uses
   `%SystemRoot%\System32\tar.exe`, which reads zip files (Windows 10 and
   later).
6. Writes the new binary next to the old one and runs `plum version` with it
   to check that it works here.
7. Moves the new binary into place with one rename. On Linux and macOS this
   replaces the file in a single step, even while it runs. Windows won't
   replace a running `.exe`, so the old one is renamed to `plum.exe.old`
   first; the next upgrade removes it. If the rename fails, the old binary
   is put back.

If any step fails, the old plum stays as it was, and the downloaded files
are removed.

## Installed by a package manager

A plum that a package manager installed is upgraded by that manager, so
that the manager's records stay right. plum upgrade refuses, and names
the command to use instead:

| Installed by | Upgrade with |
|---|---|
| Homebrew | `brew upgrade plumlang/tap/plum` |
| npm | `npm install -g @plumlang/plumlang@latest` |
| winget | `winget upgrade Elixpo.Plumlang` |
| Chocolatey | `choco upgrade plum` |
| Scoop | `scoop update plum` |
| Nix | `nix profile upgrade plum`, or your Nix configuration |
| mise | `mise upgrade plumlang` |
| asdf | `asdf install plumlang latest` |
| aqua | `aqua update plumlang/plumlang` |
| AUR (`plum-bin`) | `yay -Syu plum-bin`, your AUR helper, or `makepkg` |
| The container image | `docker pull elixpo/plumlang` (or `ghcr.io/plumlang/plum`) |

It tells them apart by where the binary is (a Homebrew cellar, the Nix
store, `node_modules`, ...), as `plum doctor` does. `plum upgrade --check`
still works for these, and names the command.

## Permissions

plum upgrade writes where plum is. For a plum in a system directory
(`/usr/local/bin`), run it as a user who can write there
(`sudo plum upgrade`), or reinstall with the install script, which installs
into your home directory.

## Settings

| Variable | What |
|---|---|
| `PLUM_API` | Where the newest release is read from: a GitHub API URL that gives a release (`.../releases/latest`, the default) or a list of them (`.../releases?per_page=1`, as the install scripts ask). |
| `PLUM_DOWNLOAD_BASE` | Where releases are downloaded from: `BASE/vX.Y.Z/ARCHIVE`. The default is `https://github.com/plumlang/plumlang/releases/download`. |

Both also take `file://` URLs, which `tests/upgrade.sh` uses to upgrade
a copy of plum from test releases without the network.
