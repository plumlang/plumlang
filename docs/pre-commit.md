# pre-commit hooks

This repository provides two hooks for [pre-commit](https://pre-commit.com),
which run before each `git commit` on the staged `.plum` files:

| Hook | What it runs | Fails when |
|---|---|---|
| `plum-fmt` | `plum fmt` on the files | It reformatted a file (stage the change and commit again). |
| `plum-check` | `plum check` on each file | A file has a syntax or type error. |

The hooks run the `plum` already installed on the machine (pre-commit's
`system` language), so [install Plumlang](https://plum.elixpo.com/docs/install/)
first; the hook's `rev` does not choose the Plumlang version.

## Set up

Add `.pre-commit-config.yaml` to the root of your project:

```yaml
repos:
  - repo: https://github.com/plumlang/plumlang
    rev: v2.4.0 # a release tag; the hooks are in releases after 2.3.0
    hooks:
      - id: plum-fmt
      - id: plum-check
```

Then install the git hook and run it once over every file:

```sh
pipx install pre-commit   # or: pip install pre-commit
pre-commit install
pre-commit run --all-files
```

`pre-commit autoupdate` moves `rev` to the newest release.

To leave files out, such as tests that are meant to fail, add `exclude`:

```yaml
      - id: plum-check
        exclude: ^tests/errors/
```

## In CI

On GitHub Actions, install `plum` with
[setup-plum](https://github.com/plumlang/setup-plum) before running
pre-commit:

```yaml
- uses: plumlang/setup-plum@v1
- run: pipx run pre-commit run --all-files --show-diff-on-failure
```

[pre-commit.ci](https://pre-commit.ci) cannot run hooks that need a program
installed on the machine; there, list them under `ci: skip: [plum-fmt,
plum-check]` and run them in your own CI as above.
