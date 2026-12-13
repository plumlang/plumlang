# stats

Averages, spread and percentiles of a list of numbers: a `list[int]` or a
`list[float]`.

```plum
seed stats

plant ages = [30, 41, 25, 41]
drop(stats.mean(ages))             # 34.25
drop(stats.median(ages))           # 35.5
drop(stats.mode(ages))             # 41
drop(stats.stdev(ages))            # 8.05708797684788
drop(stats.percentile(ages, 90))   # 41.0
drop(stats.min(ages), stats.max(ages))  # 25 41
```

- `mean`, `median`, the variances, the standard deviations and
  `percentile` give a `float`. `mode`, `min` and `max` give one of the
  values, so an `int` for a `list[int]` and a `float` for a `list[float]`.
- `variance` and `stdev` are of a *sample*: they divide by the count less
  one, so at least two values are needed. `pvariance` and `pstdev` are of
  the whole *population*, dividing by the count. The names are Python's.
- `percentile(values, p)` is the value `p` percent of the way up the
  sorted values, `p` from 0 to 100, interpolated between the two values
  either side (numpy's default, Excel's `PERCENTILE.INC`): `percentile(xs,
  50)` is the median, 0 the smallest value and 100 the largest.
- `mode` gives the first in the list of equally common values:
  `stats.mode([1, 2, 2, 1])` is `1`.
- The lists' own `sum()`, `min()` and `max()` give `none` (or 0) for an
  empty list; `stats.min` and `stats.max` throw instead, like the rest of
  this module.

## Empty lists, NAN and infinity

An empty list is a `ValueError` for every function, since no number is
the honest answer; check `len(values) > 0` first, or catch it. A sample
variance (`variance`, `stdev`) needs two values.

A `NAN` among the values makes the result `NAN` (`mode` excepted, which
never counts a `NAN` as common), so a missing reading doesn't go unseen.
An infinity gives what arithmetic gives: the mean of `[1.0, INF]` is
`inf`, of `[INF, -INF]` `nan`.

## Accuracy

The functions work on the values as floats, so an `int` above 2^53
(9,007,199,254,740,992) loses its last digits, as `float(x)` does.

- The mean is a compensated sum divided by the count, so
  `stats.mean([1e16, 1.0, -1e16])` is `0.3333333333333333`, not 0. Values
  whose sum would overflow, like `[1e308, 1e308]`, are averaged with a
  running mean instead, which stays in range.
- The variance subtracts the mean first and corrects for the rounding of
  that mean (the two-pass formula of Chan, Golub and LeVeque), so a large
  offset doesn't eat the digits: the variance of
  `[1e9 + 4, 1e9 + 7, 1e9 + 13, 1e9 + 16]` is exactly 30.0, as for
  `[4, 7, 13, 16]`. The one-pass sum of squares gets it badly wrong.

## Errors

- `ValueError`: an empty list (`stats.mean: the list is empty`); `variance`
  or `stdev` of one value; a `percentile` below 0, above 100, or `NAN`.
- A list of anything but numbers is a compile error:
  `'values' expects a list of numbers, found list[str]`.

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `mean` | `mean(values: list[num]) -> float` | the average: the sum divided by the count |
| `median` | `median(values: list[num]) -> float` | the middle value once sorted; for an even count, halfway between the middle two |
| `mode` | `mode(values: list[num]) -> num` | the most common value; of equally common ones, the first in the list |
| `variance` | `variance(values: list[num]) -> float` | the sample variance (dividing by count - 1); at least two values |
| `pvariance` | `pvariance(values: list[num]) -> float` | the population variance (dividing by count) |
| `stdev` | `stdev(values: list[num]) -> float` | the sample standard deviation, the square root of variance; at least two values |
| `pstdev` | `pstdev(values: list[num]) -> float` | the population standard deviation, the square root of pvariance |
| `percentile` | `percentile(values: list[num], p: float) -> float` | the value p percent of the way up the sorted values (0 to 100), interpolated between neighbours |
| `min` | `min(values: list[num]) -> num` | the smallest value |
| `max` | `max(values: list[num]) -> num` | the largest value |
<!-- reference:end -->
