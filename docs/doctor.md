# Checking an installation: `plum doctor`

`plum doctor` checks how plum is installed and says how to fix what it
finds. Its output is also what a bug report needs: the
[bug-report form](https://github.com/plumlang/plumlang/issues/new?template=bug_report.yml)
asks for it.

```
plum doctor             # check the installation, offline
plum doctor --network   # ...and that Orchard, the package registry, answers
```

```text
$ plum doctor
plum 2.5.0 (1a2b3c4) linux-x86_64, gcc 13.3.0

OK    binary: /home/ada/.plum/bin/plum, installed by the install script
OK    PATH: `plum` runs this binary
WARN  PATH: another plum, /usr/local/bin/plum, is later on PATH
      fix: remove it if it's left over from an older install, so there is one plum
OK    Orchard cache: /home/ada/.plum/orchard (3 packages), writable
OK    Orchard: https://raw.githubusercontent.com/plumlang/registry/main
SKIP  Orchard reachable: not checked; `plum doctor --network` checks it
OK    TLS: 146 trusted CA certificates, from /etc/ssl/certs/ca-certificates.crt
INFO  editors: the Plumlang extension for VS Code (plum-lang.plum-lang-1.0.2); `plum lsp` is the language server

1 warning, 0 failures
```

Each line starts with what the check found:

| | |
|---|---|
| `OK` | Fine. |
| `WARN` | Works, but may surprise you; the `fix:` line under it says what to change. |
| `FAIL` | Something plum needs is broken; the `fix:` line says how to repair it. |
| `SKIP` | Not checked (the network, without `--network`). |
| `INFO` | For the record; nothing to fix. |

The exit code is 1 if any check failed, 0 otherwise (warnings too), and 2
for an unknown option.

## The checks

| Check | What it looks at |
|---|---|
| version | The first line: what `plum version` prints, with the commit, system and compiler. |
| binary | Where the running plum is, with links resolved, and what installed it: the install script (`~/.plum/bin`, `%LOCALAPPDATA%\Plumlang\bin` or `PLUM_INSTALL`), Homebrew, npm, winget, Chocolatey, Scoop, Nix, mise, asdf, aqua, the AUR package `plum-bin`, or the container image. `plum upgrade` uses the same answer. On the BSDs the system doesn't say, and the line is `INFO`. |
| PATH | Every `plum` (`plum.exe` on Windows) on `PATH`, in order. `WARN` if this binary isn't on PATH, if another plum comes first (typing `plum` runs that one), or if another plum comes later (left over from an older install). |
| Orchard cache | The package cache (`$PLUM_HOME/orchard`, or `~/.plum/orchard`): whether it exists, how many packages it holds, and whether plum can write to it, tried with a file it removes at once. If it doesn't exist yet, the nearest directory above it must be writable. `FAIL` if it can't be written. |
| Orchard | The registry URL: `PLUM_ORCHARD` if it is set, else Orchard's own. `FAIL` for a URL that isn't `https://`, `http://` or `file://`; `WARN` for plain `http://`. |
| Orchard reachable | Only with `--network`: reads the registry's `search.json` and counts its packages. Without the option, plum doctor makes no network connection. |
| TLS | The trusted CA certificates that HTTPS connections use (`http.get`, `plum add`), counted the way a connection loads them: `SSL_CERT_FILE` if it is set, the Windows certificate store, or the first system bundle found (`/etc/ssl/certs/ca-certificates.crt`, `/etc/pki/tls/certs/ca-bundle.crt`, `/etc/ssl/ca-bundle.pem`, `/etc/ssl/cert.pem`). `FAIL` if there are none. |
| editors | The Plumlang extension for VS Code, VS Code Insiders, VSCodium, Cursor or Windsurf (`plum-lang.plum-lang`), and for Zed. Other editors use `plum lsp` ([lsp.md](lsp.md)); this line is only information. |

## For bug reports

Paste the whole output. It holds paths under your home directory; edit
out anything you'd rather not share. For a problem with packages or
HTTPS, run `plum doctor --network`.
