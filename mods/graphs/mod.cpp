// The graph runner: turns every file in <game>\wml\graphs\*.wmlgraph into mod
// behaviour at start-up. Rules use the shared decision layer and events only
// watch, so graphs cannot collide with other mods or with each other.
#include <windows.h>

#include <atomic>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>

#include <wml/wml.hpp>

#include "graph.h"

namespace {

const WmlApi* g_api;

struct Loaded {
    graph::Graph graph;
    graph::Memory memory;
};
std::vector<std::unique_ptr<Loaded>> g_graphs;

struct Binding {                    // one rule or event node, registered once
    Loaded* owner;
    const graph::Node* node;
};
std::vector<std::unique_ptr<Binding>> g_bindings;

struct Target {
    float x, y;
    uint32_t id;
};
std::mutex g_targets_mutex;
std::map<void*, Target> g_targets;       // where missions are heading, for order_units
std::atomic<unsigned long long> g_match_start{0};
std::atomic<long> g_log_budget{20000};          // lines per match

double RandomPercent() {
    thread_local std::mt19937 engine{GetCurrentThreadId() ^ static_cast<unsigned>(GetTickCount64())};
    return std::uniform_real_distribution<double>(0, 100)(engine);
}

graph::Facts BaseFacts(Binding& binding) {
    graph::Facts facts;
    const auto start = g_match_start.load();
    facts.match_seconds = start ? (GetTickCount64() - start) / 1000.0 : 0;
    facts.random_percent = RandomPercent;
    facts.memory = &binding.owner->memory;
    return facts;
}

template <class T>
T Peek(const void* base, size_t offset) {
    T value{};
    if (base) g_api->safe_read(static_cast<const uint8_t*>(base) + offset, &value, sizeof value);
    return value;
}

std::string TypeOfClass(const void* object) {
    char name[200];
    return wml::ai::ShortClass(g_api, object, name, sizeof name);
}

std::string TypeOf(const void* object) {
    char name[200];
    return graph::FriendlyType(wml::ai::ShortClass(g_api, object, name, sizeof name));
}

// ---- rules -------------------------------------------------------------------
float Adjust(const WmlDecisionInfo* info, float value, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    graph::Facts facts = BaseFacts(binding);
    facts.current = value;
    std::string type;
    if (info->subject_class) {
        type = graph::FriendlyType(info->subject_class);
        facts.mission_type = type.c_str();
        facts.player = info->player;
    }
    return static_cast<float>(graph::Decide(*binding.node, facts).number);
}

int Veto(const WmlDecisionInfo* info, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    graph::Facts facts = BaseFacts(binding);
    const std::string type = graph::FriendlyType(info->subject_class ? info->subject_class : "");
    facts.mission_type = facts.effect_type = type.c_str();
    facts.player = info->player;
    facts.first_launch = info->extra != 0;
    if (binding.node->spec->offers & graph::kUnits)
        facts.units = Peek<uint32_t>(info->subject, 0x78);
    return graph::Decide(*binding.node, facts).flag;
}

uint32_t Lane(const WmlDecisionInfo* info, uint32_t current, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    graph::Facts facts = BaseFacts(binding);
    const std::string type = graph::FriendlyType(info->subject_class ? info->subject_class : "");
    facts.mission_type = type.c_str();
    facts.player = info->player;
    facts.game_lane = current == 0xFFFFFFFFu ? -1 : current;
    const double lane = graph::Decide(*binding.node, facts).number;
    if (lane < 0) return 0xFFFFFFFFu;
    return lane < 1e6 ? static_cast<uint32_t>(lane) : current;
}

// ---- taking a mission over ------------------------------------------------------
int Claim(void* mission, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    graph::Facts facts = BaseFacts(binding);
    const std::string type = TypeOf(mission);
    facts.mission_type = type.c_str();
    facts.units = Peek<uint32_t>(mission, 0x78);
    facts.player = Peek<uint16_t>(Peek<void*>(mission, 0x18), 0x10);
    return graph::Decide(*binding.node, facts).flag;
}
// The graph's events give the orders; this only keeps the mission while it has units.
int Keep(void* mission, void*) { return Peek<uint32_t>(mission, 0x78) != 0; }

void OnLocation(const WmlEvent* event, void*) {
    void* mission = reinterpret_cast<void*>(event->args[0]);
    float xy[2];
    if (event->arg_count > 1 && g_api->safe_read(reinterpret_cast<void*>(event->args[1]), xy, sizeof xy) &&
        (xy[0] || xy[1])) {
        std::lock_guard<std::mutex> lock(g_targets_mutex);
        g_targets[mission] = {xy[0], xy[1], Peek<uint32_t>(mission, 0x20)};
    }
}

float MissionHealth(void* mission) {
    const uint32_t* ids = Peek<const uint32_t*>(mission, 0x70);
    const uint32_t count = Peek<uint32_t>(mission, 0x78);
    float total = 0;
    int read = 0;
    for (uint32_t i = 0; ids && i < count && i < 128; ++i) {
        const float health = wml::unit_health(g_api, Peek<uint32_t>(ids, i * 4));
        if (health >= 0) total += health, ++read;
    }
    return read ? total / read : -1;
}

bool TargetOf(void* mission, float& x, float& y) {
    std::lock_guard<std::mutex> lock(g_targets_mutex);
    const auto it = g_targets.find(mission);
    if (it == g_targets.end() || it->second.id != Peek<uint32_t>(mission, 0x20)) return false;
    x = it->second.x, y = it->second.y;
    return true;
}

uint32_t ViewerOf(void* mission) { return Peek<uint16_t>(Peek<void*>(mission, 0x18), 0x10); }

double Enemies(void* mission, double radius, bool at_target) {
    float x, y;
    if (!(at_target ? TargetOf(mission, x, y) : wml::mission_center(g_api, mission, x, y))) return 0;
    return wml::enemies_near(g_api, ViewerOf(mission), x, y, static_cast<float>(radius));
}

bool IsKind(uint32_t id, int kind) {
    WmlKind k;
    if (!wml::unit_kind(g_api, id, k)) return false;
    static const uint32_t flags[] = {WML_PLANE, WML_HELICOPTER, WML_INFANTRY, WML_SUPPLY, WML_COMMAND};
    if (kind < 5) return (k.flags & flags[kind]) != 0;
    if (k.flags & (WML_PLANE | WML_HELICOPTER | WML_INFANTRY | WML_SUPPLY | WML_COMMAND)) return false;
    return (k.armour >= 2) == (kind == 5);          // armoured, or other vehicle
}

double OfKind(void* mission, int kind, double radius) {
    double count = 0;
    if (radius < 0) {
        for (uint32_t i = 0; i < wml::Mission(mission).UnitCount() && i < 128; ++i)
            count += IsKind(wml::mission_unit(g_api, mission, i), kind);
        return count;
    }
    float x, y;
    if (!wml::mission_center(g_api, mission, x, y)) return 0;
    std::vector<WmlUnit> all(2048);
    const uint32_t n = g_api->list_units(static_cast<uint16_t>(ViewerOf(mission)), all.data(),
                                         static_cast<uint32_t>(all.size()));
    for (uint32_t i = 0; i < n; ++i)
        if (all[i].relation == WML_ENEMY && all[i].seen && wml::distance(x, y, all[i].x, all[i].y) <= radius)
            count += IsKind(all[i].id, kind);
    return count;
}

// ---- one-node game rules ---------------------------------------------------------
float SimpleAdjust(const WmlDecisionInfo* info, float value, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    const double percent = graph::Decide(*binding.node, BaseFacts(binding)).number;
    if (binding.node->spec->id == "simple_more_attacks" &&
        !(info->subject_class && std::strstr(info->subject_class, "Attack")))
        return value;
    return static_cast<float>(value * percent / 100);
}
int SimpleVeto(const WmlDecisionInfo* info, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    const graph::Facts facts = BaseFacts(binding);
    const double number = graph::Decide(*binding.node, facts).number;
    const char* cls = info->subject_class ? info->subject_class : "";
    if (binding.node->spec->id == "simple_ban") {
        const char* part = graph::MissionPart(binding.node->param("type"));
        return part && *part && std::strstr(cls, part) && (number <= 0 || facts.match_seconds < number * 60);
    }
    return info->extra != 0 && std::strstr(cls, "Attack") && Peek<uint32_t>(info->subject, 0x78) < number;
}
// ---- ready-made game rules -------------------------------------------------------
float PresetCount(const WmlDecisionInfo* info, float value, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    const graph::RulePreset* preset = graph::FindRule(binding.node->spec->id);
    if (!preset || !info->subject_class || !std::strstr(info->subject_class, preset->part)) return value;
    return static_cast<float>(value * graph::Decide(*binding.node, BaseFacts(binding)).number / 100);
}
int PresetVeto(const WmlDecisionInfo* info, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    const graph::RulePreset* preset = graph::FindRule(binding.node->spec->id);
    if (!preset || !info->subject_class || !std::strstr(info->subject_class, preset->part)) return 0;
    const graph::Facts facts = BaseFacts(binding);
    return facts.match_seconds < graph::Decide(*binding.node, facts).number * 60;
}

int ClaimAttack(void* mission, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    return std::strstr(TypeOfClass(mission).c_str(), "Attack") &&
           graph::Decide(*binding.node, BaseFacts(binding)).flag;
}

// ---- events ------------------------------------------------------------------
// The same order to the same mission is not sent again for a while: "under way" fires constantly.
// Events fire on the game's AI threads (as g_targets does), so the map is locked.
std::mutex g_sent_mutex;
std::map<uint64_t, ULONGLONG> g_sent;
bool JustSent(void* mission, int order, int kind, double offset_x = 0, double offset_y = 0) {
    // A different spot is a different order: a flank may follow a head-on attack at once.
    const uint32_t spot = static_cast<uint32_t>(static_cast<int>(offset_x / 1000) * 4099 +
                                                static_cast<int>(offset_y / 1000));
    const uint64_t key = (static_cast<uint64_t>(Peek<uint32_t>(mission, 0x20)) << 32) |
                         (static_cast<uint64_t>(spot & 0xFFFFF) << 12) | (static_cast<uint32_t>(order) << 4) |
                         static_cast<uint32_t>(kind + 1);
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> lock(g_sent_mutex);
    ULONGLONG& at = g_sent[key];
    if (at && now - at < 15000) return true;
    at = now;
    return false;
}
void HoldAll(void* mission) {
    for (uint32_t i = 0; i < wml::Mission(mission).UnitCount() && i < 128; ++i) {
        const uint32_t id = wml::mission_unit(g_api, mission, i);
        wml::hold_units(g_api, mission, &id, 1);
    }
}
int Never(void*, void*) { return 0; }

struct Actions : graph::Host {
    const Binding& binding;
    void* mission;
    Actions(const Binding& b, void* m) : binding(b), mission(m) {}
    void Log(const std::string& line) override {
        if (g_log_budget-- > 0)
            g_api->log(WML_INFO, "graph '%s': %s", binding.owner->graph.name.c_str(), line.c_str());
    }
    void CancelMission() override {
        if (mission) wml::cancel_mission(g_api, mission, binding.owner->graph.name.c_str());
    }
    void RepeatMission() override {
        if (!mission) return;
        const wml::Mission m(mission);
        wml::create_mission(g_api, wml::ai::Engine(m.Engine()).Brain(), m.Descriptor());
    }
    void OrderNearestEnemy(int order, double radius) override {
        float x, y;
        WmlUnit enemy;
        if (!mission || !order || !wml::mission_center(g_api, mission, x, y) ||
            !wml::enemies_near(g_api, ViewerOf(mission), x, y, static_cast<float>(radius), &enemy))
            return;
        if (JustSent(mission, order, -1)) return;
        HoldAll(mission);
        wml::order_mission(g_api, mission, static_cast<wml::Order>(order), enemy.x, enemy.y);
    }
    void Flank(int side, int width) override {
        static const float reach[] = {30000, 80000, 150000};
        if (side < 0 || width < 0) return;
        const float x = side == 0 ? -reach[width] : side == 1 ? reach[width] : 0;
        const float y = side == 2 ? -reach[width] : side == 3 ? reach[width] : 0;
        OrderUnits(graph::OrderNumber("MoveAndAttack"), x, y);
    }
    void OrderKind(int order, int kind, double offset_x, double offset_y) override {
        float x, y;
        if (!mission || !order || !TargetOf(mission, x, y)) return;
        std::vector<uint32_t> ids;
        for (uint32_t i = 0; i < wml::Mission(mission).UnitCount() && i < 128; ++i) {
            const uint32_t id = wml::mission_unit(g_api, mission, i);
            if (IsKind(id, kind)) ids.push_back(id);
        }
        if (!ids.empty() && !JustSent(mission, order, kind, offset_x, offset_y) &&
            wml::hold_units(g_api, mission, ids.data(), static_cast<uint32_t>(ids.size())))
            wml::order_units(g_api, ids.data(), static_cast<uint32_t>(ids.size()), static_cast<wml::Order>(order),
                             static_cast<float>(x + offset_x), static_cast<float>(y + offset_y));
    }
    void OrderUnits(int order, double offset_x, double offset_y) override {
        if (!mission || !order) return;
        float tx, ty;
        if (!TargetOf(mission, tx, ty)) {
            Log("no target known for this mission yet, so no order given");
            return;
        }
        if (JustSent(mission, order, -1, offset_x, offset_y)) return;
        HoldAll(mission);
        wml::order_mission(g_api, mission, static_cast<wml::Order>(order),
                           static_cast<float>(tx + offset_x),
                           static_cast<float>(ty + offset_y));
    }
};

void OnEvent(const WmlEvent* event, void* user) {
    Binding& binding = *static_cast<Binding*>(user);
    const graph::EventDef& def = *binding.node->spec->event;
    graph::Facts facts = BaseFacts(binding);
    std::vector<graph::Value> outputs(binding.node->spec->outputs.size());
    std::string mission_type, object_type, state;
    size_t next = 0;

    const std::string subject = def.subject;
    void* object = def.subject_argument >= 0 && def.subject_argument < event->arg_count
                       ? reinterpret_cast<void*>(event->args[def.subject_argument]) : nullptr;
    void* mission = nullptr;
    if (subject == "mission") {
        mission = object;
        mission_type = TypeOf(object);
        state = wml::ai::StateName(Peek<int>(object, 0x8c));
        facts.mission_type = mission_type.c_str();
        facts.state = state.c_str();
        facts.mission_id = Peek<uint32_t>(object, 0x20);
        facts.units = Peek<uint32_t>(object, 0x78);
        facts.player = Peek<uint16_t>(Peek<void*>(object, 0x18), 0x10);
        facts.mission_health = MissionHealth(object);
        float tx, ty, cx, cy;
        if (TargetOf(object, tx, ty) && wml::mission_center(g_api, object, cx, cy))
            facts.mission_distance = wml::distance(cx, cy, tx, ty);
        facts.enemies = Enemies;
        facts.of_kind = OfKind;
        facts.enemies_context = object;
        outputs[next++].text = facts.mission_type;
        outputs[next++].number = facts.units;
        outputs[next++].text = facts.state;
        outputs[next++].number = facts.player;
    } else if (subject == "brain" || subject == "engine") {
        void* engine = subject == "brain" ? Peek<void*>(object, 0x08) : object;
        void* brain = subject == "brain" ? object : Peek<void*>(object, 0x18);
        facts.player = Peek<uint16_t>(engine, 0x10);
        outputs[next++].number = facts.player;
        outputs[next++].number = Peek<uint32_t>(brain, 0x80);
    } else if (subject == "descriptor") {
        mission_type = TypeOf(object);
        facts.mission_type = mission_type.c_str();
        outputs[next++].text = facts.mission_type;
    }
    if (def.is_virtual) {
        object_type = graph::FriendlyType(event->class_name ? event->class_name : "");
        outputs[next++].text = object_type.c_str();
    }
    for (const graph::Scalar& scalar : def.scalars) {
        const uint64_t bits =
            scalar.argument >= 0 && scalar.argument < event->arg_count ? event->args[scalar.argument] : 0;
        double number;
        if (scalar.type[0] == 'f') {
            float f;
            std::memcpy(&f, &bits, sizeof f);
            number = f;
        } else {
            number = static_cast<int32_t>(bits);
        }
        outputs[next++].number = number;
    }
    if (*def.result) {
        if (def.result[0] == 'b') outputs[next].flag = (event->result & 0xFF) != 0;
        else if (def.result[0] == 'f') {
            float f;
            std::memcpy(&f, &event->result, sizeof f);
            outputs[next].number = f;
        } else {
            outputs[next].number = static_cast<int32_t>(event->result);
        }
    }
    facts.outputs = outputs.data();
    Actions actions(binding, mission);
    graph::Fire(*binding.node, facts, actions);
}

void OnMatchStart(const WmlEvent*, void*) {
    // Engine_Init runs once per computer player; start afresh only for the first.
    const auto now = GetTickCount64();
    if (now - g_match_start.load() < 10000) return;
    g_match_start = now;
    g_log_budget = 20000;
    {
        std::lock_guard<std::mutex> lock(g_sent_mutex);
        g_sent.clear();
    }
    {
        std::lock_guard<std::mutex> lock(g_targets_mutex);
        g_targets.clear();
    }
    for (auto& loaded : g_graphs) loaded->memory.Clear();
}

bool Register(Binding& binding) {
    const graph::Spec& spec = *binding.node->spec;
    if (spec.kind == graph::Kind::Event)
        return g_api->watch(spec.event->hook, spec.event->after ? WML_AFTER : WML_BEFORE, OnEvent,
                            &binding) != 0;
    const std::string& id = spec.id;
    if (id == "rule_take_over") {
        WmlMissionType type{};
        type.host = "TMacroAction_";             // any mission
        type.claim = Claim;
        type.update = Keep;
        type.user = &binding;
        return wml::custom_mission(g_api, type);
    }
    if (const graph::RulePreset* preset = graph::FindRule(id)) {
        if (preset->mode == 0) return g_api->adjust(WML_MISSION_COUNT, PresetCount, &binding);
        return g_api->veto(preset->mode == 1 ? WML_MISSION_TYPE : WML_LAUNCH, PresetVeto, &binding);
    }
    if (id == "simple_more_attacks") return g_api->adjust(WML_MISSION_COUNT, SimpleAdjust, &binding);
    if (id == "simple_damage") return g_api->adjust(WML_DAMAGE, SimpleAdjust, &binding);
    if (id == "simple_caution") return g_api->adjust(WML_PATH_COST, SimpleAdjust, &binding);
    if (id == "simple_ban") return g_api->veto(WML_MISSION_TYPE, SimpleVeto, &binding);
    if (id == "simple_wait_for") return g_api->veto(WML_LAUNCH, SimpleVeto, &binding);
    if (id == "simple_command") {
        WmlMissionType type{};
        type.host = "Attack";
        type.claim = ClaimAttack;
        type.update = Keep;
        type.user = &binding;
        return wml::custom_mission(g_api, type);
    }
    if (id == "rule_mission_count") return g_api->adjust(WML_MISSION_COUNT, Adjust, &binding);
    if (id == "rule_damage") return g_api->adjust(WML_DAMAGE, Adjust, &binding);
    if (id == "rule_danger") return g_api->adjust(WML_DANGER, Adjust, &binding);
    if (id == "rule_path_cost") return g_api->adjust(WML_PATH_COST, Adjust, &binding);
    if (id == "rule_block_mission") return g_api->veto(WML_MISSION_TYPE, Veto, &binding);
    if (id == "rule_hold_launch") return g_api->veto(WML_LAUNCH, Veto, &binding);
    if (id == "rule_hold_planning") return g_api->veto(WML_PREPARE, Veto, &binding);
    if (id == "rule_block_phase") return g_api->veto(WML_PHASE_CHANGE, Veto, &binding);
    if (id == "rule_block_effect") return g_api->veto(WML_UNIT_EFFECT, Veto, &binding);
    if (id == "rule_lane") return g_api->replace(WML_CORRIDOR, Lane, &binding);
    return false;
}

// <game>\wml\graphs\, next to the mods folder this DLL was loaded from.
std::wstring GraphFolder() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&GraphFolder), &self);
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(self, path, MAX_PATH);
    std::wstring s = path;
    s.erase(s.find_last_of(L'\\'));          // file name
    s.erase(s.find_last_of(L'\\'));          // mods
    return s + L"\\graphs\\";
}

}  // namespace

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    if (api->api_version < 5) return 0;
    const std::wstring folder = GraphFolder();
    std::set<std::wstring> files;
    WIN32_FIND_DATAW found;
    HANDLE h = FindFirstFileW((folder + L"*.wmlgraph").c_str(), &found);
    if (h != INVALID_HANDLE_VALUE) {
        do files.insert(found.cFileName); while (FindNextFileW(h, &found));
        FindClose(h);
    }

    for (const std::wstring& file : files) {            // alphabetical
        std::ifstream in(folder + file, std::ios::binary);
        const std::string source((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
        auto loaded = std::make_unique<Loaded>();
        std::string error;
        if (!graph::Parse(source, loaded->graph, error)) {
            api->log(WML_ERROR, "graph %ls not loaded: %s", file.c_str(), error.c_str());
            continue;
        }
        std::vector<const graph::Node*> nodes(loaded->graph.rules.begin(), loaded->graph.rules.end());
        nodes.insert(nodes.end(), loaded->graph.events.begin(), loaded->graph.events.end());
        int active = 0;
        for (const graph::Node* node : nodes) {
            auto binding = std::make_unique<Binding>(Binding{loaded.get(), node});
            if (Register(*binding)) {
                ++active;
                g_bindings.push_back(std::move(binding));
            } else {
                api->log(WML_WARN, "graph %ls: '%s' refused (already decided elsewhere)",
                         file.c_str(), node->spec->id.c_str());
            }
        }
        api->log(WML_INFO, "graph %ls: %d rule(s) and event(s) active", file.c_str(), active);
        g_graphs.push_back(std::move(loaded));
    }
    bool orders = false;
    for (const auto& loaded : g_graphs)
        for (const auto& node : loaded->graph.nodes)
            orders = orders || node.second.spec->id == "if_check" || graph::FindCheck(node.second.spec->id) ||
                     node.second.spec->id == "do_flank" || graph::FindOrder(node.second.spec->id) ||
                     node.second.spec->id == "order_units" ||
                     node.second.spec->id == "mission_distance" ||
                     node.second.spec->id == "enemies_at_target" || node.second.spec->id == "order_kind";
    // Giving orders needs the loader to be able to hold units. This type takes over nothing;
    // registering it is what puts that in place.
    bool commands = false;
    for (const auto& loaded : g_graphs)
        for (const auto& node : loaded->graph.nodes) {
            const std::string& id = node.second.spec->id;
            commands = commands || graph::FindOrder(id) || id == "do_flank" || id.rfind("order_", 0) == 0;
        }
    if (commands && api->api_version >= 10) {
        static WmlMissionType type{};
        type.host = "Attack";
        type.claim = Never;
        type.update = Never;
        wml::custom_mission(api, type);
    }
    orders = orders || commands;
    if (orders && !api->watch("Mission_GetLocation", WML_AFTER, OnLocation, nullptr)) return 0;
    if (!g_graphs.empty() && !api->watch("Engine_Init", WML_BEFORE, OnMatchStart, nullptr)) return 0;
    return 1;
}
