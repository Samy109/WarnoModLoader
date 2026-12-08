# Configuration

Settings are in `<WARNO>\wml\wml.ini`, read when the game starts. Installing again keeps your
file; delete it to get the defaults back.

## `[loader]`

| Key | Shipped value | Meaning |
|---|---|---|
| `enabled` | 1 | 0 or missing: the loader does nothing |
| `order` | empty | mods to apply first, e.g. `order=my_mod,other_mod`; the rest follow alphabetically |
| `max_extra_missions` | 3 | how many missions above the strategy's number mods may ask for |
| `max_hold` | 600 | after this many refusals in a row, a held mission goes anyway |

## One section per mod

The section is named after the DLL without `.dll`. `enabled=0` stops the loader from loading
that mod. A mod with no section is loaded, though the mod itself may default to off.

| Section | Key | Shipped value | Meaning |
|---|---|---|---|
| `hello` | `enabled` | 1 | proves the loader runs |
| `mission_log` | `enabled` | 1 | log AI missions and their states |
| `tracer` | `enabled` | 0 | count calls to every named hook |
| | `first_calls` | 3 | how many first calls of each hook to log |
| | `summary_seconds` | 30 | how often to log totals |
| `probe` | `enabled` | 0 | count calls to any classes ([how](HOOK_ANYTHING.md)) |
| | `pattern` | empty | class name pattern, `*` is a wildcard |
| | `slot` | -1 | one method slot, or -1 for all |
| `pincer` | `enabled` | 0 | the [custom mission](CUSTOM_MISSIONS.md) example |
| | `spread`, `flank_seconds`, `mission_seconds` | 30000, 45, 240 | its shape and timing |
| `example_ai` | `enabled` | 0 | change how the AI attacks |
| | `attack_percent` | 150 | attacks wanted, as a percentage of normal |
| | `min_attack_units` | 6 | a new attack waits for this many units |
| `graphs` | `enabled` | 1 (no section needed) | run the [node graphs](GRAPHS.md) in `wml\graphs\` |

## Folder layout in the game

```
WARNO\
  XINPUT9_1_0.dll      the loader (present only while installed)
  wml\
    wml.ini            settings
    wml.log            written at each start
    installed.txt      marks that the loader was put there by this project
    session.txt        marks that it is only there for the current play session
    mods\*.dll         code mods
    graphs\*.wmlgraph  node graphs
```
