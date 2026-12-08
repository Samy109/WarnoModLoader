#include "events.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <map>

namespace wml { namespace events {
namespace {

struct Handler {
    void* fn;
    void* user;
    int mod;
};

constexpr int kMaxMods = 256;
LogFn g_log = nullptr;
std::vector<std::string> g_mods;
std::atomic<bool> g_disabled[kMaxMods];
std::vector<Handler> g_handlers[WML_DECISION_COUNT];   // fixed after start-up
std::map<std::string, std::vector<Watcher>> g_watchers;

// Calls into mod code are isolated: a fault switches that mod off instead of
// ending the game. (Memory the mod already damaged stays damaged.)
bool CallAdjust(void* fn, const WmlDecisionInfo* info, float value, void* user, float* out) {
    __try {
        *out = reinterpret_cast<WmlAdjustFn>(fn)(info, value, user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallVeto(void* fn, const WmlDecisionInfo* info, void* user, int* out) {
    __try {
        *out = reinterpret_cast<WmlVetoFn>(fn)(info, user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallReplace(void* fn, const WmlDecisionInfo* info, uint32_t current, void* user,
                 uint32_t* out) {
    __try {
        *out = reinterpret_cast<WmlReplaceFn>(fn)(info, current, user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallWatch(WmlEventFn fn, const WmlEvent* event, void* user) {
    __try {
        fn(event, user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

void Reset(LogFn log) {
    g_log = log;
    g_mods.clear();
    for (auto& flag : g_disabled) flag = false;
    for (auto& list : g_handlers) list.clear();
    g_watchers.clear();
}

int AddMod(const std::string& name) {
    if (g_mods.size() >= kMaxMods) return kMaxMods - 1;
    g_mods.push_back(name);
    return static_cast<int>(g_mods.size()) - 1;
}

const char* ModName(int mod) {
    return mod >= 0 && mod < static_cast<int>(g_mods.size()) ? g_mods[mod].c_str() : "loader";
}

void Disable(int mod, const char* why) {
    if (mod < 0 || mod >= kMaxMods || g_disabled[mod].exchange(true)) return;
    if (g_log)
        g_log(WML_ERROR, "%s: %s; its shared callbacks are switched off", ModName(mod), why);
}

bool Disabled(int mod) { return mod >= 0 && mod < kMaxMods && g_disabled[mod]; }

const char* DecisionName(int decision) {
    static const char* const names[WML_DECISION_COUNT] = {
        "mission count", "damage",       "danger",       "path cost",   "launch",
        "prepare",       "mission type", "phase change", "unit effect", "corridor"};
    return decision >= 0 && decision < WML_DECISION_COUNT ? names[decision] : "?";
}

Kind DecisionKind(int decision) {
    if (decision <= WML_PATH_COST) return Kind::Adjust;
    if (decision <= WML_UNIT_EFFECT) return Kind::Veto;
    return Kind::Replace;
}

bool Add(int decision, Kind kind, void* fn, void* user, int mod) {
    static const char* const kinds[] = {"adjust", "veto", "replace"};
    if (decision < 0 || decision >= WML_DECISION_COUNT || !fn) return false;
    if (kind != DecisionKind(decision)) {
        if (g_log)
            g_log(WML_ERROR, "%s: '%s' does not allow %s, only %s", ModName(mod),
                  DecisionName(decision), kinds[static_cast<int>(kind)],
                  kinds[static_cast<int>(DecisionKind(decision))]);
        return false;
    }
    if (kind == Kind::Replace && !g_handlers[decision].empty()) {
        if (g_log)
            g_log(WML_WARN,
                  "conflict: %s wants to decide '%s' but %s already does, so %s is refused "
                  "([loader] order in wml.ini picks the winner)",
                  ModName(mod), DecisionName(decision), ModName(g_handlers[decision][0].mod),
                  ModName(mod));
        return false;
    }
    g_handlers[decision].push_back({fn, user, mod});
    return true;
}

void AddWatch(const std::string& hook, int when, WmlEventFn fn, void* user, int mod) {
    g_watchers[hook].push_back({fn, user, mod, when});
}

bool Has(int decision) { return !g_handlers[decision].empty(); }

const std::vector<Watcher>* Watchers(const std::string& hook) {
    auto it = g_watchers.find(hook);
    return it == g_watchers.end() ? nullptr : &it->second;
}

float Adjust(int decision, const WmlDecisionInfo& info, float value, float low, float high) {
    for (const Handler& h : g_handlers[decision]) {
        if (Disabled(h.mod)) continue;
        float next = value;
        if (!CallAdjust(h.fn, &info, value, h.user, &next)) {
            Disable(h.mod, "crashed while adjusting");
            continue;
        }
        if (!std::isfinite(next)) continue;
        value = next < low ? low : next > high ? high : next;
    }
    return value;
}

bool Veto(int decision, const WmlDecisionInfo& info) {
    bool vetoed = false;
    for (const Handler& h : g_handlers[decision]) {
        if (Disabled(h.mod)) continue;
        int answer = 0;
        if (!CallVeto(h.fn, &info, h.user, &answer)) Disable(h.mod, "crashed in a veto");
        else if (answer) vetoed = true;
    }
    return vetoed;
}

uint32_t Replace(int decision, const WmlDecisionInfo& info, uint32_t current) {
    for (const Handler& h : g_handlers[decision]) {
        if (Disabled(h.mod)) continue;
        uint32_t answer = current;
        if (!CallReplace(h.fn, &info, current, h.user, &answer))
            Disable(h.mod, "crashed while choosing");
        else
            return answer;
    }
    return current;
}

void Notify(const std::vector<Watcher>* watchers, WmlEvent& event, int when) {
    if (!watchers) return;
    event.when = when;
    for (const Watcher& w : *watchers) {
        if (w.when != when || Disabled(w.mod)) continue;
        const WmlEvent copy = event;      // watchers cannot affect each other
        if (!CallWatch(w.fn, &copy, w.user)) Disable(w.mod, "crashed while watching");
    }
}

void Report() {
    if (!g_log) return;
    for (int d = 0; d < WML_DECISION_COUNT; ++d) {
        if (g_handlers[d].empty()) continue;
        std::string names;
        for (const Handler& h : g_handlers[d])
            names += (names.empty() ? "" : ", ") + std::string(ModName(h.mod));
        g_log(WML_INFO, "decision '%s': %s%s", DecisionName(d), names.c_str(),
              g_handlers[d].size() < 2 ? ""
              : DecisionKind(d) == Kind::Adjust ? "  (shared, applied in this order)"
                                                : "  (shared, any one can block)");
    }
}

}}  // namespace wml::events
