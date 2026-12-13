# random

Random numbers, picks and shuffles, and secure random numbers for
secrets.

```plum
seed random

drop(random.int(1, 6))                   # a die roll: 1 to 6
drop(random.float())                     # 0 up to, not including, 1
drop(random.float(-1, 1))                # -1 up to 1

plant names = ["Ada", "Bo", "Cy"]
drop(random.choice(names))               # one of them
drop(random.shuffled(names))             # all three, in a random order
drop(random.sample(names, 2))            # two different ones

random.set_seed(42)                      # from here on, every run is the same
```

`choice`, `shuffled` and `sample` work on a list of anything and give
the list's own type back: `random.choice(names)` is a `str`,
`random.shuffled([1, 2])` a `list[int]`. `shuffled` makes a new list (like
`sorted()`), since a function can't change the list it is given.

## The program's generator

`int`, `float`, `choice`, `shuffled` and `sample` use the program's
random numbers, the same ones `math.random` and `math.random_int` use.
They start from a seed the operating system picks, so runs differ, and
`random.set_seed(n)` (or `math.seed_random(n)`) restarts them from `n`, so
a run repeats exactly, on every platform: good for tests, simulations
and games. The generator is xoshiro256\*\*, seeded through splitmix64.
Anyone who sees enough of its output can work out what comes next, so it
is not for secrets.

## Secure random numbers

`secure_int`, `secure_choice` and `secure_bytes` take their bits from the
system's secure source (through the crypto library that `uuid` and TLS
use), which `set_seed` never touches. Use them for passwords, tokens,
keys and anything else someone shouldn't guess:

```plum
seed random

plant letters = "abcdefghijkmnpqrstuvwxyz23456789".chars()
plant password = ""
for i in 0..16 {
    password += random.secure_choice(letters)
}
drop(len(password))                      # 16
plant token = random.secure_bytes(16).map((b) => "{b:0>2x}").join("")
drop(len(token))                         # 32 hex digits: 128 bits
```

Every value is equally likely: ranges that don't divide 2^64 evenly draw
again rather than favour the low numbers.

## Errors

- `ValueError`: `int`, `secure_int` or `float` with `low` above `high`;
  `float` with an infinite or `NAN` end; `sample` of more items than the
  list has, or fewer than 0; `secure_bytes` of fewer than 0 or more than
  1048576 bytes; the secure source failing.
- `IndexError`: `choice` or `secure_choice` of an empty list.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `set_seed` | `set_seed(value: int)` | restart the program's random numbers from value, so a run repeats (as math.seed_random) |
| `int` | `int(low: int, high: int) -> int` | a random int from low to high, both included |
| `float` | `float(low: float = 0.0, high: float = 1.0) -> float` | a random float from low up to, not including, high |
| `choice` | `choice(items: list[T]) -> T` | one item of the list, picked at random |
| `shuffled` | `shuffled(items: list[T]) -> list[T]` | a copy of the list in random order; every order equally likely |
| `sample` | `sample(items: list[T], count: int) -> list[T]` | count items from different places in the list, in random order |
| `secure_int` | `secure_int(low: int, high: int) -> int` | a random int from low to high from the system's secure source, for secrets |
| `secure_choice` | `secure_choice(items: list[T]) -> T` | one item of the list, picked by the system's secure source |
| `secure_bytes` | `secure_bytes(count: int) -> list[byte]` | count random bytes from the system's secure source, for keys and tokens |
<!-- reference:end -->
