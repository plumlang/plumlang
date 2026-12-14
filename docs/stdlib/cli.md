# cli

Command-line arguments: flags, options, positionals, subcommands, and a
generated `--help`. It is written in Plumlang, in
`src/stdlib/plum/cli.plum`.

```plum
seed cli
seed os

plant app = cli.App("greet", "Say hello", version: "1.0.0")
app.flag("loud", "shout it", short: "l")
app.option("name", "who to greet", short: "n", default: "world")
app.option("times", "how many times", short: "t", default: "1")
app.rest("files", "files to greet too")

plant args = app.parse(os.args())
plant text = "Hello, {args.str("name")}!"
for i in 0..args.int("times") {
    drop(if args.flag("loud") { text.upper() } else { text })
}
```

```text
$ plum run greet.plum -l --name Ada -t2
HELLO, ADA!
HELLO, ADA!

$ plum run greet.plum --help
Say hello

Usage: greet [options] [files...]

Arguments:
  [files...]   files to greet too

Options:
  -l, --loud            shout it
  -n, --name <NAME>     who to greet (default: world)
  -t, --times <TIMES>   how many times (default: 1)
  -h, --help            show this help
  -V, --version         show the version

$ plum run greet.plum --nmae Ada
greet: error: unknown option '--nmae'
  hint: did you mean '--name'?

Usage: greet [options] [files...]

For more, try 'greet --help'.
```

## Declaring

An `App` has a name (shown in the usage line), what it does, and
optionally a version. Its methods declare what it takes and return the
`App`, so they can be chained:

- `flag(name, help, short)`: given or not, `--loud` or `-l`.
- `option(name, help, short, default, required, many)`: a value,
  written `--name Ada`, `--name=Ada`, `-n Ada` or `-nAda`. Given twice,
  the last one counts, unless `many: good` keeps them all.
  `required: good` makes leaving it out a mistake.
- `positional(name, help, required = good, default)`: the next argument
  that isn't an option. Optional positionals come after required ones.
- `rest(name, help)`: every argument left over.
- `command(name, about)`: a subcommand, git style, which returns a new
  `App` to declare its own flags, options and positionals on. A program
  with commands has no positionals of its own; its flags and options come
  before the command's name.

`--help` (`-h`) and, when there is a version, `--version` (`-V`) are
added by themselves, unless the program declares its own of those names
(or takes `-h` or `-V` for something else).

Short flags go together, `-lq`, and the last of them may be an option
with its value, `-lqt3`. `--` ends the options, so what follows is
positional even if it starts with `-`; `-` alone is a positional (often
meaning standard input).

## Parsing

`parse(argv)` (give it `os.args()`) returns an `Args`. For `--help` it
prints the help of the command it was given to and exits with code 0;
for `--version` it prints `greet 1.0.0` and exits with 0. A mistake (an
unknown option, a missing value or positional, an extra argument, an
unknown command) is printed on standard error with a hint and the usage
line, and the program exits with code 2, as command-line tools do.

`try_parse(argv)` throws a `cli.UsageError` instead of printing and
exiting, and leaves `--help` and `--version` to the program, as flags
like any other. Its `message` says what is wrong, `hint` suggests a fix
(or is empty), `usage` is the usage line and `program` the command's
name.

Reading `args`:

| Method | Gives |
|---|---|
| `args.flag(name)` | `bool`: was the flag given? |
| `args.get(name)` | `str?`: the option's or positional's value, else its default, else `none` |
| `args.str(name)` | `str`: the same, for one that must be there (required, or with a default) |
| `args.int(name)`, `args.float(name)` | the value as a number; text that isn't one is a mistake like any other (exit 2 after `parse`, `UsageError` after `try_parse`) |
| `args.list(name)` | `list[str]`: every value of a `many` option, or the rest |
| `args.command`, `args.sub` | the subcommand's name and its `Args`, or `none` |

Subcommands:

```plum
seed cli
seed os

plant notes = cli.App("notes", "Keep notes")
notes.flag("verbose", "say more", short: "v")
plant add = notes.command("add", "add a note")
add.positional("text", "what to write down")
add.option("priority", "low or high", short: "p", default: "low")
notes.command("list", "list the notes")

plant args = notes.parse(["-v", "add", "buy plums", "-p", "high"])
if plant sub = args.sub {
    if args.command == "add" {
        drop("adding {sub.str("text")} ({sub.str("priority")})")   # adding buy plums (high)
    }
}
```

## Errors

- `UsageError`, from `try_parse` and the number methods: a mistake in the
  arguments given, as above.
- `ValueError`, for a mistake in the program itself: a name declared
  twice, two with the same short name, a short name that isn't one
  character, a name that is empty, starts with `-` or holds a space or
  `=`; a required option or positional with a default; a positional
  after the rest, a required positional after an optional one, a second
  rest; commands in a program with positionals, two commands of one name;
  asking `args` for a name that wasn't declared, `flag()` of an option,
  `get()` of a flag, or `str()` of a value that wasn't given and has no
  default.

## Reference

| Name | Signature | What it does |
|---|---|---|
| `App` | `App(name: str, about: str = "", version: str = "")` | a program, or a subcommand, and what it takes |
| `App.flag` | `flag(name: str, help: str = "", short: str = "") -> App` | a switch, given or not |
| `App.option` | `option(name: str, help: str = "", short: str = "", default: str? = none, required: bool = bad, many: bool = bad) -> App` | a named value |
| `App.positional` | `positional(name: str, help: str = "", required: bool = good, default: str? = none) -> App` | the next argument that isn't an option |
| `App.rest` | `rest(name: str, help: str = "") -> App` | every argument left over |
| `App.command` | `command(name: str, about: str = "") -> App` | a subcommand, to declare its own arguments on |
| `App.parse` | `parse(argv: list[str]) -> Args` | the arguments; prints help or the version, or a mistake, and exits |
| `App.try_parse` | `try_parse(argv: list[str]) -> Args` | the arguments; a mistake throws a `UsageError` |
| `App.usage` | `usage() -> str` | the usage line |
| `App.help` | `help() -> str` | the text `--help` prints |
| `Args.flag` | `flag(name: str) -> bool` | was the flag given? |
| `Args.get` | `get(name: str) -> str?` | the value, its default, or none |
| `Args.str` | `str(name: str) -> str` | the value, which must be there |
| `Args.int` | `int(name: str) -> int` | the value as an int |
| `Args.float` | `float(name: str) -> float` | the value as a float |
| `Args.list` | `list(name: str) -> list[str]` | every value of a `many` option or the rest |
| `Args.command` | `command: str?` | the subcommand given |
| `Args.sub` | `sub: Args?` | the subcommand's arguments |
| `UsageError` | `UsageError : Error` | a mistake in the arguments: `message`, `hint`, `usage`, `program` |
