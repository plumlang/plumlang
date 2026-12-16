# bigint

Integers of any size, for cryptography, combinatorics and exact maths
past the 64 bits of `int`.

```plum
seed bigint

plant f = bigint.of(1)
for i in 1..=30 {
    f *= bigint.of(i)
}
drop(f)                                    # 265252859812191058636308480000000

plant big = bigint.parse("123456789012345678901234567890")
drop(big * big + bigint.of(1))             # 15241578753238836750495351562536198787501905199875019052101
drop(big.divmod(bigint.of(97)))            # (1272750402189130710322005854, 52)
drop(bigint.of(2).pow(100).to_base(16))    # 10000000000000000000000000
drop(bigint.of(4).mod_pow(bigint.of(13), bigint.of(497)))  # 445
```

A `BigInt` is a value like an `int`: it never changes, and every
operation gives a new one. It is a tree (spec section 8.5), so the
operators work on it through its methods:

| Operator | Method |
|---|---|
| `a + b`, `a - b`, `a * b`, `-a` | `plus`, `minus`, `times`, `negate` |
| `a == b`, `a != b` | `equals`: the same number |
| `a < b`, `a <= b`, `a > b`, `a >= b` | `compare` |
| `"{a}"`, `drop(a)`, `str(a)` | `to_str`: decimal digits |

So a list of `BigInt`s can be `sort()`ed and has a `min()` and `max()`,
and `+=` and `*=` work. Both sides of an operator must be `BigInt`s.

## BigInt and int

A `BigInt` and an `int` never mix by themselves: `big + 1` is a compile
error (E0403). Convert on purpose:

- `bigint.of(n)` makes a `BigInt` of an `int`.
- `b.to_int()` gives the `int` back, and throws a `ValueError` when the
  number is outside `int`'s range, -2^63 to 2^63 - 1, rather than giving
  a wrong number.

`int` itself stays 64 bits, with an error on overflow (spec 3.1).

## Division

`/` is left out: for `int` it always gives a `float`, which a `BigInt`
can't hold. Division is by method, rounding down as `//` and `%` do for
ints, so the remainder has the divisor's sign:

| | |
|---|---|
| `a.div(b)` | the quotient, rounded down: `-7` by `2` is `-4` |
| `a.mod(b)` | the remainder: `-7` by `2` is `1`, `7` by `-2` is `-1` |
| `a.divmod(b)` | both, as a tuple: `plant (q, r) = a.divmod(b)` |

Dividing by zero is a `ZeroDivisionError`, as for ints.

## Text

`bigint.parse(text, base)` reads an optional `+` or `-` and then digits
in a base from 2 to 36 (10 by default), letters `a` to `z` in either case
past 9, with `_` allowed between digits: `"-1_000_000"`, `"ff"` in base
16. Nothing else may be in the text, not even spaces; trim it first.
`b.to_base(base)` writes small letters, and a `-` for a negative number.
A base that is a power of two reads and writes in linear time; other
bases take time that grows with the square of the length, as in most
languages (a 10,000-digit number is fast, a million digits slow).

## Size and speed

A `BigInt` can have up to 33,554,432 bits (about 10 million digits); a
result larger than that is a `ValueError`. Multiplication is schoolbook
for small numbers and Karatsuba once both are past 40 limbs of 32 bits
(about 380 digits); division is Knuth's long division. `mod_pow` squares
and reduces bit by bit, so `a.mod_pow(e, m)` never makes `a ** e`.

The module is written in Plumlang (`src/stdlib/plum/bigint.plum`) on
arithmetic in C (`src/stdlib/bigint.c`), and works the same in the
WebAssembly build.

## Errors

| Error | When |
|---|---|
| `ParseError` | `bigint.parse` of text that isn't an integer in the base |
| `ValueError` | a base outside 2 to 36; `pow` with a negative exponent; `mod_pow` with a negative exponent or a modulus below 1; `to_int` outside int's range; a result past the largest `BigInt` |
| `ZeroDivisionError` | `div`, `mod` or `divmod` by zero |

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `BigInt` | `tree BigInt` | An integer of any size. Make one with `bigint.of` or `bigint.parse`. |
| `BigInt.plus` | `BigInt.plus(other: BigInt) -> BigInt` | a + b |
| `BigInt.minus` | `BigInt.minus(other: BigInt) -> BigInt` | a - b |
| `BigInt.times` | `BigInt.times(other: BigInt) -> BigInt` | a * b |
| `BigInt.negate` | `BigInt.negate() -> BigInt` | -a |
| `BigInt.equals` | `BigInt.equals(other: BigInt) -> bool` | a == b: the same number |
| `BigInt.compare` | `BigInt.compare(other: BigInt) -> int` | a < b, a <= b, a > b, a >= b: -1, 0 or 1 |
| `BigInt.to_str` | `BigInt.to_str() -> str` | the number in decimal, as drop and "{n}" print it |
| `BigInt.div` | `BigInt.div(other: BigInt) -> BigInt` | the quotient, rounded down as // rounds ints; a ZeroDivisionError for 0 |
| `BigInt.mod` | `BigInt.mod(other: BigInt) -> BigInt` | the remainder, with the sign of other as % gives it for ints |
| `BigInt.divmod` | `BigInt.divmod(other: BigInt) -> (BigInt, BigInt)` | the quotient and the remainder at once: (a.div(b), a.mod(b)) |
| `BigInt.pow` | `BigInt.pow(exponent: int) -> BigInt` | the number to the power exponent, 0 or more |
| `BigInt.mod_pow` | `BigInt.mod_pow(exponent: BigInt, modulus: BigInt) -> BigInt` | self.pow(exponent).mod(modulus) without the power in between; modulus 1 or more |
| `BigInt.gcd` | `BigInt.gcd(other: BigInt) -> BigInt` | the greatest common divisor, never negative; gcd of 0 and 0 is 0 |
| `BigInt.abs` | `BigInt.abs() -> BigInt` | the number without its sign |
| `BigInt.sign` | `BigInt.sign() -> int` | -1, 0 or 1 |
| `BigInt.bit_length` | `BigInt.bit_length() -> int` | how many bits the number takes without its sign: 0 for 0, 8 for 255 |
| `BigInt.to_int` | `BigInt.to_int() -> int` | the number as an int; a ValueError if it is outside -2^63 to 2^63 - 1 |
| `BigInt.to_base` | `BigInt.to_base(base: int) -> str` | the number as text in a base from 2 to 36, with small letters past 9 |
| `of` | `of(value: int) -> BigInt` | an int as a BigInt |
| `parse` | `parse(text: str, base: int = 10) -> BigInt` | text in a base from 2 to 36 as a BigInt: a sign, then digits, `_` between them |
<!-- reference:end -->
