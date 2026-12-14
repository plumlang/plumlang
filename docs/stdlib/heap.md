# heap

The methods of heaps, `heap[T]`: priority queues, which give back their
smallest item first. They need no `seed`:

```plum
plant h = heap([5, 1, 4])
h.push(2)
drop(h, h.peek(), len(h))                      # heap([1, 2, 4, 5]) 1 4
drop(h.pop(), h.pop(), h.sorted())             # 1 2 [4, 5]
```

`push` and `pop` take O(log n) time, `peek` O(1). `pop` on an empty heap
throws an `IndexError`; `peek` gives `none` instead. Items that order the
same come out in the order they were pushed. Printing a heap, `sorted()`
and `for x in h` show its items in the order `pop` would give them,
without changing it.

A heap orders numbers, strings and tuples of them by themselves, as
`sort()` does: `heap(xs)` builds one from a list in O(n), and
`heap[int]()` or `heap()` (its type from context) starts empty. Anything
else needs a key: `heap[T](key: f)` orders each item by `f(item)`, a
number, a string or a tuple of them, worked out once when it is pushed.

```plum
tree Task {
    name: str
    priority: int
}

plant todo = heap[Task](key: (t) => -t.priority)   # the highest priority first
todo.push(Task("tidy", 1))
todo.push(Task("ship", 3))
todo.push(Task("test", 3))
while plant next = todo.peek() {
    drop(todo.pop().name)                          # ship, test, tidy
}
```

Like a list a heap is a value (spec 11.1): `push`, `pop` and `clear`
change the variable they are called on, and no copy of it.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `push` | `push(self: heap[T], value: T)` | add value (in place), in O(log n); a heap with a key calls it once, here |
| `pop` | `pop(self: heap[T]) -> T` | remove the smallest item and give it, in O(log n); equal ones come out in the order they went in; an IndexError if the heap is empty |
| `peek` | `peek(self: heap[T]) -> T?` | the smallest item without removing it, in O(1); none if the heap is empty |
| `clear` | `clear(self: heap[T])` | remove every item (in place) |
| `sorted` | `sorted(self: heap[T]) -> list[T]` | the items in the order pop() would give them, as a list; the heap stays as it is |
<!-- reference:end -->
