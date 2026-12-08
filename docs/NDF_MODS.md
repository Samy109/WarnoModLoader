# Using the loader with NDF mods

NDF mods change the game's **data**. Loader mods and node graphs change what the game **does**
while it runs. Both can be on at once: enable the NDF mod in WARNO's mod menu as usual and start
the game with the loader.

## Who decides what

| Set by NDF data | Can be changed by a loader mod |
|---|---|
| units, weapons, armour, prices, decks | damage and effects as they are applied |
| the AI's strategy: which missions exist, how many, their phases | how many are wanted, which are allowed, when they launch |
| which units a mission asks for | where those units go, once a mission is taken over |

## What carries over by itself

- Hooks are found in the game program, not in data, so an NDF mod does not break them.
- `unit_kind` reads each unit's parts, armour and weapon ranges as the game loaded them, so new
  and rebalanced units are seen as they are. Thresholds you chose (for example "armoured") may
  need adjusting for a mod that rescales armour or ranges.
- Mission types are matched by class name, which data mods use rather than change.

## Where two mods can fight

An AI overhaul in NDF and an AI mod in the loader both steer the same computer player.

| Conflict | What to do in your loader mod |
|---|---|
| both raise the number of attacks | make `adjust_mission_count` optional, and leave it off |
| your mod takes over missions the NDF mod designed carefully | let the player choose which types you claim, or none |
| both delay launches | make `hold_launch` optional |

Give your mod settings in `wml.ini` for each of these, so a player can keep the NDF mod's design
and add only the behaviour they want.

## Combining several NDF mods

Merging data mods is a separate job: the Combine tab of
[WARNO UltiMod](https://github.com/Samy109/WARNOUltiMod) does it. The loader runs alongside
whatever the game ends up loading.

## Multiplayer

Loader mods are single player only, even when the NDF mod beside them is allowed online. Remove
the loader first.
