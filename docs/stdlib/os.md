# os

The program's arguments, the environment, and running commands. To end the
program, use the built-in `exit(code)`.

```plum
seed os

plant args = os.args()            # plum run greet.plum Ada → ["Ada"]
plant name = if len(args) > 0 { args[0] } else { "friend" }
drop("Hello, {name}! ({os.platform()})")
plant home = os.env("HOME") ?? "unknown"
```

The environment: `os.env(name)` reads a variable (`none` if it isn't
set), `os.set_env(name, value)` sets one and `os.unset_env(name)` removes
one, for this program and the programs it starts afterwards, and
`os.environment()` gives all of them as a `map[str, str]`. On Windows,
names are the same whatever their case, and setting a variable to `""`
removes it.

`os.run` runs a command through the system's shell (`sh` on Linux and
macOS, `cmd` on Windows) and gives its exit code; a command ended by a
signal gives 128 plus the signal's number. Never build a command from
text a user typed: the shell would run whatever it says. The
[`process`](process.md) module runs a program with a list of arguments
and no shell, and captures its output.

## Errors

- `IOError`: `run` when the shell can't be started; `cwd` when the
  working directory can't be read.
- `ValueError`: `run` with a command containing a zero byte; `set_env`
  or `unset_env` with a name that is empty or has `=` in it, or a zero
  byte in the name or value.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `args` | `args() -> list[str]` | the arguments after the program's file: plum run app.plum a b gives ["a", "b"] |
| `env` | `env(name: str) -> str?` | an environment variable, or none if it isn't set |
| `platform` | `platform() -> str` | "linux", "macos", "windows", "unix", or "wasm" in the browser |
| `cwd` | `cwd() -> str` | the working directory |
| `run` | `run(command: str) -> int` | run a command through the system's shell and give its exit code |
| `set_env` | `set_env(name: str, value: str)` | set an environment variable, for this program and the programs it starts |
| `unset_env` | `unset_env(name: str)` | remove an environment variable (fine if it isn't set) |
| `environment` | `environment() -> map[str, str]` | every environment variable, by name |
<!-- reference:end -->
