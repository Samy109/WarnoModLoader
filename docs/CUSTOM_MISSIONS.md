# Custom missions

Write a mission with its own behaviour: your code decides where the units go and what they do.

> **Experimental.** In a skirmish, the `pincer` example took over six attacks, sent its orders
> repeatedly and blocked the computer's own, with no crash. How well units follow the orders has
> only been lightly observed, and one match is little testing. Read `wml.log`.

## How it works

The computer's strategy still creates a mission and the game gathers its units. At launch, your
mod may **claim** it. From then on:

- the game's own orders to those units are dropped,
- your `update` runs on every AI tick, and you give the orders,
- returning 0 from `update` ends the mission and frees the units.

So you pick which game mission type to **host** yours (`ObjectiveAttack`, `CorridorAttack`,
`Defense` and so on). The host decides when a mission is wanted and which units it gets;
everything after launch is yours.

```cpp
WmlMissionType mine{};
mine.host = "ObjectiveAttack";   // part of the class name
mine.claim = Claim;              // int(void* mission, void* user); null = take all
mine.start = Start;              // void(void* mission, void* user); may be null
mine.update = Update;            // int(void* mission, void* user); 0 = finished
wml::custom_mission(api, mine);  // inside WmlModInit
```

## A complete mission

Half the units go to each side of the target, then everyone closes in. It is included as the
`pincer` mod ([source](../mods/pincer/mod.cpp)); turn it on in `wml.ini`:

```ini
[pincer]
enabled=1
spread=30000
flank_seconds=45
mission_seconds=240
```

`spread` is in map units, whose scale you will want to check: the log prints each target's
position.

A smaller one, to start from:

```cpp
#include <windows.h>   // GetTickCount64
#include <wml/wml.hpp>

static const WmlApi* g_api;
static float g_x, g_y;
static bool g_have;
static ULONGLONG g_last;

// Learn a position from an order message, such as one of the player's orders.
static void OnOrder(void*, void* message) {
    wml::OrderSeen seen;
    if (!g_have && wml::read_order(g_api, message, seen) && seen.order == 24) {
        g_x = seen.x, g_y = seen.y;
        g_have = true;
    }
}

static int Claim(void*, void*) { return g_have; }

static int Update(void* mission, void*) {
    if (!wml::Mission(mission).UnitCount()) return 0;
    if (GetTickCount64() - g_last > 15000) {          // not every tick
        g_last = GetTickCount64();
        wml::order_mission(g_api, mission, wml::Order::QuickMove, g_x, g_y);
    }
    return 1;
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    WmlMissionType rush{};
    rush.host = "CorridorAttack";
    rush.claim = Claim;
    rush.update = Update;
    const bool learn = wml::watch<wml::ai::hooks::Order_Queue>(api, OnOrder);
    return learn && wml::custom_mission(api, rush);
}
```

## Orders

`wml::order_mission(api, mission, order, x, y)` orders all its units;
`wml::order_units(api, ids, count, order, x, y)` orders some. Ids come from
`wml::mission_unit`. Orders are queued and sent during the computer players' next order step.

`wml::Order` has the game's own: `Move`, `QuickMove`, `SmartMove`, `Reverse`, `Stop`, `Attack`,
`MoveAndAttack`, `FastMoveAndAttack`, `SmartMoveAndAttack`, `ShootOnPosition`,
`ShootOnPositionSmoke`, `ShootDefensiveSmoke`, `EnterDistrict`, `AssaultDistrict`, `Load`,
`UnloadAtPosition`, `FortifyAntiAir`, aircraft orders and more. Which units accept which order
is the game's business: an order a unit cannot carry out does nothing.

## Positions

| From | Gives |
|---|---|
| `watch_after<hooks::Mission_GetLocation>` | where a mission is heading (x, y) |
| `watch<hooks::Order_Queue>` with `wml::read_order` | where an order message points (the computer's own and yours do not appear here) |

Map positions run to about two million in each direction on the maps seen so far. `pincer`'s
default `spread` is 30000.

## Limits

- Units' own positions cannot be read, so you cannot tell when they have arrived: use time.
- Orders that need a target unit (follow, supply a unit) have no target parameter yet.
- Only the computer's units can be ordered, by the ids missions hold.
- One mod's mission type claims a given mission; the first registered wins.
- Do not re-issue orders every tick: units restart them and stand still.
- Node graphs can [take a mission over and order it](GRAPHS.md#missions-of-your-own), but not split
  its units into groups.
