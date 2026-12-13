# map

The methods of maps, `map[K, V]`. They need no `seed`:

```plum
plant ages = {"Ada": 36, "Alan": 41}
drop(ages.get("Ada") ?? 0, ages.get("Bob") ?? 0)    # 36 0
drop(ages.remove("Alan"), ages.remove("Bob"))      # 41 none
drop(ages.keys(), ages.values())                   # ["Ada"] [36]
```

`m[k]` reads a key and throws a `KeyError` if it is missing; `get` gives
`V?` instead. `m[k] = v` adds or replaces a key, and `k in m` tests one.
Keys keep the order they were added in, which is the order of `keys`,
`values` and `for k, v in m`.

`remove` and `clear` change the map in place. `remove` gives the value it
removed, or `none` if the key wasn't there.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `get` | `get(self: map[K, V], key: K) -> V?` | the value of key, or none if it's missing (m[key] throws a KeyError) |
| `remove` | `remove(self: map[K, V], key: K) -> V?` | remove key and give its value, or none if it wasn't there |
| `keys` | `keys(self: map[K, V]) -> list[K]` | the keys, in the order they were added |
| `values` | `values(self: map[K, V]) -> list[V]` | the values, in the order of their keys |
| `clear` | `clear(self: map[K, V])` | remove every key (in place) |
<!-- reference:end -->
