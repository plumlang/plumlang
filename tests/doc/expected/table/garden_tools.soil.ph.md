| Name | Signature | What it does |
|---|---|---|
| `NEUTRAL` | `NEUTRAL: float = 7.0` | The pH of pure water. |
| `reading` | `reading(value: float) -> str` | How acid or alkaline soil with pH `value` is, in words: see `NEUTRAL`. |

### `reading`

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

