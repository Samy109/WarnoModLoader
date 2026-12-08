# How mods avoid colliding

## The problem

A hook wraps a game function. With plain wrapping, several mods form a chain in an order nobody
chose: one that skips the original silently disables the others, two "+50%" mods become +125%,
and a mod can change the game's lists while the game is walking them.

## The design

**The loader owns the shared hooks and calls the game itself.** A mod does not wrap the function;
it states what it wants.

| A mod wants to | With several mods | Used for |
|---|---|---|
| **watch** | all are told; none can change anything | logging, statistics |
| **adjust** a value | applied one after another in load order, within limits | counts, damage, danger, path cost |
| **veto** | any one "no" holds or blocks | launch, planning, mission type, phase change, unit effect |
| **replace** a choice | one mod only; a second is refused and both are named | corridor |

Each decision allows exactly one of these.

| Decision | Kind | Limit the loader enforces |
|---|---|---|
| mission count | adjust | at most `max_extra_missions` above the strategy's number, never below 0 |
| damage | adjust | 0 to 10 times the game's value |
| danger, path cost | adjust | 0 to 10 times the game's value (or 10, if larger) |
| launch, prepare | veto | ignored after `max_hold` refusals in a row, so nothing freezes |
| mission type, phase change | veto | - |
| unit effect | veto | the matching removal is skipped too, so the pair stays consistent |
| corridor | replace | only lanes the game itself has used, or none |

[Custom missions](CUSTOM_MISSIONS.md) follow the replace rule per mission: the first registered
type that claims one keeps it, and load order decides which is first. `create_mission` is limited
to 50 per match.

`max_extra_missions` and `max_hold` are in `[loader]` in `wml.ini`.

## Load order

Mods load alphabetically, unless named in `wml.ini`:

```ini
[loader]
order=my_mod,other_mod
```

Order decides the sequence of adjustments and who wins a `replace`. The log says who shares what:

```
decision 'mission count': my_mod, other_mod  (shared, applied in this order)
conflict: other_mod wants to decide 'corridor' but my_mod already does, so other_mod is refused
```

## Doing things safely

Changing the game's state from inside a hook can pull a list out from under the game. Use the
queued actions, which run after the AI finishes its update:

```cpp
wml::cancel_mission(api, mission, "not enough units");   // checks the mission still exists
api->defer(MyAction, my_data);
```

## When a mod misbehaves

A shared callback that crashes switches that mod's shared callbacks off; the game and other mods
continue. Memory the mod already damaged stays damaged, so treat the log message as serious.

## Raw hooks

`wml::ai::Hook<>` and the signature-free hooks are still there for what the shared layer does not
cover. They are **unsafe** in the collision sense: a raw hook that skips the original removes
that behaviour for everyone. They sit underneath the shared layer, so watchers and adjusters are
still consulted, and the log warns when a raw hook and a shared one meet.

## What this cannot solve

- Two mods that want opposite things will still disagree, though predictably and visibly.
- A mod that writes straight into game memory cannot be refereed.
