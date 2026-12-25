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

## Seeing the battlefield

`wml::unit_info(api, id, viewer, unit)` gives a unit's position, owner, health, relation to the
asking computer player and whether that player can see it. `viewer` is the mission's player,
`wml::ai::Engine(wml::Mission(mission).Engine()).Player()`.

| Helper | Gives |
|---|---|
| `wml::mission_center(api, mission, x, y)` | the middle of a mission's units |
| `wml::enemies_near(api, viewer, x, y, radius, &nearest)` | visible enemies around a point, and the closest |
| `wml::distance(ax, ay, bx, by)` | between two points |
| `api->list_units(viewer, units, room)` | every unit |

Check `seen` before acting on an enemy: the position of an unseen one is still reported, and
using it makes the AI cheat. Call these from AI hooks only. They work on the tested game build.

> Checked in one skirmish: positions followed units across the map, sides read correctly, and the
> computer only "saw" enemy units some of the time. Units not yet on the map are left out.

An attack that pulls back when outnumbered:

```cpp
#include <windows.h>
#include <wml/wml.hpp>

#include <map>

static const WmlApi* g_api;
struct Home {
    float x, y;
};
static std::map<void*, Home> g_home;
static ULONGLONG g_last;

static void Start(void* mission, void*) {
    Home h;
    if (wml::mission_center(g_api, mission, h.x, h.y)) g_home[mission] = h;
}

static int Update(void* mission, void*) {
    const wml::Mission m(mission);
    if (!m.UnitCount()) return 0;
    float x, y;
    if (GetTickCount64() - g_last < 15000 || !wml::mission_center(g_api, mission, x, y)) return 1;
    g_last = GetTickCount64();

    const uint32_t me = wml::ai::Engine(m.Engine()).Player();
    WmlUnit nearest;
    const uint32_t enemies = wml::enemies_near(g_api, me, x, y, 80000, &nearest);
    if (!enemies) return 1;
    if (enemies > m.UnitCount() && g_home.count(mission))
        wml::order_mission(g_api, mission, wml::Order::QuickMove, g_home[mission].x,
                           g_home[mission].y);
    else
        wml::order_mission(g_api, mission, wml::Order::MoveAndAttack, nearest.x, nearest.y);
    return 1;
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    WmlMissionType careful{};
    careful.host = "Attack";
    careful.start = Start;
    careful.update = Update;
    return wml::custom_mission(api, careful);
}
```

## What a unit is

`wml::unit_kind(api, id, kind)` fills a `WmlKind`:

- `flags`: `WML_PLANE`, `WML_HELICOPTER`, `WML_INFANTRY`, `WML_SUPPLY`, `WML_COMMAND`,
  `WML_TRANSPORT`
- `armour`: the armour level the computer rates it at
- `category`: what kind of target it is (1 ground, 2 helicopter, 3 aircraft, 0 other)
- `range[4]`: its longest weapon range against each of those categories

There is no ready-made "tank" or "artillery": decide from armour and ranges.

> **New:** not yet checked in a match.

## Limits

- Unit names are not readable; types come from the parts, armour and weapon ranges above.
- Orders that need a target unit (follow, supply a unit) have no target parameter yet.
- Only the computer's units can be ordered, by the ids missions hold.
- One mod's mission type claims a given mission; the first registered wins.
- Do not re-issue orders every tick: units restart them and stand still.
- Node graphs can [take a mission over and order it](GRAPHS.md#missions-of-your-own), but not split
  its units into groups.
