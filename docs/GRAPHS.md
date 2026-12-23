# Node graphs: mods without code

A graph is a mod described as boxes and wires. The `graphs` mod reads every
`*.wmlgraph` file in `<WARNO>\wml\graphs\` when the game starts and runs it
through the same [shared decision layer](COMPATIBILITY.md) as C++ mods.

The easiest way to make one is the **Runtime Mod Loader** step in
[WARNO Studio](https://github.com/Samy109/WARNOStudio), a visual editor.
The format is plain text, so you can also write it by hand.

## Using a graph

1. [Build and install](GETTING_STARTED.md) the loader. WARNO Studio users can skip these steps:
   choose **Build & activate**, then start WARNO from Steam.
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
| `rule_take_over` | yes at launch: the game stops ordering this mission's units | experimental |
| `rule_lane` | lane number, -1 for none | one owner; only lanes the game has used |
| `rule_path_cost` | cost of a map square | 10 times the game's value |
| `rule_danger` | danger of a place | 10 times |
| `rule_damage` | damage of a hit, **your units too** | 10 times |
| `rule_block_effect` | yes: do not apply a bonus or penalty | |

**Events** start an execution wire when a [named hook](HOOKS.md) runs. There is
one event for each, called `on_<hook>`. The wire passes through flow nodes
(`branch`, `sequence`, `do_once`, `every_nth`, `cooldown`) into actions (`log`,
`log_text`, `cancel_mission`, `repeat_mission`, `order_units`, and setting variables). Some events run thousands
of times a second: put `every_nth` or `cooldown` first.

Data nodes (facts, constants, maths, conditions, variables) feed both. Variables
are reset at the start of each match.

## Plain nodes

Each of these is a whole thought, with its choices stored as settings.

| Node | Settings | Does |
|---|---|---|
| `if_check` | `what`, `compare`, `value` input | goes on along `true` or `false` |
| `if_mission` | `type` | `true` for that kind of mission |
| `do_flank` | `side`, `width` | attacks from beside the target |
| `simple_more_attacks` | percent | scales how many attacks the computer asks for |
| `simple_wait_for` | units | an attack waits for that many units |
| `simple_ban` | minutes (0 = always), `type` | no missions of that kind |
| `simple_damage` | percent | scales every hit |
| `simple_caution` | percent | scales route cost |
| `simple_command` | yes/no | the game orders no attack unit at all (rarely needed) |

`what` is one of: Enemies nearby, Enemies at the target, Mission health %, Units in the mission,
Minutes into the match, Distance to target, Chance %. `compare` is `more than` or `less than`.
`type` is one of: Any mission, An attack, A defence, An air strike, Artillery, Air reconnaissance,
Supply, Capturing a point. `side` is West, East, South or North; `width` is Narrow, Medium or Wide.
Ready-made forms take only a number (`value`), or nothing:

- questions: `if_enemies_near`, `if_enemies_few`, `if_target_defended`, `if_target_open`,
  `if_health_below`, `if_health_above`, `if_units_below`, `if_units_above`, `if_after_minute`,
  `if_before_minute`, `if_target_far`, `if_target_close` (thousands of map units), `if_chance`,
  `if_have_infantry`, `if_have_armour`, `if_have_helicopters`, `if_enemy_infantry`,
  `if_enemy_armour`, `if_enemy_helicopters`, `if_enemy_planes`
- orders, to the mission's target: `do_attack_target`, `do_rush_target`, `do_careful_advance`,
  `do_move_target`, `do_quick_move`, `do_stop`, `do_smoke_target`, `do_shell_target`,
  `do_smoke_self`, `do_assault_town`, `do_enter_buildings`, `do_unload`, `do_infantry_attack`,
  `do_infantry_buildings`, `do_armour_lead`, `do_armour_shell`, `do_vehicles_attack`,
  `do_helicopters_strike`, `do_command_hold`, `do_supply_hold`
- game rules: `simple_more_defences`, `simple_more_airstrikes`, `simple_more_artillery`,
  `simple_more_recon` (percent), `simple_quiet_start`, `simple_launch_after` (minutes)

An order node holds the units it orders: the game's own orders to them are dropped until they leave
the mission, while its other units carry on. The same order to a mission is sent at most every 15
seconds.

These are new and have not all been tried in a match.

## Missions of your own

- `rule_take_over` hands a mission's units to you at launch.
- `order_units` (setting `order=MoveAndAttack`, inputs `offset_x`, `offset_y`) sends them to the
  mission's target plus the offset. Put a `cooldown` before it: repeating an order restarts it.
- `mission_health` is the average health of the mission's units (-1 if unknown).
- `repeat_mission` starts one more like it.
- `mission_distance` is how far the units are from the target; `enemies_near` and
  `enemies_at_target` count enemies the computer can see within a radius.
- `order_nearest_enemy` sends the units at the closest visible enemy.
- `units_of_kind`, `enemies_of_kind` and `order_kind` work by kind (setting `kind=`): `Infantry`,
  `Armoured`, `Vehicle`, `Helicopter`, `Plane`, `Supply`, `Command`. Kinds are new and unchecked in
  a match.

Orders: `Move`, `QuickMove`, `SmartMove`, `Reverse`, `Stop`, `MoveAndAttack`,
`FastMoveAndAttack`, `SmartMoveAndAttack`, `Attack`, `ShootOnPosition`, `ShootOnPositionSmoke`,
`ShootDefensiveSmoke`, `AssaultDistrict`, `EnterDistrict`, `UnloadAtPosition`.

These nodes are experimental: ordering, positions and sight have each had a test match; not every
node has run in one. Splitting units into groups still needs a [C++ mod](CUSTOM_MISSIONS.md).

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
