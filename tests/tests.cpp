// Offline tests. They never start the game.
//   wml_tests.exe                          hook engine and class lookup on this program
//   wml_tests.exe <WARNO.exe> [mod.dll ...]   also map the game image as data
#include <windows.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <wml/wml_api.h>

#include "../loader/bindings.h"
#include "../loader/events.h"
#include "../loader/hook.h"
#include "../loader/image.h"
#include "../loader/observe.h"
#include "../loader/runtime.h"
#include "../mods/graphs/graph.h"

static int g_failed = 0;
#define CHECK(cond)                                           \
    do {                                                      \
        if (!(cond)) {                                        \
            std::printf("FAIL line %d: %s\n", __LINE__, #cond); \
            ++g_failed;                                       \
        }                                                     \
    } while (0)

// ---- subjects -------------------------------------------------------------
volatile int g_sink = 1;
__declspec(noinline) int Add(int a, int b) {
    volatile int x[8] = {a, b};
    return x[0] + x[1] + g_sink - 1;
}
using AddFn = int (*)(int, int);
static AddFn g_first, g_second;
static int FirstDetour(int a, int b) { return g_first(a, b) * 10; }
static int SecondDetour(int a, int b) { return g_second(a, b) + 1; }

namespace Eugen { namespace Test {
struct Base { virtual int Id() { return 1; } };
struct Derived : Base { int Id() override { return 2; } };
} }

using IdFn = int (*)(void*);
static IdFn g_id;
static int IdDetour(void* self) { return g_id(self) + 100; }

// ---- signature-free hooks ---------------------------------------------------
__declspec(noinline) double Mixed(int a, double b, const char* c, float d, int e, double f) {
    volatile double x[8] = {(double)a, b, (double)c[0], d, (double)e, f};
    return x[0] + x[1] + x[2] + x[3] + x[4] + x[5] + g_sink - 1;
}
__declspec(noinline) int Triple(int v) {
    volatile int x[8] = {v};
    return x[0] * 3 + g_sink - 1;
}
struct Big { long long a, b, c; };
__declspec(noinline) Big MakeBig(long long v) {
    volatile long long x[8] = {v};
    return Big{x[0], x[0] + 1, x[0] + g_sink + 1};
}

static int g_seen;
static bool g_args_ok;
static void Clobber() {                        // trash volatile registers
    volatile double d = 1.5;
    for (int i = 0; i < 50; ++i) d = d * 1.01;
}
static void SeeMixed(WmlContext* c, void* user) {
    ++g_seen;
    float one_b = *(float*)&c->xmm[1];
    (void)one_b;
    g_args_ok = (int)c->rcx == 1 && *(double*)&c->xmm[1] == 2.0 && *(const char*)c->r8 == 'A' &&
                c->xmm[3][0] == 4.0f && (int)c->stack[5] == 5 && *(double*)&c->stack[6] == 6.0 &&
                user == &g_seen && c->hook == user;
    Clobber();
}
static void ChangeArg(WmlContext* c, void*) { c->rcx = 10; }
static void SkipIt(WmlContext* c, void*) {
    c->rax = 777;
    c->skip = 1;
}
static void CountBig(WmlContext*, void*) {
    ++g_seen;
    Clobber();
}

static void ObserveTests() {
    const char* error = "";
    auto volatile mixed = &Mixed;
    CHECK(mixed(1, 2.0, "A", 4.0f, 5, 6.0) == 83.0);
    CHECK(wml::ObserveFunction((void*)&Mixed, SeeMixed, &g_seen, &error));
    CHECK(mixed(1, 2.0, "A", 4.0f, 5, 6.0) == 83.0);       // arguments untouched
    CHECK(g_seen == 1);
    CHECK(g_args_ok);

    auto volatile triple = &Triple;
    CHECK(wml::ObserveFunction((void*)&Triple, ChangeArg, nullptr, &error));
    CHECK(triple(2) == 30);                                // argument rewritten
    CHECK(wml::ObserveFunction((void*)&Triple, SkipIt, nullptr, &error));
    CHECK(triple(2) == 777);                               // original skipped
    wml::SetBypass(true);
    CHECK(triple(2) == 6);
    wml::SetBypass(false);

    auto volatile big = &MakeBig;                          // hidden return pointer
    g_seen = 0;
    CHECK(wml::ObserveFunction((void*)&MakeBig, CountBig, nullptr, &error));
    const Big result = big(40);
    CHECK(result.a == 40 && result.b == 41 && result.c == 42 && g_seen == 1);
}

static void SelfTests() {
    ObserveTests();
    // Function detours, including two mods on one target.
    volatile AddFn add = Add;
    const char* error = "";
    CHECK(add(2, 3) == 5);
    CHECK(wml::HookFunction((void*)&Add, (void*)&FirstDetour, (void**)&g_first, &error));
    CHECK(add(2, 3) == 50);
    CHECK(wml::HookFunction((void*)&Add, (void*)&SecondDetour, (void**)&g_second, &error));
    CHECK(add(2, 3) == 51);

    // Class lookup and vtable slot hook.
    CHECK(wml::IndexImage(GetModuleHandleW(nullptr)));
    Eugen::Test::Base* object = new Eugen::Test::Derived();
    char name[128] = {};
    CHECK(wml::ObjectClass(object, name, sizeof name));
    CHECK(std::string(name) == "Eugen::Test::Derived");
    CHECK(wml::ObjectIsA(object, "Eugen::Test::Base"));
    CHECK(!wml::ObjectIsA(object, "Eugen::Test::Missing"));
    CHECK(!wml::ObjectClass((void*)0x10, name, sizeof name));
    void** table = wml::FindVtable("Eugen::Test::Derived", 0);
    CHECK(table != nullptr);
    if (table) {
        CHECK(wml::VtableSize("Eugen::Test::Derived", 0) >= 1);
        CHECK(wml::HookPointer(&table[0], (void*)&IdDetour, (void**)&g_id, &error));
        Eugen::Test::Base* volatile v = object;
        CHECK(v->Id() == 102);
    }

    // The multiplayer guard's switch, on both hook kinds.
    void** slot = wml::FindVtable("Eugen::Test::Base", 0);
    CHECK(slot != nullptr);
    static IdFn base_original;
    CHECK(wml::HookVtableSlot(slot, (void*)&IdDetour, (void**)&base_original, &error));
    Eugen::Test::Base* volatile plain = new Eugen::Test::Base();
    g_id = base_original;
    CHECK(plain->Id() == 101);
    wml::SetBypass(true);
    CHECK(add(2, 3) == 5);      // both chained detours skipped
    CHECK(plain->Id() == 1);
    wml::SetBypass(false);
    CHECK(add(2, 3) == 51);
    CHECK(plain->Id() == 101);

    // Decoder: representative MSVC prologue encodings.
    struct { const char* bytes; unsigned len; int rel; } cases[] = {
        {"\x48\x89\x5c\x24\x08", 5, -1},          // mov [rsp+8], rbx
        {"\x40\x53", 2, -1},                      // push rbx
        {"\x48\x83\xec\x20", 4, -1},              // sub rsp, 20h
        {"\x48\x81\xec\x80\x01\x00\x00", 7, -1},  // sub rsp, 180h
        {"\x48\x8b\x05\x11\x22\x33\x44", 7, 3},   // mov rax, [rip+x]
        {"\xe9\x01\x00\x00\x00", 5, 1},           // jmp rel32
        {"\x0f\xb6\x41\x10", 4, -1},              // movzx eax, byte [rcx+10h]
        {"\xf6\x41\x10\x01", 4, -1},              // test byte [rcx+10h], 1
        {"\xc7\x44\x24\x20\x01\x00\x00\x00", 8, -1},
    };
    for (const auto& c : cases) {
        wml::Insn insn;
        CHECK(wml::DecodeInsn((const uint8_t*)c.bytes, insn));
        CHECK(insn.length == c.len);
        CHECK(insn.rel_offset == c.rel);
    }
    wml::Insn insn;
    CHECK(!wml::DecodeInsn((const uint8_t*)"\xc3", insn));      // ret
    CHECK(!wml::DecodeInsn((const uint8_t*)"\x74\x05", insn));  // short branch
}

// ---- collision rules ---------------------------------------------------------
namespace d = wml::bindings::detail;
namespace ev = wml::events;

static std::vector<std::string> g_rule_log;
static void RuleLog(int, const char* fmt, ...) {
    char line[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    g_rule_log.push_back(line);
}

// A stand-in for the few loader services the decision code uses.
static void QuietLog(int, const char*, ...) {}
static WmlApi g_fake_api;
static void UseFakeApi(const wml::bindings::Limits& limits) {
    g_fake_api = {};
    g_fake_api.api_version = WML_API_VERSION;
    g_fake_api.log = QuietLog;
    g_fake_api.safe_read = [](const void* s, void* d_, size_t n) -> int {
        return wml::SafeRead(s, d_, n);
    };
    g_fake_api.object_class = [](const void*, char*, size_t) -> int { return 0; };
    d::Configure(&g_fake_api, limits);
    d::ForgetMatch();
}

static float Half(const WmlDecisionInfo*, float v, void*) { return v * 0.5f; }
static float Triple_(const WmlDecisionInfo*, float v, void*) { return v * 3; }
static float AddTwo(const WmlDecisionInfo*, float v, void*) { return v + 2; }
static float Huge_(const WmlDecisionInfo*, float, void*) { return 1e30f; }
static float NotANumber(const WmlDecisionInfo*, float, void*) { return std::nanf(""); }
static float Crash(const WmlDecisionInfo*, float, void*) { return *(volatile float*)nullptr; }
static int Yes(const WmlDecisionInfo*, void* user) {
    if (user) ++*static_cast<int*>(user);
    return 1;
}
static int No(const WmlDecisionInfo*, void* user) {
    if (user) ++*static_cast<int*>(user);
    return 0;
}
static uint32_t Seven(const WmlDecisionInfo*, uint32_t, void*) { return 7; }
static uint32_t Nine(const WmlDecisionInfo*, uint32_t, void*) { return 9; }
template <class F>
static void* P(F f) { return reinterpret_cast<void*>(f); }

static int g_launches, g_applied, g_removed;
static bool FakeLaunch(void*) { ++g_launches; return true; }
static uint64_t FakeApply(void*, void*, uint64_t) { ++g_applied; return 1; }
static uint64_t FakeRemove(void*, void*) { ++g_removed; return 1; }
static uint32_t g_game_lane = 3;
static uint32_t FakeCorridor(void*, void*) { return g_game_lane; }
static float g_damage_seen;
static void FakeDamage(void*, char, float amount, uint32_t, void*, void*, float*) {
    g_damage_seen = amount;
}

static void RuleTests() {
    const WmlDecisionInfo info{0, nullptr, nullptr, 0, nullptr};
    ev::Reset(RuleLog);
    const int a = ev::AddMod("alpha"), b = ev::AddMod("bravo"), c = ev::AddMod("charlie");

    // Each decision allows one kind of participation.
    CHECK(!ev::Add(WML_LAUNCH, ev::Kind::Adjust, P(Half), nullptr, a));
    CHECK(!ev::Add(WML_DAMAGE, ev::Kind::Replace, P(Seven), nullptr, a));

    // Adjusters compose in load order and stay inside the limits.
    CHECK(ev::Add(WML_DAMAGE, ev::Kind::Adjust, P(AddTwo), nullptr, a));
    CHECK(ev::Add(WML_DAMAGE, ev::Kind::Adjust, P(Triple_), nullptr, b));
    CHECK(ev::Adjust(WML_DAMAGE, info, 10, 0, 100) == 36);      // (10+2)*3
    CHECK(ev::Adjust(WML_DAMAGE, info, 10, 0, 20) == 20);       // capped
    CHECK(ev::Add(WML_DANGER, ev::Kind::Adjust, P(NotANumber), nullptr, a));
    CHECK(ev::Add(WML_DANGER, ev::Kind::Adjust, P(Half), nullptr, b));
    CHECK(ev::Adjust(WML_DANGER, info, 8, 0, 100) == 4);        // NaN ignored

    // Any veto blocks, and everyone is still asked.
    int asked_a = 0, asked_b = 0;
    CHECK(ev::Add(WML_LAUNCH, ev::Kind::Veto, P(Yes), &asked_a, a));
    CHECK(ev::Add(WML_LAUNCH, ev::Kind::Veto, P(No), &asked_b, b));
    CHECK(ev::Veto(WML_LAUNCH, info));
    CHECK(asked_a == 1 && asked_b == 1);

    // Only one mod may replace; the second is refused and both are named.
    g_rule_log.clear();
    CHECK(ev::Add(WML_CORRIDOR, ev::Kind::Replace, P(Seven), nullptr, a));
    CHECK(!ev::Add(WML_CORRIDOR, ev::Kind::Replace, P(Nine), nullptr, b));
    CHECK(!g_rule_log.empty() && g_rule_log.back().find("alpha") != std::string::npos &&
          g_rule_log.back().find("bravo") != std::string::npos);
    CHECK(ev::Replace(WML_CORRIDOR, info, 1) == 7);

    // A crashing mod is switched off; the others carry on.
    CHECK(ev::Add(WML_PATH_COST, ev::Kind::Adjust, P(Crash), nullptr, c));
    CHECK(ev::Add(WML_PATH_COST, ev::Kind::Adjust, P(AddTwo), nullptr, b));
    CHECK(ev::Adjust(WML_PATH_COST, info, 1, 0, 100) == 3);
    CHECK(ev::Disabled(c) && !ev::Disabled(b));

    // ---- the game-facing code, with stand-in game functions -----------------
    wml::bindings::Limits limits;
    limits.max_hold = 3;
    UseFakeApi(limits);
    static uint8_t mission[0x100] = {}, engine[0x100] = {};
    *reinterpret_cast<void**>(mission + 0x18) = engine;
    *reinterpret_cast<uint32_t*>(mission + 0x20) = 42;

    // A held launch is released after the limit, so nothing freezes.
    g_launches = 0;
    for (int i = 0; i < 3; ++i) CHECK(!d::Launch(FakeLaunch, mission));
    CHECK(g_launches == 0);
    CHECK(d::Launch(FakeLaunch, mission));
    CHECK(g_launches == 1);

    // Damage: scaled by both mods, never above ten times the game's value.
    d::g_damage = FakeDamage;
    d::Damage(nullptr, 0, 10, 0, nullptr, nullptr, nullptr);
    CHECK(g_damage_seen == 36);
    ev::Reset(RuleLog);
    const int e = ev::AddMod("echo");
    CHECK(ev::Add(WML_DAMAGE, ev::Kind::Adjust, P(Huge_), nullptr, e));
    d::Damage(nullptr, 0, 10, 0, nullptr, nullptr, nullptr);
    CHECK(g_damage_seen == 100);

    // A lane the game has never used is not accepted.
    CHECK(ev::Add(WML_CORRIDOR, ev::Kind::Replace, P(Seven), nullptr, e));
    d::g_corridor = FakeCorridor;
    g_game_lane = 3;
    CHECK(d::Corridor(nullptr, engine) == 3);       // 7 unknown: refused
    g_game_lane = 7;
    CHECK(d::Corridor(nullptr, engine) == 7);
    g_game_lane = 3;
    CHECK(d::Corridor(nullptr, engine) == 7);       // now known: accepted

    // A blocked effect is not "removed" later; an unblocked one is.
    ev::Reset(RuleLog);
    const int f = ev::AddMod("foxtrot");
    CHECK(ev::Add(WML_UNIT_EFFECT, ev::Kind::Veto, P(Yes), nullptr, f));
    int unit_a, unit_b, effect;
    g_applied = g_removed = 0;
    d::EffectApply(FakeApply, &effect, &unit_a, 0);
    d::EffectRemove(FakeRemove, &effect, &unit_a);
    CHECK(g_applied == 0 && g_removed == 0);
    d::EffectRemove(FakeRemove, &effect, &unit_b);
    CHECK(g_removed == 1);
    ev::Reset(RuleLog);
}

// ---- node graphs -------------------------------------------------------------
static bool Loads(const std::string& text, graph::Graph& g, std::string& error) {
    g = graph::Graph();
    error.clear();
    return graph::Parse("wmlgraph 1\n" + text, g, error);
}

struct Recorder : graph::Host {
    std::vector<std::string> lines;
    int cancels = 0;
    void Log(const std::string& line) override { lines.push_back(line); }
    void CancelMission() override { ++cancels; }
};

static void GraphTests() {
    graph::Graph g;
    std::string error;
    graph::Memory memory;
    graph::Facts facts;
    facts.memory = &memory;

    // A rule: attack missions x 1.5, others unchanged.
    CHECK(Loads("name \"More \\\"big\\\" attacks\"\n"
                "node 1 mission_type\nnode 2 text_contains part=Attack\nnode 3 current\n"
                "node 4 multiply b=1.5\nnode 5 pick\nnode 6 rule_mission_count x=10 y=20\n"
                "link 1 out 2 text\nlink 3 out 4 a\nlink 2 out 5 if\nlink 4 out 5 then\n"
                "link 3 out 5 else\nlink 5 out 6 value\n", g, error));
    CHECK(g.name == "More \"big\" attacks");
    facts.current = 4;
    facts.mission_type = "CorridorAttack";
    CHECK(g.rules.size() == 1 && graph::Decide(*g.rules[0], facts).number == 6);
    facts.mission_type = "Supply";
    CHECK(graph::Decide(*g.rules[0], facts).number == 4);

    // An event with flow and variables: count mission starts per player, and
    // cancel once a player has had three.
    CHECK(Loads("node 1 on_Mission_Initialize\n"
                "node 2 add_number variable=starts amount=1\n"
                "node 3 get_number variable=starts\n"
                "node 4 at_least b=3\n"
                "node 5 branch\n"
                "node 6 sequence\n"
                "node 7 do_once\n"
                "node 8 log message=third\n"
                "node 9 cancel_mission\n"
                "link 1 then 2 exec\nlink 2 then 5 exec\n"
                "link 1 player 2 slot\nlink 1 player 3 slot\nlink 3 out 4 a\nlink 4 out 5 if\n"
                "link 5 true 6 exec\nlink 6 1 7 exec\nlink 6 2 9 exec\nlink 7 then 8 exec\n"
                "link 3 out 8 value\n", g, error));
    CHECK(g.events.size() == 1);
    if (!g.events.empty()) {
        const graph::Node& event = *g.events[0];
        std::vector<graph::Value> outputs(event.spec->outputs.size());
        for (size_t i = 0; i < outputs.size(); ++i)
            if (event.spec->outputs[i].name == "player") outputs[i].number = 2;
        facts.outputs = outputs.data();
        Recorder host;
        for (int i = 0; i < 5; ++i) graph::Fire(event, facts, host);
        CHECK(memory.Get("starts", 2).number == 5);
        CHECK(memory.Get("starts", 0).number == 0);       // another player's slot
        CHECK(host.lines.size() == 1 && host.lines[0] == "third 3");   // do once
        CHECK(host.cancels == 3);                          // calls 3, 4 and 5
        memory.Clear();
        CHECK(memory.Get("starts", 2).number == 0);
        facts.outputs = nullptr;
    }

    // Every Nth and cooldown.
    CHECK(memory.EveryNth(1, 3) == false && !memory.EveryNth(1, 3) && memory.EveryNth(1, 3));
    CHECK(memory.Cooled(2, 10, 5) && !memory.Cooled(2, 12, 5) && memory.Cooled(2, 16, 5));
    // one mission's wait does not hold up another's
    CHECK(memory.Cooled(3, 10, 5, 100) && memory.Cooled(3, 11, 5, 101) && !memory.Cooled(3, 12, 5, 100));

    // The ready-made questions and orders do what their names say.
    {
        struct Orders : Recorder {
            std::string last;
            void OrderUnits(int order, double, double) override { last = "all " + std::to_string(order); }
            void OrderKind(int order, int kind, double, double) override {
                last = std::to_string(kind) + " " + std::to_string(order);
            }
        };
        graph::Facts f;
        f.memory = &memory;
        f.units = 8;
        f.mission_health = 0.3;
        f.mission_distance = 50000;
        f.match_seconds = 600;
        f.enemies = [](void*, double, bool at_target) { return at_target ? 0.0 : 6.0; };
        f.of_kind = [](void*, int kind, double radius) { return radius < 0 && kind == 2 ? 4.0 : 0.0; };
        const auto asks = [&](const char* preset, double value) {
            graph::Graph one;
            std::string why;
            if (!Loads("node 1 on_Mission_Initialize\nnode 2 " + std::string(preset) + " value=" +
                           std::to_string(value) + "\nnode 3 cancel_mission\nlink 1 then 2 exec\nlink 2 true 3 exec\n",
                       one, why) || one.events.empty()) {
                std::printf("preset %s: %s\n", preset, why.c_str());
                CHECK(false);
                return false;
            }
            Orders host;
            graph::Fire(*one.events[0], f, host);
            return host.cancels == 1;
        };
        CHECK(asks("if_enemies_near", 5) && !asks("if_enemies_near", 6) && asks("if_enemies_few", 7));
        CHECK(!asks("if_target_defended", 0) && asks("if_target_open", 1));
        CHECK(asks("if_health_below", 40) && !asks("if_health_above", 40));
        CHECK(asks("if_units_above", 7) && asks("if_units_below", 9));
        CHECK(asks("if_after_minute", 9) && !asks("if_before_minute", 9));
        CHECK(asks("if_target_far", 40) && asks("if_target_close", 60));
        CHECK(asks("if_have_infantry", 0) && !asks("if_have_armour", 0) && !asks("if_enemy_armour", 0));
        for (const graph::CheckPreset& c : graph::kChecks) asks(c.id, 1);
        for (const graph::OrderPreset& o : graph::kOrders) {
            graph::Graph one;
            std::string why;
            CHECK(graph::OrderNumber(o.order) != 0);
            CHECK(Loads("node 1 on_Mission_Initialize\nnode 2 " + std::string(o.id) + "\nlink 1 then 2 exec\n", one, why));
            if (one.events.empty()) continue;
            Orders host;
            graph::Fire(*one.events[0], f, host);
            const int order = graph::OrderNumber(o.order);
            CHECK(host.last == (o.kind < 0 ? "all " + std::to_string(order)
                                           : std::to_string(o.kind) + " " + std::to_string(order)));
        }
    }

    // Every named hook has an event node.
    size_t events = 0;
    for (const graph::Spec& spec : graph::Specs()) events += spec.kind == graph::Kind::Event;
    CHECK(events == 84);
    std::printf("graph language: %zu node types, %zu of them events\n", graph::Specs().size(), events);

    // Mistakes are refused with a reason, never run.
    CHECK(!Loads("node 1 units\nnode 2 rule_mission_count\nlink 1 out 2 value\n", g, error));
    CHECK(error.find("not available") != std::string::npos);
    CHECK(!Loads("node 1 add b=1\nnode 2 add b=1\nnode 3 rule_damage\n"
                 "link 1 out 2 a\nlink 2 out 1 a\nlink 1 out 3 value\n", g, error));
    CHECK(error.find("loop") != std::string::npos);
    CHECK(!Loads("node 1 on_Engine_Think\nnode 2 do_once\nnode 3 do_once\n"
                 "link 1 then 2 exec\nlink 2 then 3 exec\nlink 3 then 2 exec\n", g, error));
    CHECK(error.find("loop") != std::string::npos);
    CHECK(!Loads("node 1 on_Engine_Think\nnode 2 cancel_mission\nlink 1 then 2 exec\n", g, error));
    CHECK(error.find("not available") != std::string::npos);          // no mission there
    CHECK(!Loads("node 1 on_Engine_Think\nnode 2 on_Mission_Tick\nnode 3 log message=x\n"
                 "link 2 then 3 exec\nlink 1 player 3 value\n", g, error));
    CHECK(error.find("not the one running it") != std::string::npos);
    CHECK(!Loads("node 1 mission_type\nnode 2 rule_block_mission\nlink 1 out 2 when\n", g, error));
    CHECK(error.find("different types") != std::string::npos);
    CHECK(!Loads("node 1 on_Engine_Think\nnode 2 set_number value=1 slot=0\nlink 1 then 2 exec\n", g, error));
    CHECK(!Loads("node 1 rule_block_mission\n", g, error));
    CHECK(!Loads("node 1 number value=3\n", g, error));
    CHECK(!Loads("node 1 teleport\n", g, error));
    CHECK(!graph::Parse("not a graph", g, error));

    CHECK(Loads("node 1 divide a=5 b=0\nnode 2 rule_damage\nlink 1 out 2 value\n", g, error));
    CHECK(graph::Decide(*g.rules[0], facts).number == 0);

    CHECK(graph::FriendlyType("TMacroActionDescriptor_CorridorAttack_Specific") == "CorridorAttack");
    CHECK(graph::FriendlyType("Eugen::IA::IAStrat::TMacroAction_AirStrike_Common") == "AirStrike");
    CHECK(graph::FriendlyType("TUnitEffectIncreaseSpeedDescriptor") == "IncreaseSpeed");
}

// `wml_tests --graph file...` checks graph files the way the game would.
static int CheckGraphFiles(int count, char** paths) {
    int bad = 0;
    for (int i = 0; i < count; ++i) {
        std::ifstream in(paths[i], std::ios::binary);
        const std::string source((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
        graph::Graph g;
        std::string error;
        const bool ok = in.good() | !source.empty() ? graph::Parse(source, g, error) : false;
        std::printf("%s: %s\n", paths[i], ok ? "ok" : error.c_str());
        bad += !ok;
    }
    return bad ? 1 : 0;
}

// ---- mods against the mapped game image --------------------------------------
// Uses the loader's own runtime, so every hook a mod or the shared layer asks
// for is really patched into that (never executed) copy.
static void CheckMods(int count, char** paths) {
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    const std::wstring dir = std::wstring(temp) + L"wml_test";
    CreateDirectoryW(dir.c_str(), nullptr);
    // switch on the mods that are opt-in, so their registrations are tested
    std::ofstream((dir + L"\\wml.ini").c_str())
        << "[example_ai]\nenabled=1\n[tracer]\nenabled=1\n[probe]\nenabled=1\n";
    wml::runtime::Configure(dir, stdout, WML_WARN);
    int installed = 0, failed = 0;
    for (int i = 0; i < count; ++i) {
        wchar_t path[MAX_PATH];
        MultiByteToWideChar(CP_ACP, 0, paths[i], -1, path, MAX_PATH);
        CHECK(wml::runtime::LoadMod(path));
        wml::runtime::TakeCounts(installed, failed);
        std::printf("%s: %d raw hooks, %d failed\n", std::strrchr(paths[i], '\\') + 1, installed,
                    failed);
        CHECK(failed == 0);
    }
    wml::runtime::FinishInstall();
    wml::runtime::TakeCounts(installed, failed);
    std::printf("shared layer: %d class hooks installed, %d failed\n", installed, failed);
    CHECK(failed == 0);
}

static void UnitSourceCheck() {
    wml::UnitHealthSource source;
    CHECK(wml::FindUnitHealth(source));
    CHECK(source.records_offset == 0x530);
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--graph") == 0)
        return CheckGraphFiles(argc - 2, argv + 2);
    SelfTests();
    RuleTests();
    GraphTests();
    CHECK(wml::GlobMatch("*::TFoo*", "Eugen::IA::TFooBar"));
    CHECK(!wml::GlobMatch("*::TFoo", "Eugen::IA::TFooBar"));
    CHECK(wml::IsProtectedClass("Eugen::TSteamSomething"));
    CHECK(!wml::IsProtectedClass("Eugen::IA::IAStrat::TMacroAction_Common"));
    if (argc > 1) {
        // Mapped as data: no imports resolved, no code from the game runs.
        HMODULE game = LoadLibraryExA(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES);
        CHECK(game != nullptr);
        if (game) {
            CHECK(wml::IndexImage(game));
            std::printf("game build %u, %zu classes\n", wml::ImageBuild(), wml::ClassCount());
            UnitSourceCheck();
    const uint8_t* flag = wml::FindMultiplayerFlag();
            CHECK(flag != nullptr);
            if (flag)
                std::printf("multiplayer flag found at rva 0x%llx\n",
                            (unsigned long long)(flag - (const uint8_t*)wml::ImageBase()));
            if (argc > 2) CheckMods(argc - 2, argv + 2);
        }
    }
    std::printf(g_failed ? "%d check(s) FAILED\n" : "all checks passed\n", g_failed);
    return g_failed ? 1 : 0;
}
