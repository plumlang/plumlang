# deque

The methods of deques, `deque[T]`: queues open at both ends. They need
no `seed`:

```plum
plant queue = deque([2, 3])
queue.push_front(1)
queue.push_back(4)
drop(queue, len(queue))                        # deque([1, 2, 3, 4]) 4
drop(queue.pop_front(), queue.pop_back())      # 1 4
drop(queue.first(), queue.last(), 3 in queue)  # 2 3 good
```

`deque(xs)` makes a deque of a list's items, front to back; `deque()`
takes its type from context, like `set()`, and `deque[T]()` says it.
Adding or removing at either end takes O(1) time. `pop_front` and
`pop_back` on an empty deque throw an `IndexError`; `first` and `last`
give `none` instead.

A deque has no index: `to_list()` gives its items, and `for x in queue`
goes over them front to back. Like a list it is a value (spec 11.1), so
`push_back`, `push_front`, `pop_back`, `pop_front` and `clear` change the
variable they are called on, and no copy of it.

A breadth-first search keeps the places still to visit in one:

```plum
plant edges = {1: [2, 3], 2: [4], 3: [4], 4: []}
plant todo = deque([1])
plant seen = set([1])
while len(todo) > 0 {
    plant at = todo.pop_front()
    drop(at)
    for next in edges[at] {
        if not (next in seen) {
            seen.add(next)
            todo.push_back(next)
        }
    }
}
```

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `push_back` | `push_back(self: deque[T], value: T)` | add value at the back (in place), in O(1) |
| `push_front` | `push_front(self: deque[T], value: T)` | add value at the front (in place), in O(1) |
| `pop_back` | `pop_back(self: deque[T]) -> T` | remove the item at the back and give it, in O(1); an IndexError if the deque is empty |
| `pop_front` | `pop_front(self: deque[T]) -> T` | remove the item at the front and give it, in O(1); an IndexError if the deque is empty |
| `first` | `first(self: deque[T]) -> T?` | the item at the front, or none if the deque is empty |
| `last` | `last(self: deque[T]) -> T?` | the item at the back, or none if the deque is empty |
| `clear` | `clear(self: deque[T])` | remove every item (in place) |
| `to_list` | `to_list(self: deque[T]) -> list[T]` | the items front to back, as a list |
<!-- reference:end -->
