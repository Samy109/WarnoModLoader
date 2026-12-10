// Connects the shared decisions and watches to the game's functions.
#pragma once
#include <cstdint>

#include "../include/wml/wml_ai.h"

namespace wml { namespace bindings {

struct Limits {
    int max_extra_missions = 3;   // above what the strategy asks for
    int max_hold = 600;           // refusals in a row before a veto is ignored
};

// Install the hooks that registrations need. Call after every mod has loaded,
// so these sit outside any raw hook and are always reached first. Returns the
// number of hooks that could not be installed.
int Install(const WmlApi* api, const Limits& limits, bool any_mod_loaded);
bool KnownHook(const char* name);
// Where a hook name lives, for reporting overlap with raw hooks.
void ForEachInstalled(void (*visit)(const char* name, uint32_t rva));

// Safe actions.
void Defer(void (*fn)(void*), void* user);
void CancelMission(void* mission, const char* reason);
void CreateMission(void* brain, void* descriptor);
bool AddMissionType(const WmlMissionType& type);
void ResetMissionTypes();
void OrderUnits(const uint32_t* unit_ids, uint32_t count, int order, float x, float y, float z);
int HoldUnits(void* mission, const uint32_t* unit_ids, uint32_t count);
int UnitHealth(uint32_t unit_id, float* damage, float* max_damage);
int UnitInfo(uint32_t unit_id, uint16_t viewer, WmlUnit* out);
uint32_t ListUnits(uint16_t viewer, WmlUnit* out, uint32_t room);
int UnitKind(uint32_t unit_id, WmlKind* out);
void RunDeferred();

// ---- the decision code, exposed so it can be tested with stand-ins ----------
namespace detail {
namespace h = wml::ai::hooks;
void Configure(const WmlApi* api, const Limits& limits);
void ForgetMatch();

extern h::Brain_CountForGenerator::Fn g_count;
extern h::Brain_ProcessGenerator::Fn g_generator;
extern h::Damage_QueueHit::Fn g_damage;
extern h::Danger_AtCell::Fn g_danger;
extern h::Corridor_Choose::Fn g_corridor;

wml::ai::Count* Count(void*, wml::ai::Count*, void*, void*, int, void*);
char Generator(void*, void*, void*, uint32_t, char, char);
void Damage(void*, char, float, uint32_t, void*, void*, float*);
float Danger(void*, uint32_t, void*, uint32_t);
uint32_t Corridor(void*, void*);
bool Launch(h::Mission_Launch::Fn original, void* mission);
bool Prepare(h::Mission_Prepare::Fn original, void* mission);
bool Phase(h::SequenceCondition_Evaluate::Fn original, void* condition, void* context);
float PathCost(h::Path_CellCost::Fn original, void* self, uint32_t cell);
uint64_t EffectApply(h::UnitEffect_Apply::Fn original, void* effect, void* unit, uint64_t a3);
uint64_t EffectRemove(h::UnitEffect_Remove::Fn original, void* effect, void* unit);
}  // namespace detail

}}  // namespace wml::bindings
