# Making mods

A mod is a small 64-bit DLL, written in C++, that the loader puts into WARNO at start-up.

New to building the loader? Do [Getting started](GETTING_STARTED.md) first. The full list of
functions is in the [API reference](API.md), with complete [examples](EXAMPLES.md). To mod without code, see [node graphs](GRAPHS.md).

## 1. Set up

You need WARNO and Visual Studio 2022 or later with **Desktop development with C++**.

```powershell
git clone https://github.com/Samy109/WarnoModLoader
cd WarnoModLoader
powershell -ExecutionPolicy Bypass -File .\build.ps1
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

`install.ps1` finds WARNO through Steam. If it cannot, pass `-Game "X:\path\to\WARNO"`.
Start the game, then open `<WARNO>\wml\wml.log`. You should see `start-up complete`.

## 2. Your first mod

```powershell
Copy-Item -Recurse templates\my_mod mods\my_mod
powershell -ExecutionPolicy Bypass -File .\build.ps1
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

Play a skirmish against the AI and read `wml.log`: one line per mission the AI creates.

A mod says what it wants inside `WmlModInit`; the loader does the rest.

```cpp
#include <wml/wml.hpp>

float MoreAttacks(const wml::Info& info, float wanted) {
    return std::strstr(info.subject_class, "Attack") ? wanted * 1.5f : wanted;
}

bool WaitForUnits(wml::Mission mission, bool first_launch) {
    return first_launch && mission.UnitCount() < 6;       // true = hold
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    return wml::adjust_mission_count(api, MoreAttacks) && wml::hold_launch(api, WaitForUnits);
}
```

You never call the game yourself, so your mod cannot break another mod's. See
[how mods avoid colliding](COMPATIBILITY.md).

## 3. What you can take part in

| Function | Your callback | Return |
|---|---|---|
| `wml::watch<Hook>` | the hook's arguments | nothing |
| `wml::watch_after<Hook>` | the result, then the arguments | nothing |
| `wml::adjust_mission_count` | `(const Info&, float wanted)` | new number |
| `wml::adjust_damage` | `(const Info&, float amount)` | new amount |
| `wml::adjust_danger` | `(const Info&, float danger)` | new danger |
| `wml::adjust_path_cost` | `(const Info&, float cost)` | new cost |
| `wml::hold_launch` | `(Mission, bool first_launch)` | true to hold |
| `wml::hold_prepare` | `(Mission, bool first_launch)` | true to delay |
| `wml::block_mission_type` | `(const Info&)` | true to block |
| `wml::block_phase_change` | `(const Info&)` | true to block |
| `wml::block_unit_effect` | `(const Info&)` | true to block |
| `wml::choose_corridor` | `(const Info&, uint32_t current)` | the lane to use |

Beyond these questions, a mod can act: run [its own missions](CUSTOM_MISSIONS.md) and order
their units (`custom_mission`, `order_mission`), start or cancel missions (`create_mission`,
`cancel_mission`) and read unit health (`unit_health`).

`Info` has `player`, `subject_class` (empty for the very frequent ones), `subject`, `context`
and `extra`. Any of the [84 named hooks](WHICH_HOOK.md) can be watched.

## 4. Recipes

```cpp
// No air strikes for anyone.
bool NoAirStrikes(const wml::Info& info) {
    return std::strstr(info.subject_class, "AirStrike") != nullptr;
}
// wml::block_mission_type(api, NoAirStrikes);

// Routes avoid risk more strongly. Runs on several threads: no shared state.
float Careful(const wml::Info&, float cost) { return cost * 2; }
// wml::adjust_path_cost(api, Careful);

// Half damage.
float Softer(const wml::Info&, float amount) { return amount * 0.5f; }
// wml::adjust_damage(api, Softer);

// Watch the AI think.
static const WmlApi* g_api;
void OnThink(void* engine, uint32_t tick) {
    wml::ai::Brain brain(wml::ai::Engine(engine).Brain());
    if (tick % 100 == 0) g_api->log(WML_INFO, "%u missions", brain.MissionCount());
}
// wml::watch<wml::ai::hooks::Engine_Think>(api, OnThink);
```

Give up on an attack that has lost its units:

```cpp
static const WmlApi* g_api2;
void Check(bool alive, void* mission) {
    wml::ai::Mission m(mission);
    if (alive && m.State() == static_cast<int>(wml::ai::MissionState::Running) && !m.UnitCount())
        wml::cancel_mission(g_api2, mission, "no units left");
}
// wml::watch_after<wml::ai::hooks::Mission_RunStateMachine>(api, Check);
```

## 5. Settings

Add a section to `<WARNO>\wml\wml.ini`, named after your DLL:

```ini
[my_mod]
enabled=1
attack_percent=150
```

```cpp
const int percent = api->config_int("my_mod", "attack_percent", 100);
```

## 6. Raw hooks (advanced, unsafe)

For something the shared layer does not cover, you can wrap a function yourself:

```cpp
static wml::ai::hooks::Engine_Think::Fn g_think;
static void Think(void* engine, uint32_t tick) {
    g_think(engine, tick);          // skip this and you remove it for every mod
}
// wml::ai::Hook<wml::ai::hooks::Engine_Think>(api, Think, &g_think);
```

See [HOOKS.md](HOOKS.md) for signatures and [HOOK_ANYTHING.md](HOOK_ANYTHING.md) for things with
no named hook. Match the signature exactly, and pass every argument to the original.

## 7. Test and debug

1. Build. A wrong callback signature fails to compile.
2. Check your mod loads against your copy of the game, without starting it:
   `dist\tests\wml_tests.exe <WARNO.exe> <full path to your mod.dll>`
3. Play a short skirmish and read `wml.log`.
4. Not sure a hook fires? Set `[tracer] enabled=1`, play, run `check_match.ps1`.

To play, use `Play with mods.bat`: the loader is only in the game while you play. If the game
crashes, set `[your_mod] enabled=0` and start again; `uninstall.ps1` removes the loader.

## 8. Rules

1. **Register only inside `WmlModInit`.**
2. **Do not touch game objects from your own threads.** Work inside callbacks.
3. **Do not keep object pointers across ticks.** Use `wml::cancel_mission` and `api->defer`.
4. **Hot callbacks must be cheap** (danger, path cost): no logging, no locks.

## 9. Sharing your mod

Share the source, or the DLL, and say which game version you tested it on. Players put the DLL in
`<WARNO>\wml\mods\`. The loader and its headers are GPL-3.0, so a mod built against them and
distributed must be GPL-compatible. Never include the game's files.

## 10. Multiplayer

Mods are for single player. A changed AI would likely desynchronise a match, and altering other
people's games is unfair to them. The loader switches all hooks off while the game flags a
multiplayer session; that has **not been tested online**, so uninstall before playing multiplayer.
