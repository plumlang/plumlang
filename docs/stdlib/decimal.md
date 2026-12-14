# decimal

Exact decimal numbers, for money and other amounts that a `float` can't
hold exactly.

```plum
seed decimal { Decimal, Rounding }

plant price = Decimal("19.99")
plant total = price * Decimal("3") + Decimal("0.10")
drop(total)                                  # 60.07
drop(Decimal("0.1") + Decimal("0.2"))        # 0.3 (as floats, 0.30000000000000004)
drop("{total / Decimal("7"):.2}")            # 8.58
drop(Decimal("2.675").quantize(2))           # 2.68
drop(Decimal("2.665").quantize(2))           # 2.66: a tie goes to the even digit
drop(Decimal("2.665").quantize(2, Rounding.HalfUp))  # 2.67
drop(Decimal("12.30").to_units(2))           # 1230 cents
```

A text amount in cents, which took a ledger program 25 lines of
splitting and checking, is one line, with `none` for text that isn't an
amount of at most two places:

```plum
seed decimal { Decimal }

branch to_cents(text: str) -> int? => try Decimal(text.trim()).to_units(2)

drop(to_cents("12.30"), to_cents("7"), to_cents("1.234"), to_cents("abc"))  # 1230 700 none none
```

`decimal.from_units(1230, 2)` gives `12.30` back.

## Numbers and their places

A `Decimal` is a number of digits and the count of them after the
point, its places: `Decimal("12.30")` is 1230 with two places, so it
prints `12.30` and `places()` is 2. `Decimal(text)` reads a sign,
digits with an optional point (`.5` and `5.` too), `_` between digits,
and an optional exponent: `"1e3"` is `1000`, `"1.5E-3"` is `0.0015`.
Nothing else may be in the text, not even spaces; text that isn't a
number is a `ParseError`. There is no negative zero, no infinity and no
NaN. `decimal.parse(text)` is the same as `Decimal(text)`, and
`decimal.of(n)` makes one of an `int`.

A `Decimal` is a value like an `int`: it never changes, and every
operation gives a new one. It is a tree (spec section 8.5), so the
operators work on it through its methods:

| Operator | Method | Places of the result |
|---|---|---|
| `a + b`, `a - b` | `plus`, `minus` | exact: the more places of the two |
| `a * b` | `times` | exact: the places of both added up |
| `a / b` | `divided_by` | 28 significant digits, half-even; fewer when the quotient is exact |
| `-a` | `negate` | the same |
| `a == b`, `a != b` | `equals` | by value: `1.0 == 1.00` |
| `a < b`, `a <= b`, `a > b`, `a >= b` | `compare` | |
| `"{a}"`, `drop(a)`, `str(a)` | `to_str` | as it is: `12.30` |
| `"{a:.2}"` | `to_str_precision` | rounded half-even to 2 places |

So a list of decimals can be `sort()`ed, and `+=` adds to a total. Both
sides of an operator must be `Decimal`s: write `price * Decimal("3")`
or `price * decimal.of(n)`, not `price * 3` (#317).

## Division

`a / b` keeps 28 significant digits (`decimal.DIVISION_DIGITS`, the
default of Python's `decimal`), rounding half-even:
`Decimal("1") / Decimal("3")` is `0.3333333333333333333333333333`. The
digits of the whole part are never rounded away. A quotient that comes
out exact keeps only the places it needs, but at least `a`'s less
`b`'s: `Decimal("12.30") / Decimal("2")` is `6.15`, and
`Decimal("10") / Decimal("4")` is `2.5`.

For money, divide to the places you want: `a.div(b, 2)` is `a / b`
rounded to two places, half-even unless a `Rounding` is given.
Dividing by zero is a `ZeroDivisionError`.

## Rounding

`quantize(places)` rounds a number to that many places (or adds zeros
to reach them), half-even by default. The modes:

| `Rounding.` | Goes | 2.665 | -2.665 | 2.661 |
|---|---|---|---|---|
| `HalfEven` | to the nearest; a tie to the even digit (banker's rounding) | 2.66 | -2.66 | 2.66 |
| `HalfUp` | to the nearest; a tie away from zero | 2.67 | -2.67 | 2.66 |
| `Down` | toward zero | 2.66 | -2.66 | 2.66 |
| `Up` | away from zero | 2.67 | -2.67 | 2.67 |

`"{x:.2}"` rounds half-even as `quantize(2)` does; the width and the
alignment then apply, `"{x:>10.2}"`. A format type (`"{x:.2f}"`) is for
`int` and `float` only.

## Converting

| | |
|---|---|
| `to_units(places)` | the number in units of 10^-places, exactly: `Decimal("12.30").to_units(2)` is 1230; a `ValueError` if it has more places that aren't zero, or doesn't fit an `int` |
| `decimal.from_units(units, places)` | back: `decimal.from_units(1230, 2)` is `12.30` |
| `to_int()` | the whole part, toward zero, like `int(3.9)`; a `ValueError` past `int`'s range |
| `to_float()` | the nearest `float` |
| `abs()`, `sign()`, `places()` | the number without its sign; -1, 0 or 1; its places |

A number has at most 10,000 digits, and at most 10,000 places; past
that is a `ValueError`. + - and * are exact up to that size, so add up
amounts with them and round once, at the end.

The module is written in Plumlang (`src/stdlib/plum/decimal.plum`) on
arithmetic in C (`src/stdlib/decimal.c`), and works the same in the
WebAssembly build.

## Errors

| Error | When |
|---|---|
| `ParseError` | `Decimal(text)` of text that isn't a number |
| `ValueError` | more than 10,000 digits or places; places below 0 for `div`, `quantize`, `to_units` or `from_units`; `to_units` of a number with more places, or outside `int`'s range; `to_int` outside `int`'s range |
| `ZeroDivisionError` | `/` or `div` by zero |

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `DIVISION_DIGITS` | `DIVISION_DIGITS: int = 28` | the significant digits a / b keeps, as Python's decimal does by default |
| `Rounding` | `kind Rounding` | how to round away digits: to the nearest (a tie to the even digit, or away from zero), toward zero, or away from zero |
| `Rounding.HalfEven` | `Rounding.HalfEven` | To the nearest; a tie to the even digit: 2.5 to 2, 3.5 to 4 (banker's rounding). |
| `Rounding.HalfUp` | `Rounding.HalfUp` | To the nearest; a tie away from zero: 2.5 to 3, -2.5 to -3. |
| `Rounding.Down` | `Rounding.Down` | Toward zero: 2.99 to 2, -2.99 to -2. |
| `Rounding.Up` | `Rounding.Up` | Away from zero: 2.01 to 3, -2.01 to -3. |
| `Decimal` | `tree Decimal` | An exact decimal number: Decimal("12.30"). |
| `Decimal.init` | `Decimal(text: str)` | a sign, digits with an optional point (`_` between digits), and an optional exponent: "12.30", "-0.5", "1e3" |
| `Decimal.plus` | `Decimal.plus(other: Decimal) -> Decimal` | a + b, exact, with the places of the one with more |
| `Decimal.minus` | `Decimal.minus(other: Decimal) -> Decimal` | a - b, exact |
| `Decimal.times` | `Decimal.times(other: Decimal) -> Decimal` | a * b, exact, with the places of both added up |
| `Decimal.divided_by` | `Decimal.divided_by(other: Decimal) -> Decimal` | a / b to DIVISION_DIGITS significant digits, half-even; an exact quotient keeps only the places it needs |
| `Decimal.negate` | `Decimal.negate() -> Decimal` | -a |
| `Decimal.equals` | `Decimal.equals(other: Decimal) -> bool` | a == b: the same number, whatever the places (1.0 == 1.00) |
| `Decimal.compare` | `Decimal.compare(other: Decimal) -> int` | a < b, a <= b, a > b, a >= b: -1, 0 or 1 |
| `Decimal.to_str` | `Decimal.to_str() -> str` | the number with its places, as drop and "{x}" print it: "12.30" |
| `Decimal.to_str_precision` | `Decimal.to_str_precision(precision: int) -> str` | "{x:.2}": the number rounded half-even to that many places |
| `Decimal.div` | `Decimal.div(other: Decimal, places: int, mode: Rounding = Rounding.HalfEven) -> Decimal` | a / b rounded to places places |
| `Decimal.quantize` | `Decimal.quantize(places: int, mode: Rounding = Rounding.HalfEven) -> Decimal` | the number rounded, or padded with zeros, to places places: Decimal("2.675").quantize(2) is 2.68 |
| `Decimal.abs` | `Decimal.abs() -> Decimal` | the number without its sign |
| `Decimal.sign` | `Decimal.sign() -> int` | -1, 0 or 1 |
| `Decimal.places` | `Decimal.places() -> int` | how many digits it has after the point: 2 for 12.30 |
| `Decimal.to_units` | `Decimal.to_units(places: int) -> int` | the number in units of 10^-places, exactly: Decimal("12.30").to_units(2) is 1230 |
| `Decimal.to_int` | `Decimal.to_int() -> int` | the whole part, toward zero: 12 for 12.99, -12 for -12.99 |
| `Decimal.to_float` | `Decimal.to_float() -> float` | the nearest float |
| `parse` | `parse(text: str) -> Decimal` | text as a Decimal, the same as Decimal(text) |
| `of` | `of(value: int) -> Decimal` | an int as a Decimal with no places |
| `from_units` | `from_units(units: int, places: int) -> Decimal` | units of 10^-places as a Decimal: decimal.from_units(1230, 2) is 12.30 |
<!-- reference:end -->
