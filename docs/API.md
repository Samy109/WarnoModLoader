# API reference

| Header | Use |
|---|---|
| `wml/wml.hpp` | start here: shared decisions and watching, in C++ |
| `wml/wml_ai.h` | game object wrappers and raw typed hooks (included by `wml.hpp`) |
| `wml/wml_api.h` | the C interface underneath; the full contract |
| `wml/wml_slots.h` | method slot numbers for signature-free hooks |

A mod is a 64-bit DLL that exports one function, called once before the game starts. Return 1
for success, 0 if something you needed was refused.

```cpp
WML_EXPORT int WmlModInit(const WmlApi* api);
```

## `wml.hpp`

Register only inside `WmlModInit`. Each returns `false` if refused. Pass plain functions, or
captureless lambdas with a leading `+`.

| Function | Callback | Notes |
|---|---|---|
| `wml::watch<Hook>` | `void(arguments)` | before the game's function |
| `wml::watch_after<Hook>` | `void(result, arguments)` | no `result` if the hook returns nothing |
| `wml::adjust_mission_count` | `float(const Info&, float)` | |
| `wml::adjust_damage` | `float(const Info&, float)` | affects every unit |
| `wml::adjust_danger` | `float(const Info&, float)` | very frequent, several threads |
| `wml::adjust_path_cost` | `float(const Info&, float)` | very frequent, several threads |
| `wml::hold_launch` | `bool(wml::Mission, bool first_launch)` | |
| `wml::hold_prepare` | `bool(wml::Mission, bool first_launch)` | |
| `wml::block_mission_type` | `bool(const Info&)` | |
| `wml::block_phase_change` | `bool(const Info&)` | |
| `wml::block_unit_effect` | `bool(const Info&)` | affects every unit |
| `wml::choose_corridor` | `uint32_t(const Info&, uint32_t current)` | one mod only |
| `wml::unit_info`, `wml::mission_center`, `wml::enemies_near`, `wml::distance` | | [positions and sight](CUSTOM_MISSIONS.md#seeing-the-battlefield) |
| `wml::custom_mission` | | register a [mission of your own](CUSTOM_MISSIONS.md) |
| `wml::order_units`, `wml::order_mission` | | give the computer's units orders |
| `wml::read_order` | | what an order seen on `Order_Queue` says |
| `wml::cancel_mission` | | queued; call from any callback: `(api, mission, reason)` |
| `wml::create_mission` | | queued, 50 per match: `(api, brain, descriptor)` |
| `wml::unit_health` | | `(api, unit_id)`: 1 untouched, towards 0, -1 unreadable |
| `wml::mission_unit` | | `(api, mission, index)`: a mission's unit id |
| `wml::appeared`, `wml::gone` | | `(api, message, handles, room)` in watchers of `Entities_Appeared`, `Entities_Gone` |

`Hook` is one of `wml::ai::hooks::*`, listed in [HOOKS.md](HOOKS.md). Limits on each decision
are in [COMPATIBILITY.md](COMPATIBILITY.md).

`wml::Info`: `player` (0xFFFF if not applicable), `subject`, `context`, `extra`, and
`subject_class` (null for the very frequent decisions).

## Game objects (`wml::ai`)

Wrap a pointer a hook gave you. Members return references into the game: reading is the normal
use, and writing bypasses every safeguard. Do not keep the pointers after your callback returns.

| Type | Members |
|---|---|
| `Engine` (one per AI player) | `Player()`, `Brain()`, `Transports()`, `ScriptedObjectives()`, `Currency()`, `ArtilleryStrikes()`, `AirStrikes()`, `AttackPaths()`, `CoordinatedAttacks()`, `CommandZones()`, `Conditions()`, `UnitStateMachines()`, `Sequence()` |
| `Brain` | `Engine()`, `MissionArray()`, `MissionCount()`, `Cycle()` |
| `Mission` | `Engine()`, `Id()`, `Descriptor()`, `UnitIds()`, `UnitCount()`, `State()` |

Also: `MissionState` and `StateName(state)`; `ShortClass(api, object, buffer, size)` for an
object's class name.

## `WmlApi`

| Member | Does |
|---|---|
| `struct_size`, `api_version` | of the running loader; this release is version 10 |
| `log(level, format, ...)` | write to `wml.log`; levels `WML_DEBUG`, `WML_INFO`, `WML_WARN`, `WML_ERROR` |
| `config_int(section, key, fallback)` | read a number from `wml.ini` |
| `config_string(section, key, fallback, out, size)` | read text |
| `game_base()`, `game_build()`, `rva_to_ptr(rva)` | the game program in memory |
| `find_vtable(class, offset)`, `vtable_size(class, offset)` | a class's method table |
| `object_class(object, out, size)`, `object_is_a(object, class)` | what an object is |
| `safe_read(source, destination, size)` | copy memory without crashing |
| `find_function(locator)` | find a function by class slot or byte pattern |
| `adjust`, `veto`, `replace`, `watch` | what `wml.hpp` is built on |
| `defer(function, data)` | run after the AI finishes its update |
| `cancel_mission(mission, reason)` | cancel safely |
| `unit_health(unit_id, &damage, &max_damage)` | read a unit's damage |
| `create_mission(brain, descriptor)` | start a mission safely |
| `custom_mission(&type)` | register a mission type of your own |
| `order_units(ids, count, order, x, y, z)` | order the computer's units |
| `unit_info(id, viewer, &unit)`, `list_units(viewer, units, room)` | position, owner, relation, sight, health |
| `unit_kind(id, &kind)` (`wml::unit_kind`) | [what a unit is](CUSTOM_MISSIONS.md#what-a-unit-is) |
| `hold_units(mission, ids, count)` (`wml::hold_units`) | keep the game from re-ordering these units while they are in the mission |
| `hook_vslot(class, offset, slot, detour, &original)` | raw hook on a class method |
| `hook_function(rva, detour, &original)` | raw hook on a function |
| `observe_function`, `observe_vslot`, `observe_matching` | [hooks without a signature](HOOK_ANYTHING.md) |

Hooking and registering (including `custom_mission`) work only inside `WmlModInit`. Logging,
configuration, reading, `defer`, `cancel_mission`, `create_mission` and `order_units` work
afterwards too.

## Raw typed hooks

Unsafe in the [collision](COMPATIBILITY.md) sense.

| Function | Does |
|---|---|
| `wml::ai::Hook<P>(api, detour, &original)` | hook a function hook |
| `wml::ai::HookVirtual<P>(api, "ClassName", detour, &original)` | hook a virtual on one class |
| `wml::ai::HookFamily<P, Handler>(api)` | hook it on every class in the family |
| `wml::ai::CancelMission(api, mission, reason)` | cancel at once, from inside an AI hook; prefer `wml::cancel_mission` |

Types some hooks pass (see [HOOKS.md](HOOKS.md)): `wml::ai::Count`, `IdList`, `ChoiceList`,
`ProductionChoice` and `Modifier`.

Complete mods using these are in [Examples](EXAMPLES.md).
