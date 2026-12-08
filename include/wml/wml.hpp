// The recommended way to write a mod. Everything here goes through the loader,
// which calls the game itself and combines the wishes of all mods, so mods do
// not collide. Raw hooks (wml_ai.h) remain for what is not covered.
//
// Pass plain functions or captureless lambdas with a leading '+'.
#pragma once
#include <type_traits>
#include <utility>

#include "wml_ai.h"

namespace wml {

using Info = WmlDecisionInfo;
using ai::Mission;

namespace detail {

inline bool Ready(const WmlApi* api) {
    if (api->api_version >= 5) return true;
    api->log(WML_ERROR, "this mod needs a newer mod loader");
    return false;
}

using AdjustUser = float (*)(const Info&, float);
using VetoUser = bool (*)(const Info&);
using HoldUser = bool (*)(Mission, bool);
using ChooseUser = uint32_t (*)(const Info&, uint32_t);

inline float AdjustThunk(const Info* info, float value, void* user) {
    return reinterpret_cast<AdjustUser>(user)(*info, value);
}
inline int VetoThunk(const Info* info, void* user) {
    return reinterpret_cast<VetoUser>(user)(*info) ? 1 : 0;
}
inline int HoldThunk(const Info* info, void* user) {
    return reinterpret_cast<HoldUser>(user)(Mission(info->subject), info->extra != 0) ? 1 : 0;
}
inline uint32_t ChooseThunk(const Info* info, uint32_t current, void* user) {
    return reinterpret_cast<ChooseUser>(user)(*info, current);
}

inline bool Adjust(const WmlApi* api, int d, AdjustUser fn) {
    return Ready(api) && api->adjust(d, AdjustThunk, reinterpret_cast<void*>(fn));
}
inline bool Block(const WmlApi* api, int d, VetoUser fn) {
    return Ready(api) && api->veto(d, VetoThunk, reinterpret_cast<void*>(fn));
}
inline bool Hold(const WmlApi* api, int d, HoldUser fn) {
    return Ready(api) && api->veto(d, HoldThunk, reinterpret_cast<void*>(fn));
}

template <class T>
T FromBits(uint64_t bits) {
    T value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

template <class Fn>
struct Watching;

template <class R, class... A>
struct Watching<R (*)(A...)> {
    using Before = void (*)(A...);

    template <size_t... I>
    static void CallBefore(const WmlEvent* e, Before fn, std::index_sequence<I...>) {
        fn(FromBits<A>(e->args[I])...);
    }
    static void BeforeThunk(const WmlEvent* e, void* user) {
        CallBefore(e, reinterpret_cast<Before>(user), std::index_sequence_for<A...>{});
    }
};

template <class R, class... A>
struct After {
    using Fn = void (*)(R, A...);
    template <size_t... I>
    static void Call(const WmlEvent* e, Fn fn, std::index_sequence<I...>) {
        fn(FromBits<R>(e->result), FromBits<A>(e->args[I])...);
    }
    static void Thunk(const WmlEvent* e, void* user) {
        Call(e, reinterpret_cast<Fn>(user), std::index_sequence_for<A...>{});
    }
};

template <class P, class R, class... A>
bool WatchAfter(const WmlApi* api, R (*)(A...), void* fn) {
    if constexpr (std::is_void_v<R>) {
        return api->watch(P::name, WML_AFTER, Watching<R (*)(A...)>::BeforeThunk, fn) != 0;
    } else {
        return api->watch(P::name, WML_AFTER, After<R, A...>::Thunk, fn) != 0;
    }
}

template <class Fn>
struct AfterSignature;
template <class R, class... A>
struct AfterSignature<R (*)(A...)> {
    using Type = std::conditional_t<std::is_void_v<R>, void (*)(A...),
                                    void (*)(std::conditional_t<std::is_void_v<R>, int, R>, A...)>;
};

}  // namespace detail

// ---- watch: any number of mods, cannot change anything ------------------------
// fn gets the hook's arguments.
template <class P>
bool watch(const WmlApi* api, typename detail::Watching<typename P::Fn>::Before fn) {
    return detail::Ready(api) &&
           api->watch(P::name, WML_BEFORE, detail::Watching<typename P::Fn>::BeforeThunk,
                      reinterpret_cast<void*>(fn)) != 0;
}
// fn gets the result first (unless the hook returns nothing), then the arguments.
template <class P>
bool watch_after(const WmlApi* api, typename detail::AfterSignature<typename P::Fn>::Type fn) {
    return detail::Ready(api) && detail::WatchAfter<P>(api, static_cast<typename P::Fn>(nullptr),
                                                       reinterpret_cast<void*>(fn));
}

// ---- adjust: return the new value; mods apply in load order, within limits ----
inline bool adjust_mission_count(const WmlApi* api, detail::AdjustUser fn) {
    return detail::Adjust(api, WML_MISSION_COUNT, fn);
}
inline bool adjust_damage(const WmlApi* api, detail::AdjustUser fn) {
    return detail::Adjust(api, WML_DAMAGE, fn);
}
inline bool adjust_danger(const WmlApi* api, detail::AdjustUser fn) {      // hot, threaded
    return detail::Adjust(api, WML_DANGER, fn);
}
inline bool adjust_path_cost(const WmlApi* api, detail::AdjustUser fn) {   // hot, threaded
    return detail::Adjust(api, WML_PATH_COST, fn);
}

// ---- veto: return true to hold or block; any one mod is enough ----------------
// first_launch is true until the mission has launched once.
inline bool hold_launch(const WmlApi* api, detail::HoldUser fn) {
    return detail::Hold(api, WML_LAUNCH, fn);
}
inline bool hold_prepare(const WmlApi* api, detail::HoldUser fn) {
    return detail::Hold(api, WML_PREPARE, fn);
}
inline bool block_mission_type(const WmlApi* api, detail::VetoUser fn) {
    return detail::Block(api, WML_MISSION_TYPE, fn);
}
inline bool block_phase_change(const WmlApi* api, detail::VetoUser fn) {
    return detail::Block(api, WML_PHASE_CHANGE, fn);
}
inline bool block_unit_effect(const WmlApi* api, detail::VetoUser fn) {
    return detail::Block(api, WML_UNIT_EFFECT, fn);
}

// ---- replace: one mod only -----------------------------------------------------
// Return the lane to use; `current` is the game's own pick.
inline bool choose_corridor(const WmlApi* api, detail::ChooseUser fn) {
    return detail::Ready(api) &&
           api->replace(WML_CORRIDOR, detail::ChooseThunk, reinterpret_cast<void*>(fn)) != 0;
}

// ---- safe actions ---------------------------------------------------------------
// Queued and carried out once the AI has finished its update.
inline void cancel_mission(const WmlApi* api, void* mission, const char* reason) {
    if (api->api_version >= 5) api->cancel_mission(mission, reason);
}

// ---- units ----------------------------------------------------------------------
// Health from 1 (untouched) down to 0, or -1 if the unit cannot be read.
inline float unit_health(const WmlApi* api, uint32_t unit_id) {
    float damage = 0, most = 0;
    if (api->api_version < 6 || !api->unit_health(unit_id, &damage, &most)) return -1;
    const float left = 1 - damage / most;
    return left > 0 ? left : 0;
}

// The id of a mission's unit, or 0xFFFFFFFF.
inline uint32_t mission_unit(const WmlApi* api, void* mission, uint32_t index) {
    const Mission m(mission);
    uint32_t id = 0xFFFFFFFFu;
    if (index < m.UnitCount()) api->safe_read(m.UnitIds() + index, &id, sizeof id);
    return id;
}

// Entities that appeared or went, in a watcher of hooks::Entities_Appeared or
// Entities_Gone. These are 64-bit handles for anything the game shows, not the
// 32-bit unit ids above. Returns how many were written to `out`.
namespace detail {
inline uint32_t Handles(const WmlApi* api, const void* message, size_t array, size_t stride,
                        uint64_t* out, uint32_t room) {
    const uint8_t* base = static_cast<const uint8_t*>(message);
    const uint8_t* items = nullptr;
    uint32_t count = 0, written = 0;
    if (!api->safe_read(base + array, &items, sizeof items) ||
        !api->safe_read(base + array + 8, &count, sizeof count) || count > 100000)
        return 0;
    for (uint32_t i = 0; i < count && written < room; ++i)
        if (api->safe_read(items + i * stride, &out[written], sizeof out[0])) ++written;
    return written;
}
}  // namespace detail
inline uint32_t appeared(const WmlApi* api, const void* message, uint64_t* out, uint32_t room) {
    return detail::Handles(api, message, 0x38, 0x18, out, room);
}
inline uint32_t gone(const WmlApi* api, const void* message, uint64_t* out, uint32_t room) {
    return detail::Handles(api, message, 0x30, 0x08, out, room);
}

// ---- starting a mission ---------------------------------------------------------
inline void create_mission(const WmlApi* api, void* brain, void* descriptor) {
    if (api->api_version >= 6) api->create_mission(brain, descriptor);
}

}  // namespace wml
