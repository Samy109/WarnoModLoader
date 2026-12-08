#include "bindings.h"

#include <windows.h>

#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

#include "events.h"
#include "image.h"

namespace wml { namespace bindings {
namespace {

namespace h = wml::ai::hooks;

const WmlApi* g_api = nullptr;
Limits g_limits;
int g_failed = 0;
std::vector<std::pair<const char*, uint32_t>> g_installed;

std::mutex g_state_mutex;                 // guards the three maps below
struct Held {
    uint32_t id = 0;
    int held = 0;
    bool launched = false;
    bool warned = false;
};
std::map<std::pair<void*, int>, Held> g_held;          // (mission, decision)
std::map<std::pair<void*, void*>, int> g_blocked;      // (effect, unit) -> count
std::set<uint32_t> g_corridors;                        // ids the game has used
bool g_corridor_warned = false;

std::mutex g_queue_mutex;
struct Action {
    void (*fn)(void*);
    void* user;
};
std::vector<Action> g_queue;
unsigned long long g_last_run = 0;   // when the queue was last emptied
int g_created = 0;                   // missions mods have started this match
constexpr int kMaxCreated = 50;

template <class T>
T Read(const void* base, size_t offset, T fallback) {
    T value;
    if (!base || !g_api ||
        !g_api->safe_read(static_cast<const uint8_t*>(base) + offset, &value, sizeof value))
        return fallback;
    return value;
}

uint32_t PlayerOfEngine(const void* engine) { return Read<uint16_t>(engine, 0x10, 0xFFFF); }
uint32_t PlayerOfBrain(const void* brain) {
    return PlayerOfEngine(Read<void*>(brain, 0x08, nullptr));
}

// Decision info with the subject's short class name.
struct Info {
    char name[200] = {};
    WmlDecisionInfo info{};
    Info(uint32_t player, void* subject, void* context, uint64_t extra, bool named = true) {
        info = {player, subject, context, extra, nullptr};
        if (named && g_api)
            info.subject_class = wml::ai::ShortClass(g_api, subject, name, sizeof name);
    }
};

float Ceiling(float value) { return value * 10 > 10 ? value * 10 : 10; }

// A veto that holds a mission, with a limit so that nothing freezes for good.
bool Hold(int decision, h::Mission_Launch::Fn original, void* mission) {
    if (!events::Has(decision)) return original(mission);
    const uint32_t id = Read<uint32_t>(mission, 0x20, 0);
    bool first = true;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        Held& state = g_held[{mission, decision}];
        if (state.id != id) state = Held{id};
        first = !state.launched;
    }
    Info info(PlayerOfEngine(Read<void*>(mission, 0x18, nullptr)), mission, nullptr, first);
    if (events::Veto(decision, info.info)) {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        Held& state = g_held[{mission, decision}];
        if (state.held < g_limits.max_hold) {
            ++state.held;
            return false;
        }
        if (!state.warned && g_api)
            g_api->log(WML_WARN, "'%s' veto ignored for one mission after %d refusals",
                       events::DecisionName(decision), g_limits.max_hold);
        state.warned = true;
    }
    const bool result = original(mission);
    if (result) {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        Held& state = g_held[{mission, decision}];
        state.held = 0;
        state.warned = false;
        state.launched = true;
    }
    return result;
}

}  // namespace

// ---- decisions ---------------------------------------------------------------
namespace detail {

h::Brain_CountForGenerator::Fn g_count;
h::Brain_ProcessGenerator::Fn g_generator;
h::Damage_QueueHit::Fn g_damage;
h::Danger_AtCell::Fn g_danger;
h::Corridor_Choose::Fn g_corridor;

void Configure(const WmlApi* api, const Limits& limits) {
    g_api = api;
    g_limits = limits;
}

void ForgetMatch() {
    {
        // After a gap in AI updates this is a new match: drop what the last one
        // left queued. An engine created mid-match leaves the queue alone.
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        const unsigned long long now = GetTickCount64();
        if (now - g_last_run > 10000) {
            g_queue.clear();
            g_created = 0;
            g_last_run = now;
        }
    }
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_held.clear();
    g_blocked.clear();
    g_corridors.clear();
}

wml::ai::Count* Count(void* brain, wml::ai::Count* out, void* descriptor, void* setting,
                      int cycle, void* tally) {
    wml::ai::Count* result = g_count(brain, out, descriptor, setting, cycle, tally);
    if (events::Has(WML_MISSION_COUNT)) {
        Info info(PlayerOfBrain(brain), descriptor, brain, 0);
        const float wanted = static_cast<float>(out->target);
        const float value = events::Adjust(WML_MISSION_COUNT, info.info, wanted, 0,
                                           wanted + g_limits.max_extra_missions);
        out->target = static_cast<uint32_t>(value + 0.5f);
    }
    return result;
}

char Generator(void* brain, void* descriptor, void* tally, uint32_t difficulty, char allies,
               char cyclic) {
    if (events::Has(WML_MISSION_TYPE)) {
        Info info(PlayerOfBrain(brain), descriptor, brain, 0);
        if (events::Veto(WML_MISSION_TYPE, info.info)) return 0;      // "skipped"
    }
    return g_generator(brain, descriptor, tally, difficulty, allies, cyclic);
}

void Damage(void* a1, char a2, float amount, uint32_t a4, void* a5, void* a6, float* a7) {
    if (events::Has(WML_DAMAGE)) {
        Info info(0xFFFF, a1, nullptr, 0, false);
        amount = events::Adjust(WML_DAMAGE, info.info, amount, amount < 0 ? amount : 0,
                                amount > 0 ? amount * 10 : 0);
    }
    g_damage(a1, a2, amount, a4, a5, a6, a7);
}

float Danger(void* source, uint32_t cell, void* query, uint32_t type) {
    const float value = g_danger(source, cell, query, type);
    if (!events::Has(WML_DANGER)) return value;
    const WmlDecisionInfo info{0xFFFF, source, nullptr, cell, nullptr};
    return events::Adjust(WML_DANGER, info, value, 0, Ceiling(value));
}

float PathCost(h::Path_CellCost::Fn original, void* self, uint32_t cell) {
    const float value = original(self, cell);
    if (!events::Has(WML_PATH_COST)) return value;
    const WmlDecisionInfo info{0xFFFF, self, nullptr, cell, nullptr};
    return events::Adjust(WML_PATH_COST, info, value, 0, Ceiling(value));
}

uint32_t Corridor(void* descriptor, void* engine) {
    const uint32_t picked = g_corridor(descriptor, engine);
    if (!events::Has(WML_CORRIDOR)) return picked;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        g_corridors.insert(picked);
    }
    Info info(PlayerOfEngine(engine), descriptor, engine, 0);
    const uint32_t chosen = events::Replace(WML_CORRIDOR, info.info, picked);
    if (chosen == picked || chosen == 0xFFFFFFFFu) return chosen;
    std::lock_guard<std::mutex> lock(g_state_mutex);
    if (g_corridors.count(chosen)) return chosen;
    if (!g_corridor_warned && g_api)
        g_api->log(WML_WARN, "corridor %u has never been used by the game; keeping %u", chosen,
                   picked);
    g_corridor_warned = true;
    return picked;
}

bool Launch(h::Mission_Launch::Fn original, void* mission) {
    return Hold(WML_LAUNCH, original, mission);
}
bool Prepare(h::Mission_Prepare::Fn original, void* mission) {
    return Hold(WML_PREPARE, original, mission);
}

bool Phase(h::SequenceCondition_Evaluate::Fn original, void* condition, void* context) {
    const bool result = original(condition, context);
    if (!result || !events::Has(WML_PHASE_CHANGE)) return result;
    Info info(0xFFFF, condition, context, 0);
    return !events::Veto(WML_PHASE_CHANGE, info.info);
}

// The loader keeps the pair consistent: an effect it blocked is not "removed".
uint64_t EffectApply(h::UnitEffect_Apply::Fn original, void* effect, void* unit, uint64_t a3) {
    if (events::Has(WML_UNIT_EFFECT)) {
        Info info(0xFFFF, effect, unit, 0);
        if (events::Veto(WML_UNIT_EFFECT, info.info)) {
            std::lock_guard<std::mutex> lock(g_state_mutex);
            ++g_blocked[{effect, unit}];
            return 0;
        }
    }
    return original(effect, unit, a3);
}

uint64_t EffectRemove(h::UnitEffect_Remove::Fn original, void* effect, void* unit) {
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        auto it = g_blocked.find({effect, unit});
        if (it != g_blocked.end()) {
            if (--it->second <= 0) g_blocked.erase(it);
            return 0;
        }
    }
    return original(effect, unit);
}

}  // namespace detail

// ---- safe actions ------------------------------------------------------------
void Defer(void (*fn)(void*), void* user) {
    if (!fn) return;
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    g_queue.push_back({fn, user});
}

namespace {
struct Cancel {
    void* mission;
    void* brain;
    uint32_t id;
    std::string reason;
};

// Runs at the safe point. The mission may have ended since it was asked for.
void DoCancel(void* user) {
    auto* c = static_cast<Cancel*>(user);
    void** missions = Read<void**>(c->brain, 0x78, nullptr);
    const uint32_t count = Read<uint32_t>(c->brain, 0x80, 0);
    for (uint32_t i = 0; missions && i < count && i < 4096; ++i) {
        if (Read<void*>(missions, i * sizeof(void*), nullptr) != c->mission) continue;
        if (Read<uint32_t>(c->mission, 0x20, 0) == c->id)
            wml::ai::CancelMission(g_api, c->mission, c->reason.c_str());
        break;
    }
    delete c;
}

struct Create {
    void* brain;
    void* descriptor;
};

void DoCreate(void* user) {
    const Create c = *static_cast<Create*>(user);
    delete static_cast<Create*>(user);
    char name[200];
    if (!g_api->object_is_a(c.brain, "Eugen::IA::IAStrat::TStrategeIA_Common") ||
        !std::strstr(wml::ai::ShortClass(g_api, c.descriptor, name, sizeof name),
                     "MacroActionDescriptor")) {
        g_api->log(WML_ERROR, "create_mission: not a computer player and a mission descriptor");
        return;
    }
    // A mod that creates a mission whenever one is added would never stop.
    if (g_created >= kMaxCreated) return;
    if (++g_created == kMaxCreated)
        g_api->log(WML_WARN, "create_mission: limit of %d reached for this match", kMaxCreated);
    if (const uint32_t rva = wml::ai::Locate(g_api, h::Brain_AddMission::name,
                                             h::Brain_AddMission::locator))
        reinterpret_cast<h::Brain_AddMission::Fn>(g_api->rva_to_ptr(rva))(c.brain, c.descriptor);
}

void Run(const Action& action) {
    __try {
        action.fn(action.user);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (g_api) g_api->log(WML_ERROR, "a deferred action crashed and was dropped");
    }
}
}  // namespace

void CancelMission(void* mission, const char* reason) {
    void* brain = Read<void*>(Read<void*>(mission, 0x18, nullptr), 0x18, nullptr);
    if (!brain) return;
    Defer(DoCancel, new Cancel{mission, brain, Read<uint32_t>(mission, 0x20, 0),
                               reason ? reason : "cancelled by a mod"});
}

void CreateMission(void* brain, void* descriptor) {
    if (brain && descriptor) Defer(DoCreate, new Create{brain, descriptor});
}

int UnitHealth(uint32_t unit_id, float* damage, float* max_damage) {
    static wml::UnitHealthSource source;
    static const bool found = wml::FindUnitHealth(source);
    const uint32_t index = unit_id & 0x3FFFFFFF;
    if (!found || unit_id == 0xFFFFFFFF || index >= 0x100000) return 0;
    const uint8_t* owner = Read<const uint8_t*>(source.world_owner, 0, nullptr);
    const uint8_t* world = Read<const uint8_t*>(owner, 0x30, nullptr);
    const uint8_t* records = Read<const uint8_t*>(world, source.records_offset, nullptr);
    const float taken = Read<float>(records, index * 0x20 + 4, -1.0f);
    const float most = Read<float>(records, index * 0x20 + 8, -1.0f);
    if (!(most > 0 && most < 1e6f && taken >= 0 && taken <= most * 1.01f)) return 0;
    if (damage) *damage = taken;
    if (max_damage) *max_damage = most;
    return 1;
}

void RunDeferred() {
    std::vector<Action> now;
    {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        now.swap(g_queue);
        g_last_run = GetTickCount64();
    }
    for (const Action& action : now) Run(action);
}

// ---- watching --------------------------------------------------------------
namespace {

template <class T>
uint64_t Bits(T value) {
    static_assert(sizeof(T) <= sizeof(uint64_t), "argument too large to report");
    uint64_t out = 0;
    std::memcpy(&out, &value, sizeof value);
    return out;
}

template <class P>
const std::vector<events::Watcher>* g_watchers_of = nullptr;

template <class P, class R, class... A>
R Watched(const char* class_name, R (*original)(A...), A... args) {
    const auto* watchers = g_watchers_of<P>;
    WmlEvent event{P::name, class_name, {Bits(args)...}, static_cast<int>(sizeof...(A)), 0, 0};
    events::Notify(watchers, event, WML_BEFORE);
    if constexpr (std::is_void_v<R>) {
        original(args...);
        events::Notify(watchers, event, WML_AFTER);
        if constexpr (std::is_same_v<P, h::Global_Update>) RunDeferred();
    } else {
        const R result = original(args...);
        event.result = Bits(result);
        events::Notify(watchers, event, WML_AFTER);
        return result;
    }
}

template <class P, class Fn = typename P::Fn>
struct WatchFunction;
template <class P, class R, class... A>
struct WatchFunction<P, R (*)(A...)> {
    static inline typename P::Fn original;
    static R Detour(A... args) { return Watched<P, R, A...>(nullptr, original, args...); }
};

template <class P>
struct WatchVirtual {
    template <class R, class... A>
    static R Run(int index, R (*original)(A...), A... args) {
        return Watched<P, R, A...>(P::class_at(index), original, args...);
    }
};

// ---- installation ------------------------------------------------------------
template <class P>
typename P::Fn Place(typename P::Fn detour, typename P::Fn* original) {
    if (!wml::ai::Hook<P>(g_api, detour, original)) {
        ++g_failed;
        return nullptr;
    }
    g_installed.push_back({P::name, g_api->find_function(P::locator)});
    return detour;
}

template <class P, class Handler>
void PlaceFamily() {
    const int placed = wml::ai::HookFamily<P, Handler>(g_api);
    g_failed += P::class_count - placed;
}

struct LaunchFamily {
    template <class R, class... A>
    static R Run(int, R (*original)(A...), A... args) { return detail::Launch(original, args...); }
};
struct PrepareFamily {
    template <class R, class... A>
    static R Run(int, R (*original)(A...), A... args) { return detail::Prepare(original, args...); }
};
struct PhaseFamily {
    template <class R, class... A>
    static R Run(int, R (*original)(A...), A... args) { return detail::Phase(original, args...); }
};
struct PathFamily {
    template <class R, class... A>
    static R Run(int, R (*original)(A...), A... args) {
        return detail::PathCost(original, args...);
    }
};
struct ApplyFamily {
    template <class R, class... A>
    static R Run(int, R (*original)(A...), A... args) {
        return detail::EffectApply(original, args...);
    }
};
struct RemoveFamily {
    template <class R, class... A>
    static R Run(int, R (*original)(A...), A... args) {
        return detail::EffectRemove(original, args...);
    }
};

h::Engine_Init::Fn g_engine_init;
uint64_t EngineInit(void* engine, uint64_t player, void* a3, void* a4, void* a5, void* a6) {
    detail::ForgetMatch();       // a new match: old pointers and lane ids mean nothing
    return g_engine_init(engine, player, a3, a4, a5, a6);
}

}  // namespace

bool KnownHook(const char* name) {
    if (!name) return false;
#define WML_IS(hook) \
    if (!std::strcmp(name, #hook)) return true;
    WML_FUNCTION_HOOKS(WML_IS)
    WML_VIRTUAL_HOOKS(WML_IS)
#undef WML_IS
    return false;
}

void ForEachInstalled(void (*visit)(const char* name, uint32_t rva)) {
    for (const auto& entry : g_installed) visit(entry.first, entry.second);
}

int Install(const WmlApi* api, const Limits& limits, bool any_mod_loaded) {
    detail::Configure(api, limits);
    g_failed = 0;
    g_installed.clear();

    // Decisions first, watches last: watchers see the call even when vetoed.
    if (events::Has(WML_MISSION_COUNT))
        Place<h::Brain_CountForGenerator>(detail::Count, &detail::g_count);
    if (events::Has(WML_MISSION_TYPE))
        Place<h::Brain_ProcessGenerator>(detail::Generator, &detail::g_generator);
    if (events::Has(WML_DAMAGE)) Place<h::Damage_QueueHit>(detail::Damage, &detail::g_damage);
    if (events::Has(WML_DANGER)) Place<h::Danger_AtCell>(detail::Danger, &detail::g_danger);
    if (events::Has(WML_CORRIDOR))
        Place<h::Corridor_Choose>(detail::Corridor, &detail::g_corridor);
    if (events::Has(WML_PATH_COST)) PlaceFamily<h::Path_CellCost, PathFamily>();
    if (events::Has(WML_LAUNCH)) PlaceFamily<h::Mission_Launch, LaunchFamily>();
    if (events::Has(WML_PREPARE)) PlaceFamily<h::Mission_Prepare, PrepareFamily>();
    if (events::Has(WML_PHASE_CHANGE)) PlaceFamily<h::SequenceCondition_Evaluate, PhaseFamily>();
    if (events::Has(WML_UNIT_EFFECT)) {
        PlaceFamily<h::UnitEffect_Apply, ApplyFamily>();
        PlaceFamily<h::UnitEffect_Remove, RemoveFamily>();
    }
    if (any_mod_loaded)      // marks new matches, for held missions, lanes and the queue
        Place<h::Engine_Init>(EngineInit, &g_engine_init);

    // Global_Update is also the safe point for deferred actions.
#define WML_WATCH_FUNCTION(hook)                                                     \
    g_watchers_of<h::hook> = events::Watchers(#hook);                                \
    if (g_watchers_of<h::hook> ||                                                    \
        (any_mod_loaded && std::is_same_v<h::hook, h::Global_Update>))               \
        Place<h::hook>(&WatchFunction<h::hook>::Detour, &WatchFunction<h::hook>::original);
#define WML_WATCH_VIRTUAL(hook)                       \
    g_watchers_of<h::hook> = events::Watchers(#hook); \
    if (g_watchers_of<h::hook>) PlaceFamily<h::hook, WatchVirtual<h::hook>>();
    WML_FUNCTION_HOOKS(WML_WATCH_FUNCTION)
    WML_VIRTUAL_HOOKS(WML_WATCH_VIRTUAL)
#undef WML_WATCH_FUNCTION
#undef WML_WATCH_VIRTUAL
    return g_failed;
}

}}  // namespace wml::bindings
