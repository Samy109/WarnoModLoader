#include "bindings.h"

#include <windows.h>

#include <cstring>
#include <map>
#include <memory>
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
struct Owned {
    size_t type;
    uint32_t id;
};
std::map<void*, Owned> g_owned;                 // AI thread only
std::map<uint32_t, void*> g_claimed;            // unit index -> owning mission
std::map<uint32_t, std::pair<void*, uint32_t>> g_ordered;   // unit index -> mission and its id
struct Orders {
    std::vector<uint32_t> units;
    int order;
    float position[3];
};
std::vector<std::unique_ptr<Orders>> g_pending;     // guarded by g_queue_mutex
int g_orders_logged = 0, g_dropped = 0;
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
            g_pending.clear();
            g_orders_logged = g_dropped = 0;
            g_owned.clear();
            g_claimed.clear();
            g_ordered.clear();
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

// ---- orders and custom missions ----------------------------------------------
// Orders are carried out the way the computer player does it: the same function,
// from inside its own order step (unit handles only resolve on that thread).
using Execute = void (*)(const void* units, const void* targets, const float* position,
                         uint64_t unused, const void* params);
using AiQueue = void (*)(void* queue, void* components, uint64_t flag);
using ValidHandle = uint64_t (*)(const uint64_t* handle);
using AiOrder = uint64_t (*)(void* queue, void* components, const uint8_t* request, uint64_t flag);

// Only read for the default order settings it points to.
const char* const kOrderDefaults =
    "sig:55 41 57 41 56 41 54 56 57 53 48 81 EC A0 00 00 00 48 8D AC 24 80 00 00 00 48 C7 45 18 "
    "FE FF FF FF 4C 89 CE 4C 89 C7 48 89 D3 49 89 CF 48 8B 05";
const char* const kExecuteOrder =
    "sig:55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC A8 00 00 00 48 8D AC 24 80 00 00 00 48 C7 "
    "45 20 FE FF FF FF 4C 89 CF 4C 89 C3 48 89 55 F8 49 89 CC";
const char* const kAiQueue =
    "sig:55 41 57 41 56 41 55 41 54 56 57 53 48 83 EC 58 48 8D 6C 24 50 48 C7 45 00 FE FF FF FF "
    "44 88 45 FF 48 89 55 B8 48 89 CE 48 83 EC 20 E8 ?? ?? ?? ??";
const char* const kValidHandle =
    "sig:55 56 57 53 48 83 EC 28 48 8D 6C 24 20 48 8B 31 48 83 FE FF 74 71 48 89 F7 48 C1 EF 20 40 "
    "0F B6 DF E8 ?? ?? ?? ??";
const char* const kAiOrder =
    "sig:55 41 57 41 56 41 54 56 57 53 48 81 EC E0 00 00 00 48 8D AC 24 80 00 00 00 45 89 CC 4C 89 "
    "C6 48 89 D3 4D 8D 78 20 E8 ?? ?? ?? ??";

const uint8_t* g_order_defaults = nullptr;
Execute g_execute = nullptr;
ValidHandle g_valid = nullptr;
AiQueue g_ai_queue = nullptr;
AiOrder g_ai_order = nullptr;
bool g_orders_ready = false;

std::vector<WmlMissionType> g_types;

std::vector<uint32_t> UnitsOf(void* mission) {
    std::vector<uint32_t> units;
    const uint32_t* ids = Read<const uint32_t*>(mission, 0x70, nullptr);
    const uint32_t count = Read<uint32_t>(mission, 0x78, 0);
    for (uint32_t i = 0; ids && i < count && i < 512; ++i)
        units.push_back(Read<uint32_t>(ids, i * 4, 0xFFFFFFFF));
    return units;
}

bool StillOwns(void* mission, uint32_t index) {
    const auto it = g_owned.find(mission);
    if (it == g_owned.end() || Read<uint32_t>(mission, 0x20, 0) != it->second.id ||
        Read<int>(mission, 0x8c, 0) != static_cast<int>(wml::ai::MissionState::Running))
        return false;
    for (uint32_t id : UnitsOf(mission))
        if ((id & 0x3FFFFFFF) == index) return true;
    return false;
}

// The computer's own order for one unit: dropped while a custom mission holds it.
uint64_t OnAiOrder(void* queue, void* components, const uint8_t* request, uint64_t flag) {
    const auto it = g_claimed.find(Read<uint32_t>(request, 0x20, 0xFFFFFFFF) & 0x3FFFFFFF);
    if (it != g_claimed.end()) {
        if (StillOwns(it->second, it->first)) {
            if (++g_dropped == 1) g_api->log(WML_DEBUG, "orders: first of the computer's own orders dropped");
            return 1;                                            // "done"
        }
        g_claimed.erase(it);
    }
    const auto held = g_ordered.find(Read<uint32_t>(request, 0x20, 0xFFFFFFFF) & 0x3FFFFFFF);
    if (held != g_ordered.end()) {
        void* mission = held->second.first;
        if (Read<uint32_t>(mission, 0x20, 0) == held->second.second) {
            for (uint32_t id : UnitsOf(mission))
                if ((id & 0x3FFFFFFF) == held->first) return 1;  // still held: "done"
        }
        g_ordered.erase(held);                                   // left the mission
    }
    return g_ai_order(queue, components, request, flag);
}

// Mod code is isolated here too: a mission type that crashes is switched off instead of
// ending the game, and its missions end.
bool CallMission(int (*fn)(void*, void*), void* mission, void* user, int* answer) {
    __try {
        *answer = fn(mission, user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallStart(void (*fn)(void*, void*), void* mission, void* user) {
    __try {
        fn(mission, user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void SwitchOff(size_t type, const char* where) {
    if (!g_types[type].update) return;
    g_types[type].update = nullptr;
    g_api->log(WML_ERROR, "a custom mission type for '%s' crashed in %s and is switched off", g_types[type].host,
               where);
}

void RunMission(void* mission, size_t type) {
    for (uint32_t id : UnitsOf(mission)) g_claimed[id & 0x3FFFFFFF] = mission;
    const WmlMissionType& t = g_types[type];
    int more = 0;
    if (t.update && !CallMission(t.update, mission, t.user, &more)) {
        SwitchOff(type, "update");
        more = 0;
    }
    if (!more) {
        CancelMission(mission, "custom mission finished");
        g_owned.erase(mission);
    }
}

bool Owns(void* mission) {
    const auto it = g_owned.find(mission);
    return it != g_owned.end() && it->second.id == Read<uint32_t>(mission, 0x20, 0);
}

bool TryClaim(void* mission) {
    char name[200];
    const char* cls = wml::ai::ShortClass(g_api, mission, name, sizeof name);
    for (size_t i = 0; i < g_types.size(); ++i) {
        const WmlMissionType& t = g_types[i];
        if (!t.update || !std::strstr(cls, t.host)) continue;
        int wanted = 1;
        if (t.claim && !CallMission(t.claim, mission, t.user, &wanted)) {
            SwitchOff(i, "claim");
            continue;
        }
        if (!wanted) continue;
        g_owned[mission] = {i, Read<uint32_t>(mission, 0x20, 0)};
        for (uint32_t id : UnitsOf(mission)) g_claimed[id & 0x3FFFFFFF] = mission;
        if (t.start && !CallStart(t.start, mission, t.user)) {
            SwitchOff(i, "start");
            g_owned.erase(mission);
            return false;                       // the game runs it after all
        }
        return true;
    }
    return false;
}

struct CustomLaunch {
    template <class R, class... A>
    static R Run(int, R (*original)(A...), A... args) {
        void* mission = Self(args...);
        if (Owns(mission) || TryClaim(mission)) return static_cast<R>(1);   // launched
        return original(args...);
    }
    template <class... A>
    static void* Self(void* self, A...) { return self; }
};
struct CustomRunning {
    template <class R, class... A>
    static R Run(int, R (*original)(A...), A... args) {
        void* mission = CustomLaunch::Self(args...);
        if (!Owns(mission)) return original(args...);
        RunMission(mission, g_owned[mission].type);
        if constexpr (!std::is_void_v<R>) return static_cast<R>(1);
    }
};



void Send(const Orders* o) {
    static wml::UnitHealthSource source;
    static const bool found = wml::FindUnitHealth(source);
    if (!found) return;
    const uint8_t* owner = Read<const uint8_t*>(source.world_owner, 0, nullptr);
    const uint8_t* world = Read<const uint8_t*>(owner, 0x30, nullptr);
    const uint64_t* handles = Read<const uint64_t*>(world, 0x330, nullptr);
    const uint32_t known = Read<uint32_t>(world, 0x338, 0);
    std::vector<uint64_t> units;
    for (uint32_t id : o->units) {
        const uint32_t index = id & 0x3FFFFFFF;
        if (id == 0xFFFFFFFF || !handles || index >= known) continue;
        const uint64_t handle = Read<uint64_t>(handles, index * 8ull, ~0ull);
        // Dead and recycled units no longer resolve.
        if (handle != ~0ull && ((handle >> 32) & 0xFF) == 0 && (g_valid(&handle) & 0xFF))
            units.push_back(handle);
    }
    if (units.empty()) return;
    const struct { const uint64_t* data; uint64_t count; } list{units.data(), units.size()};
    // Order settings, as the game's scripted "give order" action fills them.
    struct { uint32_t head[4]; uint32_t order, two, flags; } params{{0, 0, 0, 0}, 0, 2, 0x232};
    params.order = static_cast<uint32_t>(o->order);
    // The first 16 bytes are a game default, addressed from inside another function.
    if (g_order_defaults && !std::memcmp(g_order_defaults + 0x65, "\x48\x8D\x15", 3)) {
        int32_t rel;
        std::memcpy(&rel, g_order_defaults + 0x68, 4);
        g_api->safe_read(g_order_defaults + 0x6C + rel, params.head, sizeof params.head);
    }
    const struct { const uint64_t* data; uint64_t count; } targets{nullptr, 0};
    if (g_orders_logged < 20) {
        ++g_orders_logged;
        g_api->log(WML_DEBUG, "orders: sending %d to %u unit(s) at %.0f, %.0f", o->order,
                   static_cast<unsigned>(units.size()), o->position[0], o->position[1]);
    }
    g_execute(&list, &targets, o->position, 0x7F8000007F800000ull, &params);
}

// One computer player's order step: its orders first, then ours.
void OnAiQueue(void* queue, void* components, uint64_t flag) {
    g_ai_queue(queue, components, flag);
    std::vector<std::unique_ptr<Orders>> now;
    {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        now.swap(g_pending);
    }
    for (const auto& o : now) Send(o.get());
}

// ---- the unit panel -----------------------------------------------------------
// The in-game panel for a selected unit can find a weapon whose description has no
// details, and reads them anyway. It already knows how to show "no weapon", so a
// weapon like that is shown that way instead of crashing the game.
using WeaponPanel = void (*)(void* panel, void* info);
const char* const kWeaponPanel =
    "sig:55 41 57 41 56 41 54 56 57 53 48 83 EC 50 48 8D 6C 24 50 0F 29 7D F0 0F 29 75 E0 48 89 CE "
    "48 8B 5A 08 48 85 DB 0F 84 AA 01 00 00";
WeaponPanel g_weapon_panel = nullptr;

bool TryPanel(void* panel, void* info) {
    __try {
        g_weapon_panel(panel, info);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                 : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

void OnWeaponPanel(void* panel, void* info) {
    if (TryPanel(panel, info)) return;
    uint64_t empty[8] = {};
    g_api->safe_read(info, empty, sizeof empty);
    empty[1] = 0;                                   // "no weapon"
    TryPanel(panel, empty);
    static bool said = false;
    if (!said) g_api->log(WML_WARN, "unit panel: showed a weapon with no details as empty (the game would have crashed)");
    said = true;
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

bool AddMissionType(const WmlMissionType& type) {
    if (!type.host || !*type.host || !type.update) return false;
    g_types.push_back(type);
    return true;
}

void ResetMissionTypes() {
    g_types.clear();
    g_owned.clear();
    g_claimed.clear();
    g_ordered.clear();
}

int HoldUnits(void* mission, const uint32_t* unit_ids, uint32_t count) {
    if (!g_ai_order || !mission || !unit_ids) return 0;
    const uint32_t id = Read<uint32_t>(mission, 0x20, 0);
    for (uint32_t i = 0; i < count && i < 512; ++i) g_ordered[unit_ids[i] & 0x3FFFFFFF] = {mission, id};
    return 1;
}

void OrderUnits(const uint32_t* unit_ids, uint32_t count, int order, float x, float y, float z) {
    if (!unit_ids || !count || count > 512 || order <= 0 || order >= 50) return;
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    if (!g_orders_ready) return;
    if (g_pending.size() < 4096) {
        g_pending.emplace_back(new Orders{{unit_ids, unit_ids + count}, order, {x, y, z}});
        return;
    }
    static bool said = false;
    if (!said) g_api->log(WML_WARN, "orders: too many at once, some were dropped");
    said = true;
}

// ---- where units are ----------------------------------------------------------
// The AI's world holds one array per unit property, all indexed by unit number.
// These offsets are those of the tested build, so other builds report nothing.
namespace {
struct World {
    const uint8_t* shared = nullptr;     // the owner object: relations between players
    const uint8_t* world = nullptr;
};
bool FindWorld(World& out) {
    static wml::UnitHealthSource source;
    static const bool found = wml::FindUnitHealth(source);
    if (!found || !g_api || g_api->game_build() != wml::ai::kGameBuild) return false;
    out.shared = Read<const uint8_t*>(source.world_owner, 0, nullptr);
    out.world = Read<const uint8_t*>(out.shared, 0x30, nullptr);
    return out.world != nullptr;
}
bool Describe(const World& w, uint32_t id, uint16_t viewer, WmlUnit& out) {
    const uint32_t index = id & 0x3FFFFFFF;
    if (id == 0xFFFFFFFF || index >= Read<uint32_t>(w.world, 0x338, 0) || viewer >= 64) return false;
    const uint8_t* positions = Read<const uint8_t*>(w.world, 0x1B8, nullptr);
    const uint8_t* owners = Read<const uint8_t*>(w.world, 0x218, nullptr);
    const uint8_t* sight = Read<const uint8_t*>(w.world, 0x290, nullptr);
    float p[3];
    if (!positions || !owners || !g_api->safe_read(positions + index * 12ull, p, sizeof p))
        return false;
    out = WmlUnit{id, Read<uint16_t>(owners, index * 4ull, 0xFFFF), 0, 0, p[0], p[1], p[2], -1};
    // Units not yet on the map (still being brought in, for one) read as 0, 0.
    if (out.owner >= 64 || !(p[0] == p[0] && p[1] == p[1]) || (p[0] == 0 && p[1] == 0))
        return false;
    const uint8_t* relations = Read<const uint8_t*>(w.shared, 0x168, nullptr);
    const uint8_t* row = Read<const uint8_t*>(relations, viewer * 0x18ull, nullptr);
    out.relation = static_cast<uint16_t>(Read<int>(row, out.owner * 4ull, 0));
    const uint8_t* seen_by = Read<const uint8_t*>(sight, index * 0x18ull, nullptr);
    out.seen = Read<int>(seen_by, viewer * 4ull, 0) > 0;
    float damage = 0, most = 0;
    if (UnitHealth(id, &damage, &most)) out.health = 1 - damage / most;
    return true;
}
}  // namespace

// The game keeps a table of part names ("modules"); each unit's descriptor has one
// bit per part it has.
const char* const kModuleLookup =
    "sig:55 41 56 56 57 53 48 83 EC 20 48 8D 6C 24 20 48 89 CE 48 8B 3D ?? ?? ?? ?? 48 85 FF 74 2D "
    "4C 8D 35 ?? ?? ?? ?? 31 DB";

struct PartBits {
    int bit[6] = {-1, -1, -1, -1, -1, -1};       // in WmlKindFlags order
    bool complete = false;
};

const PartBits& Parts() {
    static PartBits parts;
    if (parts.complete) return parts;
    const uint32_t rva = g_api->find_function(kModuleLookup);
    const uint8_t* code = rva ? static_cast<const uint8_t*>(g_api->rva_to_ptr(rva)) : nullptr;
    int32_t count_rel, table_rel;
    if (!code || !g_api->safe_read(code + 21, &count_rel, 4) || !g_api->safe_read(code + 33, &table_rel, 4))
        return parts;
    const uint64_t count = Read<uint64_t>(code + 25 + count_rel, 0, 0);
    const uint8_t* table = code + 37 + table_rel;
    static const char* const names[6] = {"::TAirplaneModule]",      "::THelicopterMovementModule]",
                                         "::TInfantrySquadModule]", "::TSupplyModule",
                                         "::TCommanderModule]",     "::TTransporterModule]"};
    for (uint64_t i = 0; i < count && i < 256; ++i) {
        const char* name = Read<const char*>(table, i * 16, nullptr);
        char text[200] = {};
        if (!name || !g_api->safe_read(name, text, 120)) {
            if (!name || !g_api->safe_read(name, text, 60)) continue;
        }
        for (int part = 0; part < 6; ++part)
            if (std::strstr(text, names[part])) parts.bit[part] = Read<uint8_t>(table, i * 16 + 8, 0);
    }
    int found = 0;
    for (int part = 0; part < 6; ++part) found += parts.bit[part] >= 0;
    parts.complete = found >= 4;            // names register as the game first uses them
    return parts;
}

// The game tells five kinds of target apart: ground, two kinds of helicopter, aircraft and
// projectiles. Mods see 1 ground, 2 helicopter, 3 aircraft and 0 for anything else.
int Target(uint8_t game) {
    static const int to[5] = {0, 1, 2, 2, 3};
    return game < 5 ? to[game] : 0;
}

int UnitKind(uint32_t unit_id, WmlKind* out) {
    World w;
    const uint32_t index = unit_id & 0x3FFFFFFF;
    if (!out || !FindWorld(w) || unit_id == 0xFFFFFFFF || index >= Read<uint32_t>(w.world, 0x338, 0))
        return 0;
    const uint8_t* descriptors = Read<const uint8_t*>(w.world, 0x230, nullptr);
    const uint8_t* descriptor = Read<const uint8_t*>(descriptors, index * 8ull, nullptr);
    if (!descriptor) return 0;
    *out = WmlKind{};
    const PartBits& parts = Parts();
    for (int part = 0; part < 6; ++part) {
        const int bit = parts.bit[part];
        if (bit >= 0 && (Read<uint32_t>(descriptor, 0x50 + (bit >> 5) * 4, 0) >> (bit & 31) & 1))
            out->flags |= 1u << part;
    }
    const uint8_t* armour = Read<const uint8_t*>(w.world, 0x158, nullptr);
    out->armour = Read<int32_t>(armour, index * 8ull + 4, 0);
    const uint8_t* categories = Read<const uint8_t*>(w.world, 0x68, nullptr);
    out->category = Target(Read<uint8_t>(categories, index * 2ull, 0));
    const uint8_t* arsenal = Read<const uint8_t*>(w.world, 0x608, nullptr);
    const uint8_t* weapons = Read<const uint8_t*>(arsenal, index * 0x2E8ull, nullptr);
    const uint32_t count = Read<uint32_t>(arsenal, index * 0x2E8ull + 8, 0);
    for (uint32_t i = 0; weapons && i < count && i < 32; ++i) {
        const float range = Read<float>(weapons, i * 0x78ull + 0x28, 0);
        const int against = Target(Read<uint8_t>(weapons, i * 0x78ull + 0x6C, 0));
        if (against && range > out->range[against] && range < 1e8f) out->range[against] = range;
    }
    return 1;
}

int UnitInfo(uint32_t unit_id, uint16_t viewer, WmlUnit* out) {
    World w;
    return out && FindWorld(w) && Describe(w, unit_id, viewer, *out);
}

uint32_t ListUnits(uint16_t viewer, WmlUnit* out, uint32_t room) {
    World w;
    if (!out || !FindWorld(w)) return 0;
    const uint32_t* ids = Read<const uint32_t*>(w.world, 0x358, nullptr);
    const uint32_t count = Read<uint32_t>(w.world, 0x360, 0);
    uint32_t written = 0;
    for (uint32_t i = 0; ids && i < count && i < 8192 && written < room; ++i)
        if (Describe(w, Read<uint32_t>(ids, i * 4ull, 0xFFFFFFFF), viewer, out[written])) ++written;
    return written;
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

    // Orders need functions that have no named hook.
    g_orders_ready = false;
    if (any_mod_loaded) {
        const auto at = [&](const char* locator) -> void* {
            const uint32_t rva = api->find_function(locator);
            return rva ? api->rva_to_ptr(rva) : nullptr;
        };
        g_order_defaults = static_cast<const uint8_t*>(at(kOrderDefaults));
        g_execute = reinterpret_cast<Execute>(at(kExecuteOrder));
        g_valid = reinterpret_cast<ValidHandle>(at(kValidHandle));
        const uint32_t step = api->find_function(kAiQueue);
        g_orders_ready = g_execute && g_valid && step &&
                         api->hook_function(step, reinterpret_cast<void*>(&OnAiQueue),
                                            reinterpret_cast<void**>(&g_ai_queue));
        if (!g_orders_ready) api->log(WML_WARN, "unit orders are not available on this game version");
    }
    if (any_mod_loaded) {
        const uint32_t panel = api->find_function(kWeaponPanel);
        if (!panel || !api->hook_function(panel, reinterpret_cast<void*>(&OnWeaponPanel),
                                          reinterpret_cast<void**>(&g_weapon_panel)))
            api->log(WML_WARN, "unit panel safeguard is not available on this game version");
    }

    // Custom missions go in first, so that holds and watchers wrap around them.
    if (!g_types.empty()) {
        const uint32_t ai = api->find_function(kAiOrder);
        if (g_orders_ready && ai &&
            api->hook_function(ai, reinterpret_cast<void*>(&OnAiOrder),
                               reinterpret_cast<void**>(&g_ai_order))) {
            PlaceFamily<h::Mission_Launch, CustomLaunch>();
            PlaceFamily<h::Mission_UpdateRunning, CustomRunning>();
        } else {
            api->log(WML_ERROR, "custom missions are not available on this game version");
            ++g_failed;
        }
    }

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
    if (any_mod_loaded)      // marks new matches, for held missions, lanes, claims and the queue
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
