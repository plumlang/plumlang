# counter

The methods of counters, `counter[T]`: how many times each value was
counted. They need no `seed`:

```plum
plant words = counter("the cat and the hat".split(" "))
drop(words["the"], words["dog"], len(words))   # 2 0 4
words.add("cat", 2)
drop(words.most_common(2), words.total())      # [("cat", 3), ("the", 2)] 7
drop(words.remove("and"), "and" in words)      # 1 bad
```

`counter(xs)` counts a list's items; `counter()` takes its type from
context, like `set()`, and `counter[T]()` says it. A counter counts values
that could be map keys: `int`, `str`, `bool`, `byte`, a kind, or a tuple
of them.

`c[x]` is how many times `x` was counted, `0` if it never was. Counts
change only through `add` and `remove`: `add(x, n)` counts `n` more (or
fewer, for a negative `n`), and a count that falls to 0 or below takes
`x` out, so every value in a counter has a count of 1 or more. `len(c)`
is the number of different values; `for x, n in c` goes over them and
their counts in the order they were first counted.

`most_common(n)` gives the `n` values counted most, most first, as
`(value, count)` tuples, equal counts in the order they were first
counted; without `n` it gives them all. `to_map()` gives the counts as a
`map[T, int]`, for `json.stringify` and anything else that takes a map.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `add` | `add(self: counter[T], value: T, times: int = 1)` | count value times more (in place); a count that falls to 0 or below removes the value |
| `remove` | `remove(self: counter[T], value: T) -> int` | remove value and give the count it had, 0 if it wasn't there |
| `most_common` | `most_common(self: counter[T], n: int? = none) -> list[(T, int)]` | the n values counted most (all of them without n), with their counts, most first; equal counts in the order they were first counted |
| `total` | `total(self: counter[T]) -> int` | all the counts added up |
| `to_map` | `to_map(self: counter[T]) -> map[T, int]` | the counts as a map |
| `clear` | `clear(self: counter[T])` | remove every value (in place) |
<!-- reference:end -->
