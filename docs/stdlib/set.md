# set

The methods of sets, `set[T]`. They need no `seed`:

```plum
plant seen = set(["a", "b"])
seen.add("c")
seen.add("a")                          # already there: nothing changes
drop(seen, seen.contains("b"))         # set(["a", "b", "c"]) good
drop(seen.remove("b"), seen.remove("z"), len(seen))   # good bad 2
```

`set(xs)` makes a set of a list's items; values keep the order they were
first added in. `x in s` is the same as `s.contains(x)`. `add`, `remove`
and `clear` change the set in place; `remove` gives whether the value was
there.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `add` | `add(self: set[T], value: T)` | add value (in place); a value already there stays where it is |
| `remove` | `remove(self: set[T], value: T) -> bool` | remove value; good if it was there |
| `contains` | `contains(self: set[T], value: T) -> bool` | is value in the set? (the same as value in s) |
| `clear` | `clear(self: set[T])` | remove every value (in place) |
<!-- reference:end -->
