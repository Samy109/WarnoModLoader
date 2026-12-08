# Examples

Each block is a complete mod. Copy one into `mods\my_mod\mod.cpp`, then run `build.ps1` and
`install.ps1`. For the basics first, see [Making mods](MAKING_MODS.md).

Each returns 0 from `WmlModInit` if the loader refused something, which `wml.log` reports.

## A slower, more deliberate AI

`hold_prepare` and `block_phase_change`, with settings from `wml.ini`.

```cpp
#include <wml/wml.hpp>

static int g_units = 4;

// True = not yet. The loader gives up holding after many refusals, so nothing freezes.
static bool Gather(wml::Mission mission, bool first_launch) {
    return first_launch && static_cast<int>(mission.UnitCount()) < g_units;
}

static bool StayInPhase(const wml::Info&) { return true; }

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_units = api->config_int("my_mod", "units_before_planning", 4);
    bool ok = wml::hold_prepare(api, Gather);
    if (api->config_int("my_mod", "freeze_strategy", 0))
        ok = wml::block_phase_change(api, StayInPhase) && ok;
    return ok;
}
```

## Choosing the lane

`choose_corridor` is a decision only one mod can own. Only lanes the game itself has already used
are accepted.

```cpp
#include <wml/wml.hpp>

static uint32_t g_first[16];
static bool g_seen[16];

// Keep each computer player on the first lane the game picked for it.
static uint32_t Stick(const wml::Info& info, uint32_t current) {
    if (info.player >= 16 || current == 0xFFFFFFFFu) return current;
    if (!g_seen[info.player]) {
        g_seen[info.player] = true;
        g_first[info.player] = current;
    }
    return g_first[info.player];
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    return wml::choose_corridor(api, Stick);
}
```

## Unit effects and danger

`block_unit_effect` applies to every unit, yours included. `adjust_danger` runs thousands of times
a second on several threads: keep it tiny.

```cpp
#include <wml/wml.hpp>

static bool NoFatigue(const wml::Info& info) {
    return std::strstr(info.subject_class, "AddFatigue") != nullptr;
}

static float Bolder(const wml::Info&, float danger) { return danger * 0.5f; }

WML_EXPORT int WmlModInit(const WmlApi* api) {
    const bool effects = wml::block_unit_effect(api, NoFatigue);
    const bool danger = wml::adjust_danger(api, Bolder);
    return effects && danger;
}
```

## Watching a class method, and asking what an object is

Hooks that exist on several classes are watched the same way. `object_class` and `object_is_a`
tell you which one you got.

```cpp
#include <wml/wml.hpp>

static const WmlApi* g_api;

static void OnCancel(void* mission, const void*) {
    char name[200];
    const bool supply =
        g_api->object_is_a(mission, "Eugen::IA::IAStrat::TMacroAction_Supply_Specific") != 0;
    g_api->log(WML_INFO, "cancelled: %s%s",
               wml::ai::ShortClass(g_api, mission, name, sizeof name), supply ? " (supply)" : "");
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    return wml::watch<wml::ai::hooks::Mission_Cancel>(api, OnCancel);
}
```

## Doing something later

Never change the game's lists from inside a hook. `defer` runs your function after the AI has
finished its update; `wml::cancel_mission` is built on it.

```cpp
#include <wml/wml.hpp>

static const WmlApi* g_api;

static void Later(void*) { g_api->log(WML_INFO, "a mission was added this update"); }

static void OnAdd(void*, void*, void*) { g_api->defer(Later, nullptr); }

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    char who[64];
    api->config_string("my_mod", "name", "my_mod", who, sizeof who);
    api->log(WML_INFO, "%s loaded", who);
    return wml::watch_after<wml::ai::hooks::Brain_AddMission>(api, OnAdd);
}
```

## Units: health and losses

Missions hold the ids of their units. `unit_health` is 1 for an untouched unit, towards 0 for a
dying one, and -1 if it cannot be read. `Brain_OnUnitsRemoved` tells you which units a computer
player has lost.

```cpp
#include <wml/wml.hpp>

static const WmlApi* g_api;

// Give up on a running attack whose units are badly hurt.
static void Check(bool alive, void* mission) {
    const wml::Mission m(mission);
    if (!alive || m.State() != static_cast<int>(wml::ai::MissionState::Running)) return;
    float total = 0;
    int read = 0;
    for (uint32_t i = 0; i < m.UnitCount(); ++i) {
        const float health = wml::unit_health(g_api, wml::mission_unit(g_api, mission, i));
        if (health >= 0) total += health, ++read;
    }
    if (read && total / read < 0.35f) wml::cancel_mission(g_api, mission, "too badly hurt");
}

static void OnLost(void*, wml::ai::IdList* units) {
    if (units) g_api->log(WML_INFO, "a computer player lost %u unit(s)", units->count);
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    const bool health = wml::watch_after<wml::ai::hooks::Mission_RunStateMachine>(api, Check);
    const bool lost = wml::watch<wml::ai::hooks::Brain_OnUnitsRemoved>(api, OnLost);
    return health && lost;
}
```

## Anything appearing or being destroyed

For every player, not only the computer. These carry 64-bit handles of anything the game shows,
so more than units, and they are a different kind of number from the unit ids above. They run on
the display side: only read and record.

```cpp
#include <wml/wml.hpp>

static const WmlApi* g_api;

static void OnNew(void* message) {
    uint64_t handles[64];
    const uint32_t n = wml::appeared(g_api, message, handles, 64);
    if (n) g_api->log(WML_DEBUG, "%u appeared", n);
}

static void OnGone(void* message) {
    uint64_t handles[64];
    const uint32_t n = wml::gone(g_api, message, handles, 64);
    if (n) g_api->log(WML_DEBUG, "%u gone", n);
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    const bool a = wml::watch<wml::ai::hooks::Entities_Appeared>(api, OnNew);
    const bool b = wml::watch<wml::ai::hooks::Entities_Gone>(api, OnGone);
    return a && b;
}
```

## Starting a mission yourself

A mission is made from a descriptor in the player's strategy. Take one from a mission that
already exists. The request is queued and limited to 50 per match.

```cpp
#include <wml/wml.hpp>

static const WmlApi* g_api;

// When an attack starts running, start a second one like it.
static void OnLaunch(bool launched, void* mission) {
    char name[200];
    if (!launched || !std::strstr(wml::ai::ShortClass(g_api, mission, name, sizeof name), "Attack"))
        return;
    const wml::Mission m(mission);
    wml::create_mission(g_api, wml::ai::Engine(m.Engine()).Brain(), m.Descriptor());
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    return wml::watch_after<wml::ai::hooks::Mission_Launch>(api, OnLaunch);
}
```

## Raw hooks on classes (unsafe)

Only where the shared layer cannot do what you need: [why](COMPATIBILITY.md). Always call the
original. `HookVirtual` hooks one class; `HookFamily` hooks every class that has the method.

```cpp
#include <wml/wml.hpp>

namespace hooks = wml::ai::hooks;

static const WmlApi* g_api;
static hooks::Mission_Launch::Fn g_supply;

static bool SupplyLaunch(void* mission) {
    const bool launched = g_supply(mission);
    if (launched) g_api->log(WML_INFO, "a supply mission launched");
    return launched;
}

struct CountCancels {
    template <class R, class... A>
    static R Run(int class_index, R (*original)(A...), A... args) {
        g_api->log(WML_DEBUG, "cancel on %s", hooks::Mission_Cancel::class_at(class_index));
        return original(args...);
    }
};

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    const bool one = wml::ai::HookVirtual<hooks::Mission_Launch>(
        api, "TMacroAction_Supply_Specific", SupplyLaunch, &g_supply);
    const int all = wml::ai::HookFamily<hooks::Mission_Cancel, CountCancels>(api);
    return one && all == hooks::Mission_Cancel::class_count;
}
```

## The lowest level

What the typed helpers do underneath, for functions that have no named hook.

```cpp
#include <wml/wml.hpp>

namespace hooks = wml::ai::hooks;

static void Seen(WmlContext*, void*) {}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    // Find a function by its locator rather than a fixed address.
    const uint32_t rva = api->find_function(hooks::Engine_Think::locator);
    if (!rva) return 0;
    api->log(WML_INFO, "game at %p, function at %p, build %u",
             reinterpret_cast<void*>(api->game_base()), api->rva_to_ptr(rva), api->game_build());

    // Watch it without knowing its signature.
    const bool observed = api->observe_function(rva, Seen, nullptr) != 0;

    // A class's method table.
    const char* supply = "Eugen::IA::IAStrat::TMacroAction_Supply_Specific";
    api->log(WML_INFO, "%s has %u methods at %p", supply, api->vtable_size(supply, 0),
             static_cast<void*>(api->find_vtable(supply, 0)));
    return observed;
}
```

`hook_function` and `hook_vslot` replace a function with yours; the typed helpers above call them
and check the signature for you, so prefer those. See the [API reference](API.md).
