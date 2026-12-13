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

| Name | Signature | What it does |
|---|---|---|
| `debug` | `debug(message: str, fields: Json = none)` | write a message at level debug |
| `info` | `info(message: str, fields: Json = none)` | write a message at level info |
| `warn` | `warn(message: str, fields: Json = none)` | write a message at level warn |
| `error` | `error(message: str, fields: Json = none)` | write a message at level error |
| `set_level` | `set_level(level: str)` | leave out messages below `level`: `"debug"`, `"info"` (the start), `"warn"` or `"error"` |
| `level` | `level() -> str` | the level messages are written from |
| `enabled` | `enabled(level: str) -> bool` | would a message at `level` be written? |
| `show_time` | `show_time(on: bool, utc: bool = bad)` | start each line with the date and time (the default), or not; in UTC with `utc` |
| `format` | `format(level: str, message: str, fields: Json = none) -> str` | the line a message is written as, without its line break |
| `LEVELS` | `LEVELS: list[str]` | `["debug", "info", "warn", "error"]` |
