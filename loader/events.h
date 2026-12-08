// Who takes part in which decision, and the rules for combining them.
// Knows nothing about the game, so every rule is testable on its own.
#pragma once
#include <string>
#include <vector>

#include "../include/wml/wml_api.h"

namespace wml { namespace events {

enum class Kind { Adjust, Veto, Replace };

using LogFn = void (*)(int level, const char* fmt, ...);

struct Watcher {
    WmlEventFn fn;
    void* user;
    int mod;
    int when;
};

void Reset(LogFn log);                      // forget everything (start-up, tests)
int AddMod(const std::string& name);        // returns the mod's id
const char* ModName(int mod);
void Disable(int mod, const char* why);     // after a fault: stop calling it
bool Disabled(int mod);

const char* DecisionName(int decision);
Kind DecisionKind(int decision);

// Registration happens during start-up, on one thread. False if refused.
bool Add(int decision, Kind kind, void* fn, void* user, int mod);
void AddWatch(const std::string& hook, int when, WmlEventFn fn, void* user, int mod);

bool Has(int decision);
const std::vector<Watcher>* Watchers(const std::string& hook);   // nullptr if none

// Every adjuster in load order; each sees the previous result. Each result is
// held within [low, high]; values that are not finite are ignored.
float Adjust(int decision, const WmlDecisionInfo& info, float value, float low, float high);
// True if any mod says no. All are asked, so each sees every question.
bool Veto(int decision, const WmlDecisionInfo& info);
// The single owner's answer, or `current`.
uint32_t Replace(int decision, const WmlDecisionInfo& info, uint32_t current);
void Notify(const std::vector<Watcher>* watchers, WmlEvent& event, int when);

void Report();                              // who shares what, written to the log

}}  // namespace wml::events
