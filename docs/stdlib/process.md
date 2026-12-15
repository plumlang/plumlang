# process

Run other programs: with a list of arguments and no shell, capturing what
they print, feeding them input, with a time limit, another environment or
working directory, or reading their output line by line as it comes.

```plum
seed process

plant r = process.run(["git", "--version"])
if r.ok() {
    drop(r.stdout.trim())                      # git version 2.43.0
}

plant sorted = process.run(["sort"], input: "pear\napple\nplum\n")
drop(sorted.stdout)                            # apple, pear, plum: one a line

plant p = process.start(["ping", "-c", "3", "localhost"])
while good {
    plant line = p.stdout.read_line()
    if line == none {
        break
    }
    drop("> {line}")
}
drop("exit code {p.wait()}")
```

The command is the program, then its arguments, each passed as it is:
no shell reads them, so spaces, quotes, `$` and `*` in an argument are
just text, and text from a user can't run anything else. (On Windows the
arguments are quoted so that the program's C runtime reads them back
unchanged.) The program is looked for in the directories of `PATH`
unless its name has a `/` (or `\` on Windows). To use the shell's
features, run it yourself: `["sh", "-c", "ls | wc -l"]`, or `os.run`.

The module is written in Plumlang (`src/stdlib/plum/process.plum`) on top
of a part in C (`src/stdlib/process.c`), and built into the binary.

## Running a program to its end

`process.run(command, input = none, cwd = none, env = none, clear_env = bad, timeout = 0.0, capture = good) -> Result`

| Option | What it does |
|---|---|
| `input` | text written to the program's standard input, which is then closed; without it, the program reads this program's input |
| `cwd` | the directory to start it in |
| `env` | variables to add to (or change in) the environment it gets |
| `clear_env` | start from an empty environment, with only `env` |
| `timeout` | seconds before it is stopped and `run` throws an `IOError`; 0 for no limit |
| `capture` | with `bad`, its output goes to this program's standard output and error instead of the result |

The `Result` has `code`, the exit code (128 plus the signal's number if a
signal ended it, as a shell reports it), `stdout` and `stderr`, and
`ok()`, whether the code is 0. A program that ends with an error code is
not an error here: look at `code`.

## Starting a program

`process.start(command, stdin = "inherit", stdout = "pipe", stderr = "inherit", cwd = none, env = none, clear_env = bad) -> Process`

starts it and goes on. Each of `stdin`, `stdout` and `stderr` is
`"pipe"`, to use from here; `"inherit"`, this program's own; or `"null"`,
nothing (no input, output thrown away). `stderr` may also be `"stdout"`,
to go wherever its standard output goes.

| Process | |
|---|---|
| `pid` | its process id |
| `stdout.read_line(timeout = 0.0) -> str?` | the next line, without its line break (nor a `\r` before it); `none` at the end |
| `stdout.read_all(timeout = 0.0) -> str` | everything up to the end, which comes when the program closes it (usually by ending) |
| `stderr.read_line`, `stderr.read_all` | the same, for its standard error |
| `stdin.write(text, timeout = 0.0)` | write all of `text`, waiting for room |
| `stdin.close()` | close its input: it reads the end |
| `wait(timeout = 0.0) -> int` | wait for it to end; its exit code |
| `kill()` | stop it now (`SIGKILL`; `TerminateProcess` on Windows) |

A timeout of 0 waits as long as it takes; past a timeout, these throw an
`IOError` and the program goes on running.

```plum
plant grep = process.start(["grep", "plum"], stdin: "pipe")
grep.stdin.write("apple\nplum\nplumage\n")
grep.stdin.close()
drop(grep.stdout.read_all())                   # plum, plumage
drop(grep.wait())                              # 0
```

What a program writes to a pipe is read into memory as it comes, from all
its pipes at once, also while `wait` or `write` waits, so it never stalls
on a full pipe however it is used. Up to 1 GB of a pipe's output may wait
there unread; past that the program is stopped and an `IOError` thrown.

## Waiting lets other tasks run

`run`, `wait`, `read_line`, `read_all` and `write` pause only the task
that calls them (spec section 12), so programs can run side by side:

```plum
seed time

plant jobs = [spawn process.run(["sleep", "1"]), spawn process.run(["sleep", "1"])]
plant start = time.clock()
for job in jobs {
    job.wait()
}
drop("both in {time.clock() - start:.1} s")    # both in 1.0 s
```

On Linux and macOS, a task waiting on one pipe is woken when it is ready;
waiting on several, or on the program's end, and on Windows, it looks
again every few milliseconds (1 ms at first, 20 ms at most), sleeping in
between.

## The environment

The environment itself is in `os`: `os.env(name)`, `os.set_env(name,
value)`, `os.unset_env(name)` and `os.environment()` (all of it, as a
map). What `set_env` changes, the programs started afterwards get too. On
Windows, names are the same whatever their case, and setting a variable
to `""` removes it.

## Programs in the browser

The browser build (`make wasm`, the playground) can't start programs:
`run` and `start` throw an `IOError` there, and sandboxed runs refuse them
as they refuse files. `os.set_env` and the rest of `os`'s environment work
on the environment the browser build has of its own.

## Errors

- `IOError`: the program can't be started (it isn't there, isn't a
  program, or `cwd` doesn't exist), with what the system says; `run`'s
  timeout ran out (the program was stopped); `wait`, `read_line`,
  `read_all` or `write` timed out; the program closed its input while
  `write` was writing; more than 1 GB of output waiting to be read; and
  any call in the browser.
- `ValueError`: an empty command or program name, an argument with a zero
  byte, a way to connect a stream that isn't one of those above, an
  environment variable named `""` or with `=` in it, a negative timeout;
  reading or writing a stream that isn't a pipe; on Windows, a `.bat` or
  `.cmd` file as the program (`cmd.exe` reads their arguments by rules
  of its own, so quoting can't make them safe: run `["cmd", "/c", ...]`
  yourself if you must).

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `Result` | `tree Result` | What a program that ran to its end gave: its exit code and output. |
| `Result.code` | `Result.code: int` | The exit code: 0 for success, 128 + the signal's number if a signal ended it. |
| `Result.stdout` | `Result.stdout: str` | What it wrote to standard output. |
| `Result.stderr` | `Result.stderr: str` | What it wrote to standard error. |
| `Result.ok` | `Result.ok() -> bool` | Did it succeed (exit code 0)? |
| `Output` | `tree Output` | A program's standard output or error, as a pipe to read. |
| `Output.read_line` | `Output.read_line(timeout: float = 0.0) -> str?` | The next line, without its line break; none at the end. |
| `Output.read_all` | `Output.read_all(timeout: float = 0.0) -> str` | Everything up to the end: the program closes it, usually by ending. |
| `Input` | `tree Input` | A program's standard input, as a pipe to write. |
| `Input.write` | `Input.write(text: str, timeout: float = 0.0)` | Write all of `text`, waiting for room as needed. |
| `Input.close` | `Input.close()` | Close it: the program reads the end of its input. |
| `Process` | `tree Process` | A program that was started. |
| `Process.pid` | `Process.pid: int` | Its process ID. |
| `Process.stdin` | `Process.stdin: Input` | Its standard input, to write to. |
| `Process.stdout` | `Process.stdout: Output` | Its standard output, to read. |
| `Process.stderr` | `Process.stderr: Output` | Its standard error, to read. |
| `Process.wait` | `Process.wait(timeout: float = 0.0) -> int` | Wait for it to end and give its exit code (128 + the signal's number if a signal ended it). With a timeout, an IOError if it is still running then. |
| `Process.kill` | `Process.kill()` | Stop it now (SIGKILL; TerminateProcess on Windows). |
| `start` | `start(command: list[str], stdin: str = "inherit", stdout: str = "pipe", stderr: str = "inherit", cwd: str? = none, env: map[str, str]? = none, clear_env: bool = bad) -> Process` | Start `command` (the program, then its arguments) without waiting for it. Each of stdin, stdout and stderr is "pipe" (to use from here), "inherit" (this program's own) or "null" (nothing); stderr may be "stdout" to go where stdout goes. `env` adds to (or changes) the environment, all of it replaced with `clear_env`; `cwd` is the working directory to start in. |
| `run` | `run(command: list[str], input: str? = none, cwd: str? = none, env: map[str, str]? = none, clear_env: bool = bad, timeout: float = 0.0, capture: bool = good) -> Result` | Run `command` to its end and give its exit code and what it printed. `input` is written to its standard input (else it reads this program's); with `capture: bad`, its output goes to this program's instead of the result. After `timeout` seconds (0: no limit) it is stopped and an IOError thrown. |
<!-- reference:end -->
