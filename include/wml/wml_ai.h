// Typed C++ hooks for WARNO (AI and gameplay). Header only; include from a mod.
// wml::game is the same namespace as wml::ai.
#pragma once
#include <cstdio>
#include <cstring>

#include "wml_api.h"

namespace wml { namespace ai {

// Result of hooks::Brain_CountForGenerator.
struct Count {
    uint32_t current;
    uint32_t target;
};

// Engine array of unit ids as passed to several hooks.
struct IdList {
    uint32_t* data;
    uint32_t count;
    uint32_t capacity;
};

// One entry of the list filled by hooks::Chooser_Choose.
struct ProductionChoice {
    void* unit;        // unit descriptor
    uint64_t context;
    uint32_t value;
    uint32_t unused;
};
static_assert(sizeof(ProductionChoice) == 0x18, "engine element size");

struct ChoiceList {
    ProductionChoice* data;
    uint32_t count;
    uint32_t capacity;
};

// A bonus or penalty as the engine passes it around.
struct Modifier {
    float value;
    int32_t operation;   // which way value is combined; leave as received
};

// Value of Mission::State().
enum class MissionState : int {
    Inactive = 0,
    Initialize = 1,
    Prepare = 2,
    RequestUnits = 3,
    Producing = 4,
    ReadyToLaunch = 5,
    Running = 6,
    Finishing = 7,
};

inline const char* StateName(int state) {
    static const char* const names[] = {"Inactive",  "Initialize",    "Prepare", "RequestUnits",
                                        "Producing", "ReadyToLaunch", "Running", "Finishing"};
    return state >= 0 && state < 8 ? names[state] : "?";
}

}}  // namespace wml::ai

#include "wml_ai_hooks.h"

namespace wml { namespace game = ai; }

namespace wml { namespace ai {

// Nothing here depends on a fixed address: functions are located at start-up by
// class name or byte pattern, so most hooks survive a game update.
inline uint32_t Locate(const WmlApi* api, const char* name, const char* locator) {
    if (api->api_version < 4) {
        api->log(WML_ERROR, "%s: this mod needs a newer mod loader", name);
        return 0;
    }
    const uint32_t rva = api->find_function(locator);
    if (!rva) api->log(WML_ERROR, "%s: not found in this game version, hook skipped", name);
    return rva;
}

// On an untested game build, refuse a virtual hook if the class has gained or
// lost methods, since slot numbers would no longer mean the same thing.
inline bool SameLayout(const WmlApi* api, const char* full_class, uint32_t expected) {
    if (api->game_build() == kGameBuild) return true;
    if (api->vtable_size(full_class, 0) == expected) return true;
    api->log(WML_ERROR, "%s changed in this game version: hook refused", full_class);
    return false;
}

// Hook a function (hooks that have a `locator`).
template <class P>
bool Hook(const WmlApi* api, typename P::Fn detour, typename P::Fn* original) {
    const uint32_t rva = Locate(api, P::name, P::locator);
    return rva && api->hook_function(rva, reinterpret_cast<void*>(detour),
                                     reinterpret_cast<void**>(original)) != 0;
}

// Hook a virtual method of one class. class_name may omit "Eugen::IA::IAStrat::".
template <class P>
bool HookVirtual(const WmlApi* api, const char* class_name, typename P::Fn detour,
                 typename P::Fn* original) {
    char full[256];
    if (std::strstr(class_name, "::"))
        std::snprintf(full, sizeof full, "%s", class_name);
    else
        std::snprintf(full, sizeof full, "Eugen::IA::IAStrat::%s", class_name);
    for (int i = 0; i < P::class_count; ++i)
        if (!std::strcmp(full, P::class_at(i)) && !SameLayout(api, full, P::size_at(i)))
            return false;
    return api->hook_vslot(full, 0, P::slot, reinterpret_cast<void*>(detour),
                           reinterpret_cast<void**>(original)) != 0;
}

// Hook the same method on every class in the family with one handler:
//
//   struct MyHandler {
//       template <class R, class... A>
//       static R Run(int class_index, R (*original)(A...), A... args);
//   };
//   wml::ai::HookFamily<wml::ai::hooks::Mission_Launch, MyHandler>(api);
//
// class_index is the argument for P::class_at(). Returns the number hooked.
template <class P, class Handler, class Fn = typename P::Fn>
struct Family;

template <class P, class Handler, class R, class... A>
struct Family<P, Handler, R (*)(A...)> {
    using Fn = R (*)(A...);
    static Fn* originals() {
        static Fn table[P::class_count];
        return table;
    }
    template <int I>
    static R Thunk(A... args) {
        return Handler::template Run<R, A...>(I, originals()[I], args...);
    }
    template <int I>
    static int Install(const WmlApi* api) {
        if constexpr (I < P::class_count) {
            const int ok = SameLayout(api, P::class_at(I), P::size_at(I)) &&
                           api->hook_vslot(P::class_at(I), 0, P::slot,
                                           reinterpret_cast<void*>(&Thunk<I>),
                                           reinterpret_cast<void**>(&originals()[I]));
            return (ok ? 1 : 0) + Install<I + 1>(api);
        } else {
            return 0;
        }
    }
};

template <class P, class Handler>
int HookFamily(const WmlApi* api) {
    return Family<P, Handler>::template Install<0>(api);
}

// Cancel a mission with a reason, as the game itself does. Call only from an AI
// hook (the AI thread), never from your own thread.
inline bool CancelMission(const WmlApi* api, void* mission, const char* reason) {
    if (!mission) return false;
    const uint32_t make_rva = Locate(api, "String_Make", hooks::helpers::String_Make);
    const uint32_t free_rva = Locate(api, "String_Free", hooks::helpers::String_Free);
    if (!make_rva || !free_rva) return false;
    using MakeString = void (*)(void*, const char*);
    using FreeString = void (*)(void*);
    auto make = reinterpret_cast<MakeString>(api->rva_to_ptr(make_rva));
    auto release = reinterpret_cast<FreeString>(api->rva_to_ptr(free_rva));
    alignas(16) uint8_t storage[128] = {};
    make(storage, reason);
    auto** vtable = *reinterpret_cast<void***>(mission);
    reinterpret_cast<hooks::Mission_Cancel::Fn>(vtable[hooks::Mission_Cancel::slot])(mission,
                                                                                    storage);
    release(storage);
    return true;
}

// Short class name of a game object ("TMacroAction_Supply_Specific").
inline const char* ShortClass(const WmlApi* api, const void* object, char* buffer, size_t size) {
    if (!api->object_class(object, buffer, size)) return "?";
    const char* last = buffer;
    for (const char* p = buffer; *p; ++p)
        if (p[0] == ':' && p[1] == ':') last = p + 2;
    return last;
}

}}  // namespace wml::ai
