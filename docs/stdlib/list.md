# list

The methods of lists, `list[T]`. They need no `seed`:

```plum
plant xs = [3, 1, 2]
xs.push(4)                          # in place: xs is [3, 1, 2, 4]
drop(xs.pop(), xs)                  # 4 [3, 1, 2]
drop(xs.sorted(), xs)               # [1, 2, 3] [3, 1, 2]
drop(xs.map((n) => n * 10))         # [30, 10, 20]
drop(xs.index_of(2) ?? -1)          # 2
```

`[x].repeat(n)` makes a list of `n` copies of `x` (`[bad].repeat(100)`),
and `list(0..n)` a list of the numbers of a range; `[x] * n` is an error
that points to `repeat`, as `"ab" * 3` does for text.

Some methods change the list they are called on: `push`, `pop`,
`insert`, `remove_at`, `clear`, `reverse` and `sort`. Called on a
variable, they change that variable's list in place (copying it first if
another variable shares it, spec section 11.1). `reverse` and `sort` give
`none`, so they can't be chained: `xs.reverse().join("")` is a compile
error that says so. `reversed`, `sorted` and `sorted_by` give a new list
and leave the list as it is. The others never change the list.

Indexes count from 0 and are never negative (spec section 3.4):
`xs[-1]` is an error, and `xs.last()` gives the last item, as `T?` since
the list may be empty. `pop` and `remove_at` give the item they remove. `contains` and
`index_of` compare items with `==`, so objects with an `equals` method
(spec section 8.5) are found by it. `sort` and `sorted` order numbers,
strings, or objects with a `compare` method; `sorted_by` orders by a key
that is a number or a string, and keeps items with equal keys in their
order.

`max` and `min` give the largest and smallest item as `T?` (`none` for
an empty list), ordering like `sort`: numbers, strings, or objects by
their `compare`. `max_by` and `min_by` order by a key that is a number or
a string. All four give the first of equal items. `sum` adds up a list of
`int` or `byte` (giving an `int`) or of `float` (giving a `float`); an
empty list sums to `0` or `0.0`.

```plum
plant widths = ["id", "name", "total"].map((k) => len(k))
drop(widths.max() ?? 0, widths.sum())                   # 5 11
drop(["pear", "fig"].min_by((w) => len(w)) ?? "")       # fig
```

`for i, x in xs.enumerate()` gives each item with its position; it is
written only as the list of a `for` loop.

## Errors

- `OverflowError`: `sum` of ints whose total doesn't fit in an `int`.
- `IndexError`: `pop` on an empty list; `insert` or `remove_at` with an
  index out of range (`insert` takes 0 to `len(xs)`).
- `ValueError`: `push` or `insert` on a list that already holds 2^27
  items, the most a list can hold, or `repeat` or `list(a..b)` making a
  longer one (spec section 11.4); `repeat` with a negative count; `join`
  when the text would be longer than a `str` can hold.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `push` | `push(self: list[T], value: T)` | add value at the end (in place) |
| `pop` | `pop(self: list[T]) -> T` | remove the last item and give it; an IndexError if the list is empty |
| `insert` | `insert(self: list[T], index: int, value: T)` | put value at index (0 to len), moving the items after it along (in place) |
| `remove_at` | `remove_at(self: list[T], index: int) -> T` | remove the item at index and give it |
| `first` | `first(self: list[T]) -> T?` | the first item, or none if the list is empty |
| `last` | `last(self: list[T]) -> T?` | the last item, or none if the list is empty |
| `clear` | `clear(self: list[T])` | remove every item (in place) |
| `repeat` | `repeat(self: list[T], times: int) -> list[T]` | the items that many times over: [0].repeat(3) is [0, 0, 0] |
| `reverse` | `reverse(self: list[T])` | reverse the order of the items in place; gives none (reversed() gives a new list) |
| `reversed` | `reversed(self: list[T]) -> list[T]` | a copy with the items in reverse order |
| `sort` | `sort(self: list[T])` | sort in place, smallest first (numbers, strings or objects with compare()); gives none (sorted() gives a new list) |
| `sorted` | `sorted(self: list[T]) -> list[T]` | a sorted copy, smallest first |
| `sorted_by` | `sorted_by(self: list[T], key: (T) -> K) -> list[T]` | a copy sorted by key(item), a number or a str; equal keys keep their order |
| `max` | `max(self: list[T]) -> T?` | the largest item (numbers, strings or objects with compare()), the first of equal ones; none if the list is empty |
| `min` | `min(self: list[T]) -> T?` | the smallest item, the first of equal ones; none if the list is empty |
| `max_by` | `max_by(self: list[T], key: (T) -> K) -> T?` | the item with the largest key(item), a number or a str; none if the list is empty |
| `min_by` | `min_by(self: list[T], key: (T) -> K) -> T?` | the item with the smallest key(item); none if the list is empty |
| `sum` | `sum(self: list[num]) -> num` | the items added up, 0 for an empty list; an int list gives an int, a float list a float |
| `contains` | `contains(self: list[T], value: T) -> bool` | is value in the list? (the same as value in xs) |
| `index_of` | `index_of(self: list[T], value: T) -> int?` | the position of the first item equal to value, or none |
| `join` | `join(self: list[str], separator: str = "") -> str` | the strings one after another, with separator between them |
| `map` | `map(self: list[T], f: (T) -> U) -> list[U]` | a list of f(item) for every item |
| `filter` | `filter(self: list[T], test: (T) -> bool) -> list[T]` | the items test gives good for, in order |
| `reduce` | `reduce(self: list[T], f: (A, T) -> A, initial: A) -> A` | f(total, item) for every item in turn, starting from initial |
| `any` | `any(self: list[T], test: (T) -> bool) -> bool` | does test give good for some item? (bad for an empty list) |
| `all` | `all(self: list[T], test: (T) -> bool) -> bool` | does test give good for every item? (good for an empty list) |
| `find` | `find(self: list[T], test: (T) -> bool) -> T?` | the first item test gives good for, or none |
<!-- reference:end -->
