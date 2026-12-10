// Node graphs: a mod described as boxes and wires instead of code.
// This header is the whole language - parsing, checking and running - with no
// game or loader dependency, so it can be tested on its own.
//
// Two ways a graph acts:
//   * a RULE answers a question the game asks (how many missions? hold this
//     attack?). It has one data input and no execution wires.
//   * an EVENT (one per named hook) starts an execution wire that runs through
//     flow nodes (if, sequence, do once...) into actions (log, cancel, set a
//     variable).
//
// File format (UTF-8, one statement per line):
//     wmlgraph 1
//     name <text>
//     node <id> <type> [key=value ...]     keys: parameters, or literal inputs
//     link <from id> <output> <to id> <input>
// Execution wires use the input name "exec". Values containing spaces are
// written "like this"; \" and \\ are escapes.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace graph {

enum class Type { Number, Bool, Text };
enum class Kind { Value, Rule, Event, Flow, Action };

// Facts a rule or event can offer to the nodes feeding it.
enum Fact : uint32_t {
    kCurrent = 1,
    kMissionType = 2,
    kUnits = 4,
    kFirstLaunch = 8,
    kPlayer = 16,
    kState = 32,
    kGameLane = 64,
    kEffectType = 128,
};

struct Port {
    std::string name;
    Type type;
};

// ---- event definitions, generated from the loader's hook list -----------------
struct Scalar {
    const char* name;
    const char* type;      // "int" or "float"
    int argument;
};
struct EventDef {
    const char* hook;
    bool after;            // watch after the call (the result is wanted)
    const char* subject;   // "mission", "brain", "engine", "descriptor" or ""
    int subject_argument;
    bool is_virtual;       // the object's class is known
    std::vector<Scalar> scalars;
    const char* result;    // "bool", "int", "float" or ""
};

inline const std::vector<EventDef>& EventDefs() {
    static const std::vector<EventDef> defs = {
#include "events.inc"
    };
    return defs;
}

struct Spec {
    std::string id;
    Kind kind = Kind::Value;
    std::vector<Port> inputs;
    std::vector<Port> outputs;            // data outputs
    std::vector<std::string> exec_out;
    uint32_t needs = 0;                   // fact required (value and action nodes)
    uint32_t offers = 0;                  // facts offered (rules and events)
    const EventDef* event = nullptr;
    bool exec_in() const { return kind == Kind::Flow || kind == Kind::Action; }
};

// Ready-made forms of a question, an order or a game rule. The editor lists the same ids.
// what: 0 enemies nearby, 1 enemies at target, 2 health %, 3 units, 4 minutes, 5 distance in thousands,
//       6 chance %, 7 own units of a kind, 8 enemies of a kind nearby
struct CheckPreset { const char* id; int what; bool less; int kind; };
inline constexpr CheckPreset kChecks[] = {
    {"if_enemies_near", 0, false, 0},    {"if_enemies_few", 0, true, 0},
    {"if_target_defended", 1, false, 0}, {"if_target_open", 1, true, 0},
    {"if_health_below", 2, true, 0},     {"if_health_above", 2, false, 0},
    {"if_units_below", 3, true, 0},      {"if_units_above", 3, false, 0},
    {"if_after_minute", 4, false, 0},    {"if_before_minute", 4, true, 0},
    {"if_target_far", 5, false, 0},      {"if_target_close", 5, true, 0},
    {"if_chance", 6, false, 0},
    {"if_have_infantry", 7, false, 2},   {"if_have_armour", 7, false, 5},
    {"if_have_helicopters", 7, false, 1},
    {"if_enemy_infantry", 8, false, 2},  {"if_enemy_armour", 8, false, 5},
    {"if_enemy_helicopters", 8, false, 1}, {"if_enemy_planes", 8, false, 0}};

struct OrderPreset { const char* id; const char* order; int kind; };   // kind -1 = every unit
inline constexpr OrderPreset kOrders[] = {
    {"do_attack_target", "MoveAndAttack", -1},      {"do_rush_target", "FastMoveAndAttack", -1},
    {"do_careful_advance", "SmartMoveAndAttack", -1}, {"do_move_target", "Move", -1},
    {"do_quick_move", "QuickMove", -1},             {"do_stop", "Stop", -1},
    {"do_smoke_target", "ShootOnPositionSmoke", -1}, {"do_shell_target", "ShootOnPosition", -1},
    {"do_smoke_self", "ShootDefensiveSmoke", -1},   {"do_assault_town", "AssaultDistrict", -1},
    {"do_enter_buildings", "EnterDistrict", -1},    {"do_unload", "UnloadAtPosition", -1},
    {"do_infantry_attack", "MoveAndAttack", 2},     {"do_infantry_buildings", "EnterDistrict", 2},
    {"do_armour_lead", "FastMoveAndAttack", 5},     {"do_armour_shell", "ShootOnPosition", 5},
    {"do_vehicles_attack", "MoveAndAttack", 6},     {"do_helicopters_strike", "MoveAndAttack", 1},
    {"do_command_hold", "Stop", 4},                 {"do_supply_hold", "Stop", 3}};

// mode: 0 percent of the missions of that kind, 1 none for N minutes, 2 attacks launch only after minute N
struct RulePreset { const char* id; int mode; const char* part; };
inline constexpr RulePreset kRules[] = {
    {"simple_more_defences", 0, "Defense"},  {"simple_more_airstrikes", 0, "AirStrike"},
    {"simple_more_artillery", 0, "Artillery"}, {"simple_more_recon", 0, "AirReco"},
    {"simple_quiet_start", 1, "Attack"},     {"simple_launch_after", 2, "Attack"}};

inline const CheckPreset* FindCheck(const std::string& id) {
    for (const CheckPreset& c : kChecks)
        if (id == c.id) return &c;
    return nullptr;
}
inline const OrderPreset* FindOrder(const std::string& id) {
    for (const OrderPreset& o : kOrders)
        if (id == o.id) return &o;
    return nullptr;
}
inline const RulePreset* FindRule(const std::string& id) {
    for (const RulePreset& r : kRules)
        if (id == r.id) return &r;
    return nullptr;
}

inline std::vector<Spec> BuildSpecs() {
    using T = Type;
    std::vector<Spec> out;
    const auto value = [&](const char* id, T type, std::vector<Port> inputs = {},
                           uint32_t needs = 0) {
        Spec s;
        s.id = id;
        s.inputs = std::move(inputs);
        s.outputs = {{"out", type}};
        s.needs = needs;
        out.push_back(std::move(s));
    };
    const auto rule = [&](const char* id, T type, uint32_t offers) {
        Spec s;
        s.id = id;
        s.kind = Kind::Rule;
        s.inputs = {{type == T::Bool ? "when" : "value", type}};
        s.offers = offers;
        out.push_back(std::move(s));
    };
    const auto step = [&](const char* id, Kind kind, std::vector<Port> inputs,
                          std::vector<std::string> exec_out, uint32_t needs = 0) {
        Spec s;
        s.id = id;
        s.kind = kind;
        s.inputs = std::move(inputs);
        s.exec_out = std::move(exec_out);
        s.needs = needs;
        out.push_back(std::move(s));
    };
    const std::vector<Port> ab = {{"a", T::Number}, {"b", T::Number}};
    const std::vector<Port> one = {{"a", T::Number}};
    const std::vector<Port> flags = {{"a", T::Bool}, {"b", T::Bool}};

    // constants and facts
    value("number", T::Number);
    value("text", T::Text);
    value("bool", T::Bool);
    value("current", T::Number, {}, kCurrent);
    value("mission_type", T::Text, {}, kMissionType);
    value("units", T::Number, {}, kUnits);
    value("first_launch", T::Bool, {}, kFirstLaunch);
    value("player", T::Number, {}, kPlayer);
    value("state", T::Text, {}, kState);
    value("game_lane", T::Number, {}, kGameLane);
    value("effect_type", T::Text, {}, kEffectType);
    value("mission_health", T::Number, {}, kState);
    value("mission_distance", T::Number, {}, kState);
    value("units_of_kind", T::Number, {}, kState);
    value("enemies_of_kind", T::Number, {{"radius", T::Number}}, kState);
    value("enemies_near", T::Number, {{"radius", T::Number}}, kState);
    value("enemies_at_target", T::Number, {{"radius", T::Number}}, kState);
    value("match_seconds", T::Number);
    value("chance", T::Bool, {{"percent", T::Number}});
    value("random_number", T::Number, {{"low", T::Number}, {"high", T::Number}});
    // maths
    for (const char* id : {"add", "subtract", "multiply", "divide", "remainder", "power", "min",
                           "max"})
        value(id, T::Number, ab);
    for (const char* id : {"negate", "absolute", "round", "round_down", "round_up"})
        value(id, T::Number, one);
    value("clamp", T::Number, {{"a", T::Number}, {"low", T::Number}, {"high", T::Number}});
    // conditionals
    for (const char* id : {"greater", "less", "at_least", "at_most", "equal", "not_equal"})
        value(id, T::Bool, ab);
    value("between", T::Bool, {{"a", T::Number}, {"low", T::Number}, {"high", T::Number}});
    value("text_is", T::Bool, {{"text", T::Text}, {"value", T::Text}});
    value("text_contains", T::Bool, {{"text", T::Text}, {"part", T::Text}});
    value("and", T::Bool, flags);
    value("or", T::Bool, flags);
    value("xor", T::Bool, flags);
    value("not", T::Bool, {{"a", T::Bool}});
    value("pick", T::Number, {{"if", T::Bool}, {"then", T::Number}, {"else", T::Number}});
    value("pick_text", T::Text, {{"if", T::Bool}, {"then", T::Text}, {"else", T::Text}});
    value("pick_flag", T::Bool, {{"if", T::Bool}, {"then", T::Bool}, {"else", T::Bool}});
    // variables ("slot" 0 is one shared value; wire a player number for one each)
    value("get_number", T::Number, {{"slot", T::Number}});
    value("get_flag", T::Bool, {{"slot", T::Number}});
    value("get_text", T::Text, {{"slot", T::Number}});
    step("set_number", Kind::Action, {{"slot", T::Number}, {"value", T::Number}}, {"then"});
    step("add_number", Kind::Action, {{"slot", T::Number}, {"amount", T::Number}}, {"then"});
    step("set_flag", Kind::Action, {{"slot", T::Number}, {"value", T::Bool}}, {"then"});
    step("set_text", Kind::Action, {{"slot", T::Number}, {"value", T::Text}}, {"then"});
    // flow control
    step("branch", Kind::Flow, {{"if", T::Bool}}, {"true", "false"});
    step("sequence", Kind::Flow, {}, {"1", "2", "3"});
    step("do_once", Kind::Flow, {}, {"then"});
    step("every_nth", Kind::Flow, {{"n", T::Number}}, {"then"});
    step("cooldown", Kind::Flow, {{"seconds", T::Number}}, {"then"});
    // actions
    step("log", Kind::Action, {{"value", T::Number}}, {"then"});
    step("log_text", Kind::Action, {{"text", T::Text}}, {"then"});
    step("cancel_mission", Kind::Action, {}, {"then"}, kState);
    step("repeat_mission", Kind::Action, {}, {"then"}, kState);
    step("order_nearest_enemy", Kind::Action, {{"radius", T::Number}}, {"then"}, kState);
    step("order_kind", Kind::Action, {{"offset_x", T::Number}, {"offset_y", T::Number}}, {"then"},
         kState);
    step("order_units", Kind::Action, {{"offset_x", T::Number}, {"offset_y", T::Number}}, {"then"},
         kState);
    // plain-language When / If / Do
    step("if_check", Kind::Flow, {{"value", T::Number}}, {"true", "false"}, kState);
    step("if_mission", Kind::Flow, {}, {"true", "false"}, kMissionType);
    step("do_flank", Kind::Action, {}, {"then"}, kState);
    rule("simple_more_attacks", T::Number, 0);
    rule("simple_wait_for", T::Number, 0);
    rule("simple_ban", T::Number, 0);
    rule("simple_damage", T::Number, 0);
    rule("simple_caution", T::Number, 0);
    rule("simple_command", T::Bool, 0);
    for (const CheckPreset& c : kChecks)
        step(c.id, Kind::Flow, {{"value", T::Number}}, {"true", "false"}, kState);
    for (const OrderPreset& o : kOrders) step(o.id, Kind::Action, {}, {"then"}, kState);
    for (const RulePreset& r : kRules) rule(r.id, T::Number, 0);
    // rules
    rule("rule_mission_count", T::Number, kCurrent | kMissionType | kPlayer);
    rule("rule_block_mission", T::Bool, kMissionType | kPlayer);
    rule("rule_hold_launch", T::Bool, kMissionType | kUnits | kFirstLaunch | kPlayer);
    rule("rule_hold_planning", T::Bool, kMissionType | kUnits | kFirstLaunch | kPlayer);
    rule("rule_block_phase", T::Bool, 0);
    rule("rule_take_over", T::Bool, kMissionType | kUnits | kPlayer);
    rule("rule_block_effect", T::Bool, kEffectType);
    rule("rule_lane", T::Number, kGameLane | kMissionType | kPlayer);
    rule("rule_damage", T::Number, kCurrent);
    rule("rule_danger", T::Number, kCurrent);
    rule("rule_path_cost", T::Number, kCurrent);
    // events: one per named hook
    for (const EventDef& def : EventDefs()) {
        Spec s;
        s.id = std::string("on_") + def.hook;
        s.kind = Kind::Event;
        s.event = &def;
        s.exec_out = {"then"};
        const std::string subject = def.subject;
        if (subject == "mission") {
            s.offers = kMissionType | kUnits | kState | kPlayer;
            s.outputs = {{"mission_type", T::Text}, {"units", T::Number}, {"state", T::Text},
                         {"player", T::Number}};
        } else if (subject == "brain" || subject == "engine") {
            s.offers = kPlayer;
            s.outputs = {{"player", T::Number}, {"missions", T::Number}};
        } else if (subject == "descriptor") {
            s.offers = kMissionType;
            s.outputs = {{"mission_type", T::Text}};
        }
        if (def.is_virtual) s.outputs.push_back({"object_type", T::Text});
        for (const Scalar& scalar : def.scalars) {
            std::string name = scalar.name;
            for (const Port& existing : s.outputs) {
                if (existing.name == name) {
                    name = "arg_" + name;
                    break;
                }
            }
            s.outputs.push_back({std::move(name), T::Number});
        }
        if (*def.result)
            s.outputs.push_back({"result", !std::strcmp(def.result, "bool") ? T::Bool : T::Number});
        out.push_back(std::move(s));
    }
    return out;
}

inline const std::vector<Spec>& Specs() {
    static const std::vector<Spec> specs = BuildSpecs();
    return specs;
}

inline const Spec* FindSpec(const std::string& id) {
    for (const Spec& s : Specs())
        if (s.id == id) return &s;
    return nullptr;
}

struct Node;
struct Wire {
    Node* node = nullptr;
    int output = 0;
};

struct Node {
    int id = 0;
    const Spec* spec = nullptr;
    std::map<std::string, std::string> values;   // parameters and literal inputs
    std::vector<Wire> wires;                     // data, per input
    std::vector<double> numbers;                 // literal per input, pre-parsed
    std::vector<Node*> next;                     // execution, per exec output
    std::string param(const char* key) const {
        auto it = values.find(key);
        return it == values.end() ? "" : it->second;
    }
};

struct Graph {
    std::string name;
    std::map<int, Node> nodes;
    std::vector<Node*> rules;
    std::vector<Node*> events;       // those with something connected
};

struct Value {
    double number = 0;
    bool flag = false;
    const char* text = "";
};

// Variables and flow-node memory of one graph. Cleared when a match starts.
class Memory {
public:
    Value Get(const std::string& name, long long slot) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = cells_.find({name, slot});
        return it == cells_.end() ? Value() : it->second;
    }
    void SetNumber(const std::string& name, long long slot, double v) { Cell(name, slot, [&](Value& c) { c.number = v; }); }
    void AddNumber(const std::string& name, long long slot, double v) { Cell(name, slot, [&](Value& c) { c.number += v; }); }
    void SetFlag(const std::string& name, long long slot, bool v) { Cell(name, slot, [&](Value& c) { c.flag = v; }); }
    void SetText(const std::string& name, long long slot, const char* v) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cells_.size() < 100000)
            cells_[{name, slot}].text = texts_.insert(v ? v : "").first->c_str();    // stable pointer
    }
    bool Once(int node) {
        std::lock_guard<std::mutex> lock(mutex_);
        return counts_[node]++ == 0;
    }
    bool EveryNth(int node, double n) {
        std::lock_guard<std::mutex> lock(mutex_);
        const long long step = n >= 1 ? static_cast<long long>(n) : 1;
        return ++counts_[node] % step == 0;
    }
    // Each mission waits on its own, so one mission cannot use up another's turn.
    bool Cooled(int node, double now, double seconds, uint32_t mission = 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        const long long key = (static_cast<long long>(mission) << 32) | static_cast<uint32_t>(node);
        auto it = times_.find(key);
        if (it != times_.end() && now - it->second < seconds) return false;
        times_[key] = now;
        return true;
    }
    void Clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        cells_.clear();
        counts_.clear();
        times_.clear();
    }

private:
    template <class F>
    void Cell(const std::string& name, long long slot, F change) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cells_.size() < 100000) change(cells_[{name, slot}]);
    }
    std::mutex mutex_;
    std::map<std::pair<std::string, long long>, Value> cells_;
    std::set<std::string> texts_;
    std::map<int, long long> counts_;
    std::map<long long, double> times_;
};

struct Facts {
    double current = 0;
    const char* mission_type = "";
    double units = 0;
    bool first_launch = false;
    double player = 0;
    const char* state = "";
    double game_lane = 0;
    const char* effect_type = "";
    double mission_health = -1;             // 0..1, or -1 if unknown
    double mission_distance = -1;           // to its target, or -1 if unknown
    // Visible enemies within a radius of the mission's units or of its target.
    double (*enemies)(void* context, double radius, bool at_target) = nullptr;
    void* enemies_context = nullptr;
    // Mission units of a kind (radius < 0), or visible enemies of a kind near them.
    double (*of_kind)(void* context, int kind, double radius) = nullptr;
    double match_seconds = 0;
    uint32_t mission_id = 0;                // 0 outside a mission
    double (*random_percent)() = nullptr;   // 0 <= x < 100
    const Value* outputs = nullptr;         // the firing event's data outputs
    Memory* memory = nullptr;
};

// What actions do, supplied by whoever runs the graph.
struct Host {
    virtual void Log(const std::string& line) = 0;
    virtual void CancelMission() = 0;
    virtual void RepeatMission() {}
    virtual void OrderNearestEnemy(int /*order*/, double /*radius*/) {}
    virtual void Flank(int /*side*/, int /*width*/) {}
    virtual void OrderKind(int /*order*/, int /*kind*/, double /*offset_x*/, double /*offset_y*/) {}
    virtual void OrderUnits(int /*order*/, double /*offset_x*/, double /*offset_y*/) {}
    virtual ~Host() = default;
};

// The orders a graph can give, by the game's own numbers. 0 = no such order.
inline int OrderNumber(const std::string& name) {
    static const std::pair<const char*, int> orders[] = {
        {"Move", 23},          {"QuickMove", 26},       {"SmartMove", 35},
        {"Reverse", 27},       {"Stop", 37},            {"MoveAndAttack", 24},
        {"FastMoveAndAttack", 12}, {"SmartMoveAndAttack", 36}, {"Attack", 8},
        {"ShootOnPosition", 31},   {"ShootOnPositionSmoke", 32}, {"ShootDefensiveSmoke", 30},
        {"AssaultDistrict", 7},    {"EnterDistrict", 11},    {"UnloadAtPosition", 39}};
    for (const auto& order : orders)
        if (name == order.first) return order.second;
    return 0;
}

// Unit kinds a graph can name. -1 = no such kind.
inline int KindNumber(const std::string& name) {
    static const char* const kinds[] = {"Plane", "Helicopter", "Infantry", "Supply", "Command",
                                        "Armoured", "Vehicle"};
    for (int i = 0; i < 7; ++i)
        if (name == kinds[i]) return i;
    return -1;
}

// The plain-language nodes name things in words; these are the words.
inline int WordIn(const std::string& word, const char* const* words, int count) {
    for (int i = 0; i < count; ++i)
        if (word == words[i]) return i;
    return -1;
}
inline int CheckNumber(const std::string& w) {
    static const char* const k[] = {"Enemies nearby", "Enemies at the target", "Mission health %",
                                    "Units in the mission", "Minutes into the match", "Distance to target",
                                    "Chance %"};
    return WordIn(w, k, 7);
}
inline int CompareNumber(const std::string& w) {
    static const char* const k[] = {"more than", "less than"};
    return WordIn(w, k, 2);
}
// Mission words to the part of the class name they mean. "" = any mission.
inline const char* MissionPart(const std::string& w) {
    static const std::pair<const char*, const char*> k[] = {
        {"Any mission", ""}, {"An attack", "Attack"}, {"A defence", "Defense"}, {"An air strike", "AirStrike"},
        {"Artillery", "Artillery"}, {"Air reconnaissance", "AirReco"}, {"Supply", "Supply"},
        {"Capturing a point", "CaptureCommandZone"}};
    for (const auto& m : k)
        if (w == m.first) return m.second;
    return nullptr;
}
inline int SideNumber(const std::string& w) {
    static const char* const k[] = {"West", "East", "South", "North"};
    return WordIn(w, k, 4);
}
inline int WidthNumber(const std::string& w) {
    static const char* const k[] = {"Narrow", "Medium", "Wide"};
    return WordIn(w, k, 3);
}

// ---- reading ------------------------------------------------------------------
inline std::vector<std::string> Words(const std::string& line) {
    std::vector<std::string> out;
    std::string word;
    bool quoted = false, any = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quoted && c == '\\' && i + 1 < line.size()) {
            word += line[++i];
        } else if (c == '"') {
            quoted = !quoted;
            any = true;
        } else if (!quoted && (c == ' ' || c == '\t' || c == '\r')) {
            if (any || !word.empty()) out.push_back(word);
            word.clear();
            any = false;
        } else {
            word += c;
        }
    }
    if (any || !word.empty()) out.push_back(word);
    return out;
}

inline bool ParseNumber(const std::string& text, double& out) {
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return !text.empty() && end && !*end && out == out && out < 1e12 && out > -1e12;
}

namespace detail {

// Everything feeding `node` through data wires must make sense under `root`.
inline bool CheckData(const Node& node, const Node& root, std::vector<int>& path,
                      std::string& error) {
    for (int id : path)
        if (id == node.id) {
            error = "wires form a loop at node " + std::to_string(node.id);
            return false;
        }
    if (path.size() > 64) {
        error = "graph is too deep";
        return false;
    }
    if (node.spec->needs & ~root.spec->offers) {
        error = "'" + node.spec->id + "' (node " + std::to_string(node.id) +
                ") is not available under '" + root.spec->id + "'";
        return false;
    }
    path.push_back(node.id);
    for (const Wire& wire : node.wires) {
        if (!wire.node) continue;
        if (wire.node->spec->kind == Kind::Event) {
            if (wire.node != &root) {
                error = "node " + std::to_string(node.id) + " uses a value from event node " +
                        std::to_string(wire.node->id) + ", which is not the one running it";
                return false;
            }
        } else if (!CheckData(*wire.node, root, path, error)) {
            return false;
        }
    }
    path.pop_back();
    return true;
}

// Follow the execution wires from an event.
inline bool CheckFlow(const Node& node, const Node& root, std::vector<int>& chain,
                      std::string& error) {
    for (int id : chain)
        if (id == node.id) {
            error = "execution wires form a loop at node " + std::to_string(node.id);
            return false;
        }
    if (chain.size() > 64) {
        error = "execution chain is too long";
        return false;
    }
    if (&node != &root) {
        std::vector<int> path;
        if (!CheckData(node, root, path, error)) return false;
    }
    chain.push_back(node.id);
    for (const Node* next : node.next)
        if (next && !CheckFlow(*next, root, chain, error)) return false;
    chain.pop_back();
    return true;
}

}  // namespace detail

inline bool Parse(const std::string& source, Graph& graph, std::string& error) {
    std::istringstream in(source);
    std::string line;
    bool header = false;
    int number = 0;
    struct Link { int from; std::string output; int to; std::string input; int line; };
    std::vector<Link> links;
    const auto fail = [&](const std::string& what) {
        error = "line " + std::to_string(number) + ": " + what;
        return false;
    };
    while (std::getline(in, line)) {
        ++number;
        if (number == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        const auto words = Words(line);
        if (words.empty() || words[0][0] == '#') continue;
        if (!header) {
            if (words.size() != 2 || words[0] != "wmlgraph" || words[1] != "1")
                return fail("not a version 1 graph file");
            header = true;
        } else if (words[0] == "name") {
            graph.name = words.size() > 1 ? words[1] : "";
        } else if (words[0] == "node" && words.size() >= 3) {
            Node node;
            node.id = std::atoi(words[1].c_str());
            node.spec = FindSpec(words[2]);
            if (node.id <= 0) return fail("node ids start at 1");
            if (!node.spec) return fail("unknown node type '" + words[2] + "'");
            if (graph.nodes.count(node.id)) return fail("node id used twice");
            for (size_t i = 3; i < words.size(); ++i) {
                const size_t equals = words[i].find('=');
                if (equals == std::string::npos) return fail("expected key=value");
                node.values[words[i].substr(0, equals)] = words[i].substr(equals + 1);
            }
            node.wires.assign(node.spec->inputs.size(), Wire());
            node.numbers.assign(node.spec->inputs.size(), 0);
            node.next.assign(node.spec->exec_out.size(), nullptr);
            graph.nodes[node.id] = node;
        } else if (words[0] == "link" && words.size() == 5) {
            links.push_back({std::atoi(words[1].c_str()), words[2], std::atoi(words[3].c_str()),
                             words[4], number});
        } else {
            return fail("unrecognised statement");
        }
    }
    if (!header) return fail("empty file");

    for (const Link& link : links) {
        number = link.line;
        auto from = graph.nodes.find(link.from), to = graph.nodes.find(link.to);
        if (from == graph.nodes.end() || to == graph.nodes.end()) return fail("link to no node");
        Node& source_node = from->second;
        Node& target = to->second;
        if (link.input == "exec") {
            size_t o = 0;
            const auto& outs = source_node.spec->exec_out;
            while (o < outs.size() && outs[o] != link.output) ++o;
            if (o == outs.size()) return fail("no execution output '" + link.output + "'");
            if (!target.spec->exec_in()) return fail("that node cannot be executed");
            if (source_node.next[o]) return fail("execution output wired twice (use sequence)");
            source_node.next[o] = &target;
            continue;
        }
        const auto& outputs = source_node.spec->outputs;
        size_t o = 0;
        while (o < outputs.size() && outputs[o].name != link.output) ++o;
        if (o == outputs.size()) return fail("no output '" + link.output + "'");
        const auto& inputs = target.spec->inputs;
        size_t i = 0;
        while (i < inputs.size() && inputs[i].name != link.input) ++i;
        if (i == inputs.size()) return fail("no input '" + link.input + "'");
        if (outputs[o].type != inputs[i].type) return fail("wire joins different types");
        if (target.wires[i].node) return fail("input wired twice");
        target.wires[i] = {&source_node, static_cast<int>(o)};
    }

    number = 0;
    for (auto& entry : graph.nodes) {
        Node& node = entry.second;
        const std::string where = "node " + std::to_string(node.id) + " (" + node.spec->id + ")";
        for (size_t i = 0; i < node.spec->inputs.size(); ++i) {
            if (node.wires[i].node) continue;
            const Port& input = node.spec->inputs[i];
            auto literal = node.values.find(input.name);
            if (literal == node.values.end()) {
                error = where + ": '" + input.name + "' has nothing connected and no value";
                return false;
            }
            if (input.type == Type::Number && !ParseNumber(literal->second, node.numbers[i])) {
                error = where + ": '" + literal->second + "' is not a number";
                return false;
            }
            if (input.type == Type::Bool) node.numbers[i] = literal->second == "true";
        }
        double ignored;
        if (node.spec->id == "number" && !ParseNumber(node.param("value"), ignored)) {
            error = where + ": the number value is missing or invalid";
            return false;
        }
        if ((node.spec->id.compare(0, 4, "get_") == 0 || node.spec->id.compare(0, 4, "set_") == 0 ||
             node.spec->id == "add_number") && node.param("variable").empty()) {
            error = where + ": give the variable a name";
            return false;
        }
        if ((node.spec->id == "if_check" &&
             (CheckNumber(node.param("what")) < 0 || CompareNumber(node.param("compare")) < 0)) ||
            ((node.spec->id == "if_mission" || node.spec->id == "simple_ban") && !MissionPart(node.param("type"))) ||
            (node.spec->id == "do_flank" &&
             (SideNumber(node.param("side")) < 0 || WidthNumber(node.param("width")) < 0))) {
            error = "node " + std::to_string(node.id) + ": a setting on " + node.spec->id + " is not one of its choices";
            return false;
        }
        if ((node.spec->id == "units_of_kind" || node.spec->id == "enemies_of_kind" ||
             node.spec->id == "order_kind") && KindNumber(node.param("kind")) < 0) {
            error = "node " + std::to_string(node.id) + ": unknown unit kind \"" + node.param("kind") + "\"";
            return false;
        }
        if ((node.spec->id == "order_units" || node.spec->id == "order_nearest_enemy" ||
             node.spec->id == "order_kind") &&
            !OrderNumber(node.param("order"))) {
            error = "node " + std::to_string(node.id) + ": unknown order '" + node.param("order") + "'";
            return false;
        }
        if (node.spec->kind == Kind::Rule) graph.rules.push_back(&node);
        if (node.spec->kind == Kind::Event && node.next[0]) graph.events.push_back(&node);
    }
    if (graph.rules.empty() && graph.events.empty()) {
        error = "the graph has no rule and no connected event, so it would do nothing";
        return false;
    }
    for (const Node* rule : graph.rules) {
        std::vector<int> path;
        if (!detail::CheckData(*rule, *rule, path, error)) return false;
    }
    for (const Node* event : graph.events) {
        std::vector<int> chain;
        if (!detail::CheckFlow(*event, *event, chain, error)) return false;
    }
    return true;
}

// ---- running -------------------------------------------------------------------
// Only for graphs Parse accepted.
inline Value Evaluate(const Node& node, int output, const Facts& facts);

inline Value Read(const Node& node, size_t i, const Facts& facts) {
    if (node.wires[i].node) return Evaluate(*node.wires[i].node, node.wires[i].output, facts);
    Value value;
    value.number = node.numbers[i];
    value.flag = node.numbers[i] != 0;
    if (node.spec->inputs[i].type == Type::Text) {
        auto literal = node.values.find(node.spec->inputs[i].name);
        if (literal != node.values.end()) value.text = literal->second.c_str();
    }
    return value;
}

inline long long Slot(const Node& node, const Facts& facts) {
    const double slot = Read(node, 0, facts).number;
    return slot > -1e9 && slot < 1e9 ? static_cast<long long>(slot) : 0;
}

inline Value Evaluate(const Node& node, int output, const Facts& facts) {
    Value out;
    if (node.spec->kind == Kind::Event) return facts.outputs ? facts.outputs[output] : out;
    const std::string& id = node.spec->id;
    const auto n = [&](size_t i) { return Read(node, i, facts).number; };
    const auto b = [&](size_t i) { return Read(node, i, facts).flag; };
    const auto t = [&](size_t i) { return Read(node, i, facts).text; };
    const auto finite = [](double x) { return std::isfinite(x) ? x : 0.0; };

    if (id == "number") out.number = std::strtod(node.param("value").c_str(), nullptr);
    else if (id == "text") {
        auto it = node.values.find("value");
        if (it != node.values.end()) out.text = it->second.c_str();
    }
    else if (id == "bool") out.flag = node.param("value") == "true";
    else if (id == "current") out.number = facts.current;
    else if (id == "mission_type") out.text = facts.mission_type;
    else if (id == "units") out.number = facts.units;
    else if (id == "first_launch") out.flag = facts.first_launch;
    else if (id == "player") out.number = facts.player;
    else if (id == "state") out.text = facts.state;
    else if (id == "game_lane") out.number = facts.game_lane;
    else if (id == "effect_type") out.text = facts.effect_type;
    else if (id == "mission_health") out.number = facts.mission_health;
    else if (id == "mission_distance") out.number = facts.mission_distance;
    else if (id == "units_of_kind" || id == "enemies_of_kind")
        out.number = facts.of_kind ? facts.of_kind(facts.enemies_context, KindNumber(node.param("kind")),
                                                   id == "units_of_kind" ? -1 : n(0))
                                   : 0;
    else if (id == "enemies_near" || id == "enemies_at_target")
        out.number = facts.enemies ? facts.enemies(facts.enemies_context, n(0), id == "enemies_at_target") : 0;
    else if (id == "match_seconds") out.number = facts.match_seconds;
    else if (id == "chance") out.flag = facts.random_percent && facts.random_percent() < n(0);
    else if (id == "random_number") {
        const double low = n(0), high = n(1);
        out.number = facts.random_percent
                         ? low + (high - low) * (facts.random_percent() / 100.0) : low;
    }
    else if (id == "add") out.number = finite(n(0) + n(1));
    else if (id == "subtract") out.number = finite(n(0) - n(1));
    else if (id == "multiply") out.number = finite(n(0) * n(1));
    else if (id == "divide") { const double by = n(1); out.number = by != 0 ? finite(n(0) / by) : 0; }
    else if (id == "remainder") { const double by = n(1); out.number = by != 0 ? std::fmod(n(0), by) : 0; }
    else if (id == "power") out.number = finite(std::pow(n(0), n(1)));
    else if (id == "min") { const double x = n(0), y = n(1); out.number = x < y ? x : y; }
    else if (id == "max") { const double x = n(0), y = n(1); out.number = x > y ? x : y; }
    else if (id == "negate") out.number = -n(0);
    else if (id == "absolute") out.number = std::fabs(n(0));
    else if (id == "round") out.number = std::floor(n(0) + 0.5);
    else if (id == "round_down") out.number = std::floor(n(0));
    else if (id == "round_up") out.number = std::ceil(n(0));
    else if (id == "clamp") {
        const double x = n(0), low = n(1), high = n(2);
        out.number = x < low ? low : x > high ? high : x;
    }
    else if (id == "greater") out.flag = n(0) > n(1);
    else if (id == "less") out.flag = n(0) < n(1);
    else if (id == "at_least") out.flag = n(0) >= n(1);
    else if (id == "at_most") out.flag = n(0) <= n(1);
    else if (id == "equal") out.flag = n(0) == n(1);
    else if (id == "not_equal") out.flag = n(0) != n(1);
    else if (id == "between") { const double x = n(0); out.flag = x >= n(1) && x <= n(2); }
    else if (id == "text_is") out.flag = !std::strcmp(t(0), t(1));
    else if (id == "text_contains") out.flag = std::strstr(t(0), t(1)) != nullptr;
    else if (id == "and") out.flag = b(0) && b(1);
    else if (id == "or") out.flag = b(0) || b(1);
    else if (id == "xor") out.flag = b(0) != b(1);
    else if (id == "not") out.flag = !b(0);
    else if (id == "pick") out.number = b(0) ? n(1) : n(2);
    else if (id == "pick_text") out.text = b(0) ? t(1) : t(2);
    else if (id == "pick_flag") out.flag = b(0) ? b(1) : b(2);
    else if (facts.memory && (id == "get_number" || id == "get_flag" || id == "get_text"))
        out = facts.memory->Get(node.param("variable"), Slot(node, facts));
    return out;
}

// A rule's answer: its single input, evaluated.
inline Value Decide(const Node& rule, const Facts& facts) { return Read(rule, 0, facts); }

inline std::string Text(double number) {
    char out[32];
    std::snprintf(out, sizeof out, "%g", number);
    return out;
}

// One question about the mission. Something unknown is neither more nor less than anything.
inline bool Ask(int what, bool less, int kind, double limit, const Facts& facts) {
    constexpr double near_enough = 80000;
    double have = -1;
    switch (what) {
        case 0:
        case 1: have = facts.enemies ? facts.enemies(facts.enemies_context, near_enough, what == 1) : 0; break;
        case 2: have = facts.mission_health < 0 ? -1 : facts.mission_health * 100; break;
        case 3: have = facts.units; break;
        case 4: have = facts.match_seconds / 60; break;
        case 5: have = facts.mission_distance < 0 ? -1 : facts.mission_distance / (kind < 0 ? 1 : 1000); break;
        case 6: return facts.random_percent && facts.random_percent() < limit;
        case 7:
        case 8:
            have = facts.of_kind ? facts.of_kind(facts.enemies_context, kind, what == 7 ? -1 : near_enough) : 0;
            break;
    }
    if (have < 0) return false;
    return less ? have < limit : have > limit;
}

inline void Execute(const Node& node, const Facts& facts, Host& host, int& budget) {
    if (--budget < 0) return;
    const std::string& id = node.spec->id;
    Memory* memory = facts.memory;
    const auto then = [&](size_t i) {
        if (i < node.next.size() && node.next[i]) Execute(*node.next[i], facts, host, budget);
    };
    if (id == "branch") then(Read(node, 0, facts).flag ? 0 : 1);
    else if (id == "if_mission")
        then(std::strstr(facts.mission_type, MissionPart(node.param("type"))) ? 0 : 1);
    else if (id == "if_check")
        then(Ask(CheckNumber(node.param("what")), CompareNumber(node.param("compare")) == 1, -1,
                 Read(node, 0, facts).number, facts) ? 0 : 1);
    else if (const CheckPreset* check = FindCheck(id))
        then(Ask(check->what, check->less, check->kind, Read(node, 0, facts).number, facts) ? 0 : 1);
    else if (id == "sequence") { then(0); then(1); then(2); }
    else if (id == "do_once") { if (memory && memory->Once(node.id)) then(0); }
    else if (id == "every_nth") { if (memory && memory->EveryNth(node.id, Read(node, 0, facts).number)) then(0); }
    else if (id == "cooldown") {
        if (memory && memory->Cooled(node.id, facts.match_seconds, Read(node, 0, facts).number, facts.mission_id)) then(0);
    }
    else {
        if (id == "log") host.Log(node.param("message") + " " + Text(Read(node, 0, facts).number));
        else if (id == "log_text") host.Log(node.param("message") + " " + Read(node, 0, facts).text);
        else if (id == "cancel_mission") host.CancelMission();
        else if (id == "repeat_mission") host.RepeatMission();
        else if (id == "do_flank")
            host.Flank(SideNumber(node.param("side")), WidthNumber(node.param("width")));
        else if (const OrderPreset* give = FindOrder(id)) {
            if (give->kind < 0) host.OrderUnits(OrderNumber(give->order), 0, 0);
            else host.OrderKind(OrderNumber(give->order), give->kind, 0, 0);
        }
        else if (id == "order_kind")
            host.OrderKind(OrderNumber(node.param("order")), KindNumber(node.param("kind")),
                           Read(node, 0, facts).number, Read(node, 1, facts).number);
        else if (id == "order_nearest_enemy")
            host.OrderNearestEnemy(OrderNumber(node.param("order")), Read(node, 0, facts).number);
        else if (id == "order_units")
            host.OrderUnits(OrderNumber(node.param("order")), Read(node, 0, facts).number,
                            Read(node, 1, facts).number);
        else if (memory && id == "set_number") memory->SetNumber(node.param("variable"), Slot(node, facts), Read(node, 1, facts).number);
        else if (memory && id == "add_number") memory->AddNumber(node.param("variable"), Slot(node, facts), Read(node, 1, facts).number);
        else if (memory && id == "set_flag") memory->SetFlag(node.param("variable"), Slot(node, facts), Read(node, 1, facts).flag);
        else if (memory && id == "set_text") memory->SetText(node.param("variable"), Slot(node, facts), Read(node, 1, facts).text);
        then(0);
    }
}

// Run everything connected to an event node.
inline void Fire(const Node& event, const Facts& facts, Host& host) {
    int budget = 512;
    if (!event.next.empty() && event.next[0]) Execute(*event.next[0], facts, host, budget);
}

// "TMacroActionDescriptor_CorridorAttack_Specific" -> "CorridorAttack";
// "TUnitEffectIncreaseSpeedDescriptor" -> "IncreaseSpeed".
inline std::string FriendlyType(const std::string& class_name) {
    std::string s = class_name;
    const size_t last = s.rfind("::");
    if (last != std::string::npos) s.erase(0, last + 2);
    const auto strip_front = [&s](const char* prefix) {
        const size_t n = std::strlen(prefix);
        if (s.compare(0, n, prefix) == 0) s.erase(0, n);
    };
    const auto strip_back = [&s](const char* suffix) {
        const size_t n = std::strlen(suffix);
        if (s.size() >= n && s.compare(s.size() - n, n, suffix) == 0) s.erase(s.size() - n);
    };
    strip_front("TMacroActionDescriptor_");
    strip_front("TMacroAction_");
    strip_front("TUnitEffect");
    strip_front("TSequenceCondition_");
    strip_front("TCondition_");
    strip_front("TActionIA_");
    strip_back("Descriptor");
    strip_back("_Specific");
    strip_back("_Common");
    return s;
}

}  // namespace graph
