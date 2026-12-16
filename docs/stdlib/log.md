# log

Messages about what a program is doing, on standard error, each with its
time and level, so they stay apart from the program's output. It is
written in Plumlang, in `src/stdlib/plum/log.plum`.

```plum
seed log

log.info("starting")
log.warn("disk almost full", {"free": "2%", "path": "/var"})
log.debug("not shown: debug is below info")
log.set_level("debug")
log.debug("now it is", {"id": 3, "retry": good})
```

```text
2026-12-13 14:03:07 INFO  starting
2026-12-13 14:03:07 WARN  disk almost full free=2% path=/var
2026-12-13 14:03:07 DEBUG now it is id=3 retry=true
```

- There are four levels, `debug` < `info` < `warn` < `error`. Messages
  below the level set with `set_level` are left out; it is `info` at
  first. Level names may be in either case.
- A line is the local date and time, the level, the message and the
  fields. `show_time(bad)` leaves the time out (for a service whose
  logs are stamped by what collects them), and `show_time(good, utc:
  good)` writes it in UTC, `2026-12-13T14:03:07Z`.
- Fields are a map, written `key=value` after the message in their
  order. Text is written as it is, unless it is empty or holds a space,
  `=`, `"`, a tab or a line break: then it is quoted like JSON. Other
  values are written as JSON (`true`, `0.5`, `null`, `[1,2]`).
- A message is always one line: line breaks in it are written `\n`.
- `format(level, message, fields)` gives the line without writing it,
  and `enabled(level)` says whether a level is written, for a message
  that costs something to make.

To choose the level when the program starts, read it from the
environment:

```plum
seed log
seed os

log.set_level(os.env("LOG_LEVEL") ?? "info")
```

## Errors

- `ValueError`: a level that isn't `debug`, `info`, `warn` or `error`
  (from `set_level`, `enabled` and `format`); fields that aren't a map.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `LEVELS` | `LEVELS: list[str]` | The levels, lowest first: debug, info, warn and error. |
| `set_level` | `set_level(level: str)` | Leave out messages below `level`: "debug", "info", "warn" or "error". |
| `level` | `level() -> str` | The level messages are shown from: "debug", "info", "warn" or "error". |
| `show_time` | `show_time(on: bool, utc: bool = bad)` | Start each line with the date and time (the default), or not. With utc, the time is UTC and ends in Z; else it is local time. |
| `enabled` | `enabled(level: str) -> bool` | Would a message at `level` be written? |
| `debug` | `debug(message: str, fields: Json = none)` | Write `message` at level debug, with `fields` (a map) after it as key=value. |
| `info` | `info(message: str, fields: Json = none)` | Write `message` at level info, with `fields` (a map) after it as key=value. |
| `warn` | `warn(message: str, fields: Json = none)` | Write `message` at level warn, with `fields` (a map) after it as key=value. |
| `error` | `error(message: str, fields: Json = none)` | Write `message` at level error, with `fields` (a map) after it as key=value. |
| `format` | `format(level: str, message: str, fields: Json = none) -> str` | The line a message is written as, without its line break. |
<!-- reference:end -->
