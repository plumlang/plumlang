# datetime

Dates, times of day, instants in a time zone, and durations: arithmetic,
comparison, ISO 8601 text, and formatting with patterns.

```plum
seed datetime
seed datetime { DateTime, Date, Time, duration, zone, UTC }

plant paris = zone("Europe/Paris")
plant meeting = DateTime(2024, 3, 30, 9, 30, zone: paris)
drop(meeting)                                    # 2024-03-30T09:30:00+01:00
drop(meeting.add_days(1))                        # 2024-03-31T09:30:00+02:00
drop(meeting.add(duration(hours: 24)))           # 2024-03-31T10:30:00+02:00
drop(meeting.to_utc())                           # 2024-03-30T08:30:00Z
drop(meeting.format("%A %d %B, %H:%M %Z"))       # Saturday 30 March, 09:30 CET

plant d = datetime.parse("2024-02-29T13:45:00Z")
drop(d.weekday(), d.yearday(), d.date().add_years(1))   # 4 60 2025-02-28
drop(datetime.parse("2024-03-01T00:00:00Z").since(d))   # PT10H15M
drop(Date(2024, 1, 1).days_until(Date(2025, 1, 1)))     # 366
drop(datetime.parse_duration("PT1H30M") * 2.0)          # PT3H
```

Dates are in the Gregorian calendar, from 0001-01-01 to 9999-12-31, and
times count microseconds; there are no leap seconds. The module is written
in Plumlang (`src/stdlib/plum/datetime.plum`) on top of `time` and the
time zones in C (`src/stdlib/zone.c`), and built into the binary. For
measuring how long something takes, use `time.clock()`.

## Values

| Type | What it is | Prints as |
|---|---|---|
| `Date(year, month, day)` | a day in the calendar | `2024-02-29` |
| `Time(hour, minute = 0, second = 0, micro = 0)` | a time of day | `13:45:00`, `13:45:00.25` |
| `DateTime(year, month, day, hour = 0, minute = 0, second = 0, micro = 0, zone = local)` | an instant, as the clocks of a zone show it | `2024-03-10T03:30:00-04:00`, `2024-02-29T13:45:00Z` |
| `Duration` | a length of time, made with `duration(days, hours, minutes, seconds)` | ISO 8601: `P1DT2H30M`, `PT0.5S`, `-PT1H` |
| `Zone` | a time zone | its name |

Making one checks it: `Date(2023, 2, 29)` is a `ValueError`. Their fields
(`d.year`, `dt.hour`, `dt.offset`, `dt.zone`, ...) are for reading; to get
another value, use the methods, which make new ones.

All four compare with `==`, `<` and the rest, and sort. Two `DateTime`s
are equal when they are the same instant, whatever their zones show.
Durations add, subtract, negate, and scale by a number (`d * 1.5`,
`d / 4.0`); `d.seconds()` is the length in seconds and `d.micros()` in
microseconds.

| Date | |
|---|---|
| `weekday() -> int` | 1 for Monday to 7 for Sunday |
| `yearday() -> int` | 1 to 366 |
| `add_days(n)`, `add_months(n)`, `add_years(n) -> Date` | later (or earlier) in the calendar; Jan 31 plus a month is the end of February, and Feb 29 plus a year is Feb 28 |
| `days_until(other: Date) -> int` | days from this date to `other` |
| `at(time: Time? = none, zone: Zone? = none) -> DateTime` | this date at that time (midnight) in that zone (local) |
| `format(pattern) -> str` | see [Formatting](#formatting) |

| DateTime | |
|---|---|
| `date() -> Date`, `time() -> Time` | its parts |
| `timestamp() -> float` | seconds since 1970-01-01 00:00 UTC, as `time.now()` gives them |
| `weekday()`, `yearday()` | as for a date |
| `to_zone(zone)`, `to_utc()`, `to_local() -> DateTime` | the same instant, shown in another zone |
| `add(d: Duration) -> DateTime` | the instant `d` later: elapsed time, whatever the clocks do |
| `since(other: DateTime) -> Duration` | how long from `other` to this |
| `add_days(n)`, `add_months(n)`, `add_years(n) -> DateTime` | the same time of day on another day, in the same zone |
| `format(pattern) -> str` | see [Formatting](#formatting) |

Operators work only between two values of the same type, so a duration is
added to an instant with `add` (`dt.add(-d)` goes back), and the time
between two instants is `since`.

## Functions

| Function | What it does |
|---|---|
| `now(zone: Zone? = none) -> DateTime` | the time now, in `zone` (local) |
| `today(zone: Zone? = none) -> Date` | today's date there |
| `from_timestamp(t: float, zone: Zone? = none) -> DateTime` | the instant `t` seconds after 1970-01-01 00:00 UTC |
| `duration(days = 0, hours = 0, minutes = 0, seconds = 0.0) -> Duration` | a duration, added up from its parts; any may be negative |
| `parse(text, zone: Zone? = none) -> DateTime` | ISO 8601 (RFC 3339), see [Parsing](#parsing) |
| `parse_date(text) -> Date`, `parse_time(text) -> Time` | `2024-02-29`; `13:45`, `13:45:00`, `13:45:00.25` |
| `parse_duration(text) -> Duration` | `P1DT2H30M`, `PT0.5S`, `P2W`, `-PT1H` |
| `parse_format(text, pattern, zone: Zone? = none) -> DateTime` | text written as a pattern says |
| `zone(name: str) -> Zone` | a time zone, see [Time zones](#time-zones) |
| `local() -> Zone` | the system's local time zone |
| `UTC` | the UTC zone |
| `is_leap_year(year) -> bool`, `days_in_month(year, month) -> int` | the calendar |

## Time zones

Without `zone:`, times are local, as in `time.format`. `zone(name)` takes:

- `"UTC"`.
- An offset: `"+05:30"`, `"-0800"`, `"+09"`.
- A name in the system's time zone database: `"Europe/Paris"`,
  `"America/New_York"`. It is read from the directory `TZDIR` names, or
  `/usr/share/zoneinfo` (Linux, macOS and the BSDs). Windows has no such
  database: set `TZDIR` to one, or use the forms above and below.
- A POSIX TZ rule, which means the same everywhere:
  `"EST5EDT,M3.2.0,M11.1.0"`, `"CET-1CEST,M3.5.0,M10.5.0/3"`. As POSIX has
  it, the offset counts hours west of UTC: `EST5` is UTC−5, and `UTC+5`
  is UTC−5 too.

`local()` is the zone the system uses, through the C library, so it
follows `TZ` where that is set; its name is the database's name for it
when that can be told (`"Asia/Kolkata"`), else `"local"`. On Windows,
local times before 1970 have the offset of 1970.

When the clocks change, some wall-clock times come twice and some never
come. `DateTime(...)` (and `parse` and the calendar methods) takes the
first of two, and moves one that never comes forward by the gap:

```plum
plant ny = zone("America/New_York")
drop(DateTime(2024, 3, 10, 2, 30, zone: ny))    # 2024-03-10T03:30:00-04:00
plant first = DateTime(2024, 11, 3, 1, 30, zone: ny)
drop(first, first.add(duration(hours: 1)))     # 2024-11-03T01:30:00-04:00 2024-11-03T01:30:00-05:00
```

A `Zone`'s `offset_at(t: float) -> int` is its offset from UTC in seconds
at the instant `t`, and `abbrev_at(t: float) -> str` its abbreviation
then (`CET`, `CEST`).

## Formatting

`format(pattern)` knows the patterns of `time.format`, and a few more.
Names are in English, whatever the system's language.

| Pattern | Gives | Pattern | Gives |
|---|---|---|---|
| `%Y` | year, 2024 | `%y` | year, 24 |
| `%m` | month, 01 to 12 | `%B` / `%b` | month name, February / Feb |
| `%d` | day, 01 to 31 | `%A` / `%a` | weekday name, Thursday / Thu |
| `%j` | day of the year, 001 to 366 | `%u` | weekday, 1 Monday to 7 Sunday |
| `%H` | hour, 00 to 23 | `%I` | hour, 01 to 12 |
| `%M` | minute | `%p` | AM or PM |
| `%S` | second | `%f` | microseconds, 000000 to 999999 |
| `%z` | offset, +0530 | `%Z` | zone abbreviation, CET |
| `%%` | a `%` | | |

A `Date` has no time of day and a `Time` no date, so those patterns are
a `ValueError` there, as are `%z` and `%Z` for both. `to_str()` and `drop`
give ISO 8601.

## Parsing

`parse` reads ISO 8601 as RFC 3339 writes it: a date `YYYY-MM-DD`, then
optionally `T` (or a space) and a time `hh:mm`, `hh:mm:ss` or
`hh:mm:ss.fraction` (up to 9 digits; past microseconds they are
dropped), and an offset `Z`, `+hh:mm`, `+hhmm` or `+hh`. With an offset,
the result is in that offset's zone (`Z` and `+00:00` give UTC); without
one, the time is in `zone` (local). Week dates, ordinal dates and the
basic format without `-` and `:` aren't taken; `parse_format` reads those
with a pattern:

```plum
drop(datetime.parse_format("20240229T134500Z", "%Y%m%dT%H%M%S%z"))    # 2024-02-29T13:45:00Z
drop(datetime.parse_format("31/12/1999 11:59 PM", "%d/%m/%Y %I:%M %p", zone: UTC))
```

`parse_format` takes the patterns of `format` but `%Z`, `%j` and `%u`;
`%a` and `%A` skip a weekday's name, and month names may be in any case.
Parts the pattern leaves out are 1970-01-01 00:00:00.

`parse_duration` takes weeks, days, hours, minutes and seconds (with a
fraction); years and months have no fixed length, so they are a
`ValueError`.

## Errors

- `ValueError`: a date, time or duration that doesn't exist or is out of
  range (`Date(2023, 2, 29)`, `Time(24, 0)`, a result past the year 9999);
  text `parse`, `parse_date`, `parse_time`, `parse_duration` or
  `parse_format` can't read, with what is wrong and where; a pattern
  `format` doesn't know; a time zone that isn't there; a duration divided
  by 0.
