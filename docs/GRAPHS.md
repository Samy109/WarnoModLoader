# Node graphs: mods without code

A graph is a mod described as boxes and wires. The `graphs` mod reads every
`*.wmlgraph` file in `<WARNO>\wml\graphs\` when the game starts and runs it
through the same [shared decision layer](COMPATIBILITY.md) as C++ mods.

The easiest way to make one is the **Nodes** workspace in
[WARNO UltiMod](https://github.com/Samy109/WARNOUltiMod), a visual editor.
The format is plain text, so you can also write it by hand.

## Using a graph

1. [Build and install](GETTING_STARTED.md) the loader (UltiMod users: press **Play with mods**
   and skip these steps).
2. Put your `.wmlgraph` file in `<WARNO>\wml\graphs\`.
3. Start the game with `Play with mods.bat`.
4. In `<WARNO>\wml\wml.log`, check that nothing was reported about your file.

## The two ways a graph acts

**Rules** answer a question the game asks. Each has one input and no execution
wire.

| Rule | Input | Limit |
|---|---|---|
| `rule_mission_count` | number wanted | at most 3 above the plan |
| `rule_hold_launch` | yes: wait before launching | launches after many refusals |
| `rule_hold_planning` | yes: wait before choosing a target | same |
| `rule_block_mission` | yes: create no mission of this type | |
| `rule_block_phase` | yes: stay in this strategy phase | |
| `rule_lane` | lane number, -1 for none | one owner; only lanes the game has used |
| `rule_path_cost` | cost of a map square | 10 times the game's value |
| `rule_danger` | danger of a place | 10 times |
| `rule_damage` | damage of a hit, **your units too** | 10 times |
| `rule_block_effect` | yes: do not apply a bonus or penalty | |

**Events** start an execution wire when a [named hook](HOOKS.md) runs. There is
one event for each, called `on_<hook>`. The wire passes through flow nodes
(`branch`, `sequence`, `do_once`, `every_nth`, `cooldown`) into actions (`log`,
`log_text`, `cancel_mission`, and setting variables). Some events run thousands
of times a second: put `every_nth` or `cooldown` first.

Data nodes (facts, constants, maths, conditions, variables) feed both. Variables
are reset at the start of each match.

## What graphs cannot do

[Custom missions](CUSTOM_MISSIONS.md), unit orders, unit health and starting missions need a C++
mod.

## File format

UTF-8, one statement per line:

```
wmlgraph 1
name <text>
node <id> <type> [key=value ...]     ids are numbers from 1
link <from id> <output> <to id> <input>
```

An execution wire uses the input name `exec`. A value node's output is called
`out`. Write values containing spaces `"like this"`.

This one makes the computer plan 50% more attacks:

```
wmlgraph 1
name "More attacks"
node 1 mission_type
node 2 text_contains part=Attack
node 3 current
node 4 multiply b=1.5
node 5 pick
node 6 rule_mission_count
link 1 out 2 text
link 3 out 4 a
link 2 out 5 if
link 4 out 5 then
link 3 out 5 else
link 5 out 6 value
```

## When something is wrong

A graph with a mistake (unknown node, wrong type, a loop, a fact its rule does
not offer) is skipped as a whole. `<WARNO>\wml\wml.log` names the file and the
reason. Other graphs and mods still load.

To check files without starting the game, after `build.ps1`:

```powershell
.\dist\tests\wml_tests.exe --graph .\my.wmlgraph
```

## Adding to the language

`mods/graphs/graph.h` is the parser, checker and interpreter. The event nodes in
`events.inc` and `events.tsv` are generated from the hook list by
`python tools/gen_events.py .`; run it after changing a named hook.
