# Pointer

The methods of `Pointer` values: addresses that C code gives a program
through foreign functions, and takes back (spec 15, [ffi.md](../ffi.md)).
They need no `seed`.

A `Pointer` is opaque: Plumlang never reads, writes or frees what it
points at. It prints as `<Pointer>`. A C function that returns `NULL`
gives `none` when its result is declared `Pointer?`, and passing `none`
for a `Pointer?` parameter passes `NULL`.

```plum
foreign "./counter" {
    branch counter_new(start: int) -> Pointer
    branch counter_free(c: Pointer)
}

plant c = counter_new(10)
drop(c.address() != 0)      # good
counter_free(c)
```

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `address` | `address(self: Pointer) -> int` | the address, as a number: to print or compare, not to do sums with |
<!-- reference:end -->
