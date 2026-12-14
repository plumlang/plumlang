# garden_tools.soil.ph

[garden-tools](index.md)

Soil acidity, on the pH scale.

```plum
seed garden_tools.soil.ph
drop(ph.reading(6.5))
```

```output
slightly acidic
```

## Functions

### reading

```plum
branch reading(value: float) -> str
```

How acid or alkaline soil with pH `value` is, in words: see
`NEUTRAL`.

This example prints something else than its output block says:

```plum
seed garden_tools.soil.ph { reading }
drop(reading(8.0))
```
```output
neutral
```

## Constants

### NEUTRAL

```plum
root NEUTRAL: float = 7.0
```

The pH of pure water.

