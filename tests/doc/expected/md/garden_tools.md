# garden_tools

[garden-tools](index.md)

Pots, plants and the soil they grow in.

Start with a `Pot`, give it a `Plant`, and `Pot.water` it:

```plum
seed garden_tools
plant pot = garden_tools.Pot("Basil")
pot.water(0.5)
drop(pot.describe())
```

```output
Basil: 2.0 l, watered 0.5 l
```

## Safety

Doc comments are *Markdown*, kept **safe**: &lt;script>alert(1)&lt;/script>
stays text, a [javascript link](javascript:alert(1)) loses its address
and a [good link](https://plum.elixpo.com/) keeps it. See
<https://github.com/plumlang/plumlang> and `ph.reading` in `soil`.

- one item
- two items, with `code`

1. first
2. second

> A quote.

## Types

### Leaf

```plum
kind Leaf
```

A plant, by its kind of leaf.

#### Leaf.Needle

```plum
Needle
```

needles, like a pine

#### Leaf.Broad

```plum
Broad(width: float)
```

broad, like basil

#### Leaf.Compound

```plum
Compound(leaflets: int, width: float)
```

### Waterable

```plum
trait Waterable
```

Anything that can be watered.

#### Waterable.water

```plum
branch water(litres: float)
```

Give it `litres` of water.

#### Waterable.thirst

```plum
branch thirst() -> float
```

How thirsty it is, from 0 to 1.

### Pot

```plum
tree Pot : Waterable
```

A pot with a plant in it.

`Pot("Basil")` makes one with `DEFAULT_LITRES` of soil.

#### Pot.name

```plum
name: str
```

What grows in it.

#### Pot.litres

```plum
litres: float = DEFAULT_LITRES
```

Litres of soil.

#### Pot.leaf

```plum
leaf: Leaf = Leaf.Broad(2.5)
```

The leaf of what grows in it.

#### Pot.water

```plum
branch water(litres: float)
```

Water it: `litres` more, never negative.

#### Pot.describe

```plum
branch describe() -> str
```

A line for the label, like `Basil: 2.0 l, watered 0.5 l`.

### TimedPot

```plum
tree TimedPot : Pot
```

A pot that knows when it was last watered.

#### TimedPot.last

```plum
last: float? = none
```

Seconds since the epoch, or `none` before the first watering.

#### TimedPot.on_water

```plum
on_water: ((float) -> none)? = none
```

Called after each watering, if set; a `|` here stays in its table cell.

#### TimedPot.init

```plum
TimedPot(name: str, litres: float = DEFAULT_LITRES)
```

Make one for `name`, with `litres` of soil.

## Functions

### soil_of

```plum
branch soil_of(pot: Pot, value: float) -> str
```

The soil reading of a pot, through the `soil` module: see
`ph.reading` and `garden_tools.soil.ph.NEUTRAL`.

### in_range

```plum
branch in_range(value: float, low: float, high: float) -> bool
```

Is `value` within `low` to `high`?

### pots

```plum
branch pots(names: list[str], litres: float = DEFAULT_LITRES) -> list[Pot]
```

Pots for a list of names, each with `litres` of soil.

```plum no_run
seed garden_tools
while good {
    drop(garden_tools.pots(["Mint"], 1.0))
}
```

```plum ignore
this is not Plumlang, so it is skipped
```

### lonely

```plum
branch lonely() -> int
```

### unclosed

```plum
branch unclosed()
```

Broken: this code block is never closed.

```plum
drop(1)
```

## Constants

### DEFAULT_LITRES

```plum
root DEFAULT_LITRES: float = 2.0
```

How many litres a pot holds when none is given.

### LABEL

```plum
root LABEL: str = "Grown with Plumlang"
```

The greeting on every label.

### SEASONS

```plum
root SEASONS
```

Computed, so its value isn't shown.

