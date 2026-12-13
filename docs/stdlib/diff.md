# diff

What changed between two texts: line by line, as a unified diff like
`diff -u` and `git diff` print, and as a single number for how alike they
are. For tools, for tests that show what differs, and for reviewing
changes a program is about to make.

```plum
seed diff

plant before = "apple\nbanana\ncherry\n"
plant after = "apple\nblueberry\ncherry\ndate\n"
drop(diff.unified(before, after, from_name: "fruit.txt", to_name: "fruit.txt"))
```

```
--- fruit.txt
+++ fruit.txt
@@ -1,3 +1,4 @@
 apple
-banana
+blueberry
 cherry
+date
```

```plum
drop(diff.lines(before, after))
# ["  apple", "- banana", "+ blueberry", "  cherry", "+ date"]
drop(diff.ratio("kitten", "sitting"))      # 0.6153846153846154
```

## How texts are compared

A line is the text up to and including its `\n`, so `\r\n` line ends are
kept as part of the line, and a last line without a `\n` differs from the
same line with one. The differences are found with Myers' algorithm
("An O(ND) Difference Algorithm and Its Variations", 1986), the one
`git diff` and GNU `diff` use: the result removes and adds as few lines
as possible. When several shortest answers exist, it may pick a different
one from `diff` or `git`; each is correct.

The time grows with the length of the texts times the number of
differences: texts that are mostly the same are quick at any size, and
two unrelated texts of 20,000 lines or characters take about a second.

## lines

`lines(a, b)` gives every line of both texts in order, without its line
break, marked `"  "` if both texts have it, `"- "` if only `a` does and
`"+ "` if only `b` does. Within a change, the removed lines come before
the added ones.

## unified

`unified(a, b)` gives the changes as a unified diff, which `patch` and
`git apply` read: a `---` and `+++` header with `from_name` and `to_name`
(`a` and `b` unless given), then a hunk for each group of changes, with
`context` unchanged lines (3 unless given) around it. Changes closer
together than twice the context share a hunk. A hunk's header gives the
first line and the number of lines on each side, as `diff -u` writes it:
`@@ -9,3 +9,4 @@`, `@@ -2 +2 @@` for one line, `@@ -0,0 +1,2 @@` before the
first line. A line at the end of a text without a line break is followed
by `\ No newline at end of file`. Two equal texts give `""`.

## ratio

`ratio(a, b)` is how alike two texts are, from `0.0` (nothing in common)
to `1.0` (the same): twice the number of characters they have in common,
in order, over the number of characters in both (two empty texts give
`1.0`). It counts characters, not bytes. The formula is that of Python's
`difflib` `ratio`, but on the exact longest common subsequence, which
difflib only approximates, so the two can differ a little.

## Errors

- `ValueError` from `unified` when `context` is negative or more than
  1000000, or when `from_name` or `to_name` holds a line break, like
  `diff.unified: context must be 0 to 1000000 lines, not -3`.
- `ValueError` from `lines` or `unified` if the result would be larger
  than a list or a `str` can hold.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `lines` | `lines(a: str, b: str) -> list[str]` | every line of a and b in order, marked "  " (in both), "- " (only in a) or "+ " (only in b) |
| `unified` | `unified(a: str, b: str, from_name: str = "a", to_name: str = "b", context: int = 3) -> str` | the changes from a to b as a unified diff, with context lines around each; "" if the texts are the same |
| `ratio` | `ratio(a: str, b: str) -> float` | how alike the texts are, 0.0 to 1.0: twice the characters they share in order, over the characters in both |
<!-- reference:end -->
