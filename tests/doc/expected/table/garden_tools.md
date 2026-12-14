| Name | Signature | What it does |
|---|---|---|
| `DEFAULT_LITRES` | `DEFAULT_LITRES: float = 2.0` | How many litres a pot holds when none is given. |
| `LABEL` | `LABEL: str = "Grown with Plumlang"` | The greeting on every label. |
| `SEASONS` | `SEASONS` | Computed, so its value isn't shown. |
| `Leaf` | `kind Leaf` | A plant, by its kind of leaf. |
| `Leaf.Needle` | `Leaf.Needle` | needles, like a pine |
| `Leaf.Broad` | `Leaf.Broad(width: float)` | broad, like basil |
| `Leaf.Compound` | `Leaf.Compound(leaflets: int, width: float)` |  |
| `Waterable` | `trait Waterable` | Anything that can be watered. |
| `Waterable.water` | `Waterable.water(litres: float)` | Give it `litres` of water. |
| `Waterable.thirst` | `Waterable.thirst() -> float` | How thirsty it is, from 0 to 1. |
| `Pot` | `tree Pot : Waterable` | A pot with a plant in it. |
| `Pot.name` | `Pot.name: str` | What grows in it. |
| `Pot.litres` | `Pot.litres: float = DEFAULT_LITRES` | Litres of soil. |
| `Pot.leaf` | `Pot.leaf: Leaf = Leaf.Broad(2.5)` | The leaf of what grows in it. |
| `Pot.water` | `Pot.water(litres: float)` | Water it: `litres` more, never negative. |
| `Pot.describe` | `Pot.describe() -> str` | A line for the label, like `Basil: 2.0 l, watered 0.5 l`. |
| `TimedPot` | `tree TimedPot : Pot` | A pot that knows when it was last watered. |
| `TimedPot.last` | `TimedPot.last: float? = none` | Seconds since the epoch, or `none` before the first watering. |
| `TimedPot.on_water` | `TimedPot.on_water: ((float) -> none)? = none` | Called after each watering, if set; a `\|` here stays in its table cell. |
| `TimedPot.init` | `TimedPot(name: str, litres: float = DEFAULT_LITRES)` | Make one for `name`, with `litres` of soil. |
| `soil_of` | `soil_of(pot: Pot, value: float) -> str` | The soil reading of a pot, through the `soil` module: see `ph.reading` and `garden_tools.soil.ph.NEUTRAL`. |
| `in_range` | `in_range(value: float, low: float, high: float) -> bool` | Is `value` within `low` to `high`? |
| `pots` | `pots(names: list[str], litres: float = DEFAULT_LITRES) -> list[Pot]` | Pots for a list of names, each with `litres` of soil. |
| `lonely` | `lonely() -> int` |  |
| `unclosed` | `unclosed()` | Broken: this code block is never closed. |

### `Pot`

A pot with a plant in it.

`Pot("Basil")` makes one with `DEFAULT_LITRES` of soil.

### `pots`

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

### `unclosed`

Broken: this code block is never closed.

```plum
drop(1)
```

