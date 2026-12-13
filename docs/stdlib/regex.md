# regex

Regular expressions: find, check, replace and split text by pattern. The
engine runs in time linear in the text, whatever the pattern, so a
pattern from a user or a config file can't hang the program: there is no
backtracking, and the features that need it (backreferences and
lookaround) are left out.

```plum
seed regex

if plant m = regex.search(r"(?<year>\d{4})-(?<month>\d\d)", "due 2026-12-13") {
    drop(m["0"], m["year"], m["month"])           # 2026-12 2026 12
}
drop(regex.full_match(r"\d+", "42") != none)      # good
drop(regex.contains(r"(?i)error", "An ERROR"))    # good
drop(regex.find_all(r"\w+", "héllo wörld, 你好")) # ["héllo", "wörld", "你好"]
drop(regex.replace(r"(\w+)@(\w+)", "bob@home", r"$2:$1"))  # home:bob
drop(regex.split(r"\s*,\s*", "a , b,c"))          # ["a", "b", "c"]
drop(regex.escape("1+1=2"))                       # 1\+1=2
```

Write patterns as raw strings, `r"..."`: in an ordinary string `\d` is
an error and `{2}` is interpolation.

## Matches

`full_match` needs the whole text to match; `search` finds the first
match anywhere. Both give the match's groups as a map, or `none`:

- `"0"` is the whole match, `"1"`, `"2"` and on the groups in the order
  their `(` appear, and a named group, `(?<name>...)` or
  `(?P<name>...)`, is there under its name as well as its number.
- A group that took no part in the match is `""`.

When several matches start at the same place, the one the pattern
prefers wins, as in Perl, Python and JavaScript: alternatives are tried
left to right, `*` `+` `?` take as much as they can and `*?` `+?` `??`
as little. So `search("a|ab", "ab")` matches `a`, while
`full_match("a|ab", "ab")` matches `ab`, the only way the whole text
matches.

`find_all`, `search_all`, `replace` and `split` go through the text left
to right, each match starting where the last one ended. A match may be
empty (`x*` matches nothing between letters), but not right where the
last match ended, so `replace("x*", "abxd", "-")` is `-a-b-d-`.

`split` gives the text between matches. An empty text gives `[""]`, an
empty match at the very start splits nothing off, and `split("", "abc")`
is `["a", "b", "c"]`.

In a `replace` replacement, `$1` or `${1}` is a group's text, `${name}` a
named group's, `$0` the whole match, and `$$` a `$`. A group that took no
part puts in nothing.

## Syntax

| Pattern | Matches |
|---|---|
| `a`, `é`, `\.` | that character; a `\` before any ASCII punctuation makes it literal |
| `.` | any character but a newline (with the `s` flag, any) |
| `[abc]`, `[a-z]`, `[^abc]` | one character of the set, of the range, or not in the set; `]` first in a set is literal |
| `\d` `\D` | an ASCII digit 0 to 9, or not |
| `\w` `\W` | a letter or digit of any script, or `_`; or not |
| `\s` `\S` | white space (Unicode's), or not |
| `\n` `\t` `\r` `\f` `\v` `\a` `\e` `\0` | newline, tab, return, form feed, vertical tab, bell, escape, NUL |
| `\x41` `\x{1F600}` `é` `\u{e9}` | the character with that code point |
| `xy`, `x\|y` | `x` then `y`; `x` or else `y` |
| `x*` `x+` `x?` | 0 or more, 1 or more, 0 or 1 of `x`, as many as can be |
| `x{2}` `x{2,}` `x{2,5}` | exactly 2, 2 or more, 2 to 5 (counts up to 1000) |
| `x*?` `x+?` `x??` `x{2,5}?` | the same, as few as can be |
| `(x)` | a group, captured as the next number |
| `(?<name>x)`, `(?P<name>x)` | a group captured under a name too |
| `(?:x)` | a group that isn't captured |
| `^` `$` | the start and end of the text (with the `m` flag, of a line) |
| `\A` `\z` | the start and end of the text, always |
| `\b` `\B` | between a `\w` character and a non-`\w` one (or an end), or not |
| `(?i)` `(?m)` `(?s)` | flags, to the end of the group they're in: `i` ignores case, `m` makes `^` `$` match at lines, `s` lets `.` match a newline |
| `(?i-s)`, `(?i:x)` | flags on and off; flags for `x` only |

A `{` that doesn't start a count, as in `x{,2}`, is literal.

## Unicode

Patterns and text are UTF-8 and the engine works on characters: `.`
matches `😀` whole, and `[à-ÿ]` is a range of characters, not bytes.

- `\w` and `\b` know the letters and digits of the scripts in common use
  (Latin, Greek, Cyrillic, Armenian, Hebrew, Arabic, the Indic scripts,
  Thai, Georgian, Hangul, kana, CJK ideographs and more) by Unicode
  block; it is not the full Unicode table. `\d` is ASCII only, so `\d+`
  never matches digits that `int()` couldn't read.
- `(?i)` uses simple case folding for Latin, Greek, Cyrillic, Armenian,
  Georgian and fullwidth letters: `(?i)σ` matches `Σ` and `ς`, and
  `(?i)k` the Kelvin sign. A character that folds to two (`ß` to `ss`)
  matches only itself.
- Text that isn't valid UTF-8 is matched byte by byte where it is
  broken: each bad byte is one character that only `.` and negated sets
  such as `[^a]` match.

## Limits

- A pattern compiles to a program of at most 65,536 steps, once its
  counts are written out: `(?:a{1000}){1000}` is too big. Many groups
  lower the limit.
- One search takes time in proportion to the length of the text times
  the size of the pattern. Finding every match in a long text can take
  longer, when matches are short and the pattern looks far ahead each
  time.
- Compiled patterns are kept (the last 16), so a pattern used in a loop
  is parsed once.
- In rare patterns, a repeated group that can match nothing, the groups
  captured can differ from Perl's (`(a|)+` and the like); the match
  itself is the same.

## Errors

- `ValueError` for a pattern that isn't valid, with what is wrong and
  where, like
  `regex.search: bad pattern "(ab": the ( at character 1 has no closing )`.
  Backreferences (`\1`), lookaround (`(?=x)`, `(?<!x)`), `\p{...}`
  classes, and flags other than `i`, `m` and `s` are errors that say
  they aren't supported.
- `ValueError` from `replace` for a `$` not followed by a group number,
  `{name}` or `$`, and for a group the pattern doesn't have.

```plum
try {
    drop(regex.find_all(user_pattern, text))
} catch e: ValueError {
    drop("bad pattern: {e.message}")
}
```

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `full_match` | `full_match(pattern: str, text: str) -> map[str, str]?` | the groups if the whole text matches, else none |
| `search` | `search(pattern: str, text: str) -> map[str, str]?` | the groups of the first match anywhere in the text, or none |
| `contains` | `contains(pattern: str, text: str) -> bool` | does the pattern match anywhere in the text? |
| `find_all` | `find_all(pattern: str, text: str) -> list[str]` | the text of every match, left to right, not overlapping |
| `search_all` | `search_all(pattern: str, text: str) -> list[map[str, str]]` | the groups of every match, left to right, not overlapping |
| `replace` | `replace(pattern: str, text: str, replacement: str) -> str` | every match replaced; $1, ${name} and $0 in the replacement are the groups, $$ a $ |
| `split` | `split(pattern: str, text: str) -> list[str]` | the text split around every match |
| `escape` | `escape(text: str) -> str` | the text with a \ before every character that means something in a pattern |
<!-- reference:end -->
