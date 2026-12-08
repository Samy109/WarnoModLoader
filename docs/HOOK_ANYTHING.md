# Hooking any part of the game

Two layers:

| | Typed hooks | Signature-free hooks |
|---|---|---|
| Covers | the named AI and gameplay hooks ([HOOKS.md](HOOKS.md)) | any class method or function |
| You get | named C++ arguments | the argument registers |
| Can change | arguments, return value, whether it runs | the same, through `WmlContext` |
| Runs | before and after the original | before the original only |

## Without writing code

```ini
[probe]
enabled=1
pattern=Eugen::UI::*Camera*
slot=-1
```

`wml.log` then lists the busiest matching methods with their class, slot and address. This is
the way to find out which method does something: pick a narrow pattern, do the thing in game,
and read what ran.

## From a mod

```cpp
#include <wml/wml_api.h>
#include <wml/wml_slots.h>

// One method of one class.
static void OnLaunch(WmlContext* c, void*) {
    void* mission = reinterpret_cast<void*>(c->rcx);   // rcx is `this`
    (void)mission;
}

// Many classes at once: `user` says which one fired.
static void OnEvaluate(WmlContext*, void* user) {
    const WmlMethod* method = static_cast<const WmlMethod*>(user);
    (void)method;                                      // class_name, slot, rva
}

WML_EXPORT int WmlModInit(const WmlApi* api) {
    api->observe_vslot("Eugen::IA::IAStrat::TMacroAction_Supply_Specific", 0,
                       wml::slots::TMacroAction_Common::Launch, OnLaunch, nullptr);
    api->observe_matching("Eugen::IA::IAStrat::TCondition_*",
                          wml::slots::TCondition::Evaluate, OnEvaluate, nullptr);
    return 1;
}
```

A plain (non-class) function can be observed with `api->observe_function(rva, fn, user)` if you
already know its address. Class methods need no address, and are the easier way in.

### Reading and changing a call

| Value | Where |
|---|---|
| `this` / argument 1 | `c->rcx` |
| arguments 2, 3, 4 | `c->rdx`, `c->r8`, `c->r9` |
| float argument N (1-4) | `c->xmm[N-1][0]` |
| argument N, N >= 5 | `c->stack[N]` |
| return without running the original | `c->skip = 1; c->rax = value;` (float: `c->xmm[0][0]`) |

`skip` is only safe if you know what the caller expects back. Skipping a destructor, a
function returning an object, or one that must update state will crash the game.

## Finding things

- [METHOD_NAMES.md](METHOD_NAMES.md): named methods per class family.
- The `probe` mod above: which methods of which classes run, and when.
- `api->object_class(...)`: the class name of any object a hook hands you.

Most of the game is not documented here: it is hookable, but what a method does is for you to
find out.

## Limits

- **Coverage:** every class method can be hooked through its slot. Nearly all plain functions
  can be hooked by address; a few are too short or loop within their first bytes.
- **Tested how:** hooks were installed into a copy of the game that never runs. That proves a
  hook can be placed, not that each function behaves when hooked in a live game.
- **Refused:** classes for ownership and DLC checks, accounts, online services, leaderboards and
  networking cannot be hooked. The refusal goes by class name,
  so it is a guard rail rather than a complete barrier.
- **Multiplayer:** all hooks are switched off in multiplayer sessions (untested online).
- **Cost:** a wide pattern such as `*` installs about 100,000 hooks. Keep patterns narrow.
- **Only at start-up:** hooks can be installed only inside `WmlModInit`.
