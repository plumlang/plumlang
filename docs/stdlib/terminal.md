# terminal

Colours and styles, the terminal's size, prompts, and a progress bar and
spinner, for command-line tools that look good on a terminal and stay
plain everywhere else.

```plum
seed terminal

drop(terminal.color("passed", "green"), terminal.bold("3 tests"))
drop(terminal.style("warning", color: "yellow", bold: good))

plant (columns, rows) = terminal.size()
drop("-".repeat(columns))

if terminal.confirm("Delete 3 files?") {
    drop("deleting")
}
plant fruit = terminal.choose("Which fruit?", ["plum", "pear", "fig"])
plant secret = terminal.password("Token: ") ?? ""

for i in 0..=100 {
    terminal.progress(i, 100, label: "copying")
}
```

## Colour, and when there is none

The style functions (`color`, `background`, `bold`, `dim`, `italic`,
`underline`, `style`) give the text wrapped in ANSI escape sequences
when colour is on, and the text unchanged when it is off. Colour is on
when standard output is a terminal, unless:

- `NO_COLOR` is set to anything but `""` ([no-color.org](https://no-color.org)),
- or `TERM` is `dumb`;

and `FORCE_COLOR` (set, and not `0`) turns it on even into a pipe. A
program can decide for itself with `terminal.set_color(good)` or
`set_color(bad)`, say for a `--color=always` option; that wins over all
of the above. `color_enabled()` says what was decided (for
`"stdout"`, or another stream).

Colours are `black`, `red`, `green`, `yellow`, `blue`, `magenta`,
`cyan`, `white` and `gray` (or `grey`), and `bright_` with any of the
first eight, such as `bright_red`. `strip(text)` takes the escape
sequences out again, for measuring or for writing to a file:
`len(terminal.strip(text))` is the width the text shows at.

The decision is made for standard output. Text styled for standard error
is coloured the same way; check `color_enabled("stderr")` first when the
two may differ.

## Terminals and sizes

`is_tty(stream)` says whether `"stdin"`, `"stdout"` (the default) or
`"stderr"` is a terminal rather than a file or a pipe. `size()` gives the
terminal's columns and rows as a tuple; when there is no terminal, it
gives `COLUMNS` and `LINES` from the environment, or else `(80, 24)`.

## Prompts

The prompts write their question to standard output and read a line from
standard input, so they work with input piped in as well as typed.

- `confirm(question, default = bad)` asks `Delete? [y/N]`. `y`, `yes`,
  `n` and `no`, in any case, answer it; anything else asks again. Enter
  alone gives the default, which is the capital in `[y/N]`.
- `choose(question, options, default = 1)` lists the options by number
  and gives the one picked, by its number or its text. Enter gives the
  default, an option's number from 1.
- `password(prompt = "Password: ")` reads a line without showing what is
  typed (when standard input is a terminal), and gives `none` at the end
  of input.

At the end of input (a closed pipe, or Ctrl-D), `confirm` and `choose`
give their default, so a script run without input takes the safe answer.

## Progress bar and spinner

`progress(done, total, label, width = 30)` draws on standard error:

```text
copying [#########---------------------]  30% (30/100)
```

Call it as the work goes on. It redraws its line in place, and ends the
line when `done` reaches `total`. `spinner(step, label)` draws frame
`step` of a spinner (`|`, `/`, `-`, `\`), so count `step` up as the work
goes on; `clear_line()` clears the line when it is done.

Neither draws anything when standard error isn't a terminal, since a line
redrawn in place makes a mess of a file. The progress bar writes one line
there when it is finished instead, `copying 100/100 done`, so a log
still shows the step.

## Platforms

On Windows the console is switched to understand ANSI sequences the
first time something is drawn or coloured (Windows 10 and later, and
Windows Terminal). A console too old for them gets no colour and no bar,
as if it weren't a terminal. `password` turns the console's echo off.

In the browser build (`make wasm`) output goes to JavaScript, never to a
terminal: `is_tty` is `bad`, there is no colour unless `set_color(good)`,
and `size()` is `(80, 24)`.

## Errors

- `ValueError`: a stream other than `"stdin"`, `"stdout"` or `"stderr"`;
  a colour that isn't one of the names above; `choose` with no options or
  a default that isn't an option's number; `progress` with `done` below 0
  or above `total`, a `total` of 0 or less, or a `width` outside 1 to
  1000.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `is_tty` | `is_tty(stream: str = "stdout") -> bool` | is the stream ("stdin", "stdout" or "stderr") a terminal, not a file or a pipe? |
| `size` | `size() -> (int, int)` | the terminal's columns and rows; else COLUMNS and LINES, else (80, 24) |
| `color_enabled` | `color_enabled(stream: str = "stdout") -> bool` | do the style functions colour: a terminal, without NO_COLOR, or as set_color said |
| `set_color` | `set_color(on: bool)` | colour always or never from now on, whatever the stream and the environment |
| `color` | `color(text: str, name: str) -> str` | the text in a colour: red, green, ..., gray or bright_red, ...; unchanged without colour |
| `background` | `background(text: str, name: str) -> str` | the text on a background colour |
| `bold` | `bold(text: str) -> str` | the text in bold |
| `dim` | `dim(text: str) -> str` | the text faint |
| `italic` | `italic(text: str) -> str` | the text in italics (where the terminal can) |
| `underline` | `underline(text: str) -> str` | the text underlined |
| `style` | `style(text: str, color: str = "", background: str = "", bold: bool = bad, dim: bool = bad, italic: bool = bad, underline: bool = bad) -> str` | the text with any of the colours and styles at once |
| `strip` | `strip(text: str) -> str` | the text without its escape sequences (colours, styles, cursor moves) |
| `confirm` | `confirm(question: str, default: bool = bad) -> bool` | ask a yes or no question; Enter or the end of input gives the default |
| `choose` | `choose(question: str, options: list[str], default: int = 1) -> str` | list the options by number and give the one picked; Enter or the end of input gives the default |
| `password` | `password(prompt: str = "Password: ") -> str?` | read a line without showing what is typed; none at the end of input |
| `progress` | `progress(done: int, total: int, label: str = "", width: int = 30)` | draw a progress bar on standard error, ending the line when done reaches total |
| `spinner` | `spinner(step: int, label: str = "")` | draw frame `step` of a spinner on standard error |
| `clear_line` | `clear_line()` | clear the spinner's or bar's line on standard error |
<!-- reference:end -->
