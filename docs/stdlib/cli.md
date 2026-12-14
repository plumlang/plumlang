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

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `UsageError` | `tree UsageError : Error` | A mistake in the arguments a program was given. `hint` suggests a fix ("did you mean '--name'?") and `usage` is the usage line of the command it happened in. |
| `UsageError.hint` | `UsageError.hint: str = ""` | A suggested fix, like "did you mean '--name'?", or "". |
| `UsageError.usage` | `UsageError.usage: str = ""` | The usage line of the command the mistake was made in. |
| `UsageError.program` | `UsageError.program: str = ""` | The program's name, as messages start with it. |
| `Args` | `tree Args` | The arguments as parsed, read by name. |
| `Args.command` | `Args.command: str? = none` | The subcommand given, if the program has them. |
| `Args.sub` | `Args.sub: Args? = none` | Its arguments. |
| `Args.flag` | `Args.flag(name: str) -> bool` | Was the flag given? |
| `Args.get` | `Args.get(name: str) -> str?` | The value of an option or positional: the last one given, else its default, else none. |
| `Args.str` | `Args.str(name: str) -> str` | The value, which must be there: given, or a default. |
| `Args.int` | `Args.int(name: str) -> int` | The value as an int; text that isn't one is a mistake in the arguments. |
| `Args.float` | `Args.float(name: str) -> float` | The value as a float; text that isn't one is a mistake in the arguments. |
| `Args.list` | `Args.list(name: str) -> list[str]` | Every value of a `many` option or of the rest, in order. |
| `Args.to_str` | `Args.to_str() -> str` | The arguments given, by name: `Args(loud, name=["ada"])`. |
| `App` | `tree App` | A program, or one of its subcommands, and what it takes. |
| `App.name` | `App.name: str` | The program's name, or the subcommand's. |
| `App.about` | `App.about: str = ""` | What it does, in a line, for `--help`. |
| `App.version` | `App.version: str = ""` | What `--version` prints; with none, there is no `--version`. |
| `App.flag` | `App.flag(name: str, help: str = "", short: str = "") -> App` | A switch that is given or not: --name, or -s with a short name. |
| `App.option` | `App.option(name: str, help: str = "", short: str = "", default: str? = none, required: bool = bad, many: bool = bad) -> App` | A named value: --name VALUE, --name=VALUE, -s VALUE or -sVALUE. With many, every value given is kept (list()); else the last one is. |
| `App.positional` | `App.positional(name: str, help: str = "", required: bool = good, default: str? = none) -> App` | The next argument that isn't an option. A required one can't follow an optional one. |
| `App.rest` | `App.rest(name: str, help: str = "") -> App` | Every argument left over after the positionals (list()). |
| `App.command` | `App.command(name: str, about: str = "") -> App` | A subcommand, git style: `notes add TEXT`. Give it flags and options of its own; its arguments are args.sub, and its name args.command. |
| `App.parse` | `App.parse(argv: list[str]) -> Args` | Parse the arguments (os.args()). --help and --version print and exit with 0; a mistake prints why and the usage on standard error and exits with 2. |
| `App.try_parse` | `App.try_parse(argv: list[str]) -> Args` | Parse the arguments, throwing a UsageError for a mistake. --help and --version are flags like any other: args.flag("help"). |
| `App.usage` | `App.usage() -> str` | The usage line: `Usage: greet [options] <name> [files...]`. |
| `App.help` | `App.help() -> str` | The text --help prints. |
<!-- reference:end -->
