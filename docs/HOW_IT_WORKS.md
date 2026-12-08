# How it works

## The loader

`XINPUT9_1_0.dll` sits next to `WARNO.exe`. Windows loads it in place of the system's controller
library; it forwards controller calls to the real one. Before the game's own start-up code runs,
it looks up the game's classes by name, loads the DLLs in `wml\mods\`, and lets each
install its hooks. Each hooked function is found at that moment, by class name or by a byte
pattern, so there are no fixed addresses. No game file is modified.

## The strategic AI

```
Global_Update                          once per AI tick
 ├─ for each AI player: Engine_LateUpdate
 │     conditions, attack paths, artillery, transports
 └─ for each AI player: Engine_Think   (once the match allows it)
       ├─ strategy switch, player requests
       ├─ command zones, coordinated attacks, air strikes, currency
       └─ conditions                   drive unit behaviour trees
```

Each AI player has an **engine** (`TIAStratEngine`) owning a **brain** (`TStrategeIA`) and a set
of managers. The brain reads the strategy sequence (the NDF `TIAGeneralStrategy` data), and its
**generators** top up **missions** (`TMacroAction_*`): corridor attack, objective attack,
defense, artillery, air strike, supply, reconnaissance and so on.

Each mission is a state machine:

| State | Hook asked to advance it |
|---|---|
| Initialize | `Mission_Initialize` |
| Prepare | `Mission_Prepare` |
| RequestUnits | `Mission_BeginProduction` |
| Producing | `Mission_UpdateProduction` |
| ReadyToLaunch | `Mission_Launch` |
| Running | `Mission_UpdateRunning` |
| Finishing | `Mission_OnFinished` |

A running mission often drops back to ReadyToLaunch and launches again, usually with only one or
two units.

Below missions, units are driven by behaviour trees of **actions** (`TActionIA_*`) with
**conditions** (`TCondition_*`) as transitions.

## The battle simulation

`Sim_Tick` is one step of the tactical simulation. It runs, among other things, the detection
scanner, the visibility pass and the queued damage events.

## What is and is not known

- Method names are this project's own, descriptive names. Each hook is marked confirmed, likely
  or tentative in [HOOKS.md](HOOKS.md).
- Most hooks have run in a test skirmish; [WHICH_HOOK.md](WHICH_HOOK.md) lists call counts.
- The scoring inside corridors, the front line and the threat grid is not documented.
- Unit objects are mostly not documented, so most gameplay hooks do not tell you which unit is
  involved. What can be read is a unit's health, position, owner, who can see it and what kind of thing it is;
  not its name. The computer's units can be
  given orders, which is what [custom missions](CUSTOM_MISSIONS.md) are built on.
- The shared decision layer passes offline tests but has not run in a match yet.
