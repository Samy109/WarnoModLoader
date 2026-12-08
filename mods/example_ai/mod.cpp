// Example behaviour mod. It changes how the AI plays, so it does nothing unless
// [example_ai] enabled=1 is set in wml.ini.
//
//   1. Pressure: asks for more attack missions than the strategy file does.
//   2. Massing:  a new corridor attack waits until it has enough units. Only its
//      first launch is delayed: running missions return to ReadyToLaunch often,
//      usually with few units left, and holding those would stall them.
//
// It only states wishes; the loader calls the game and combines them with other
// mods. Single player only - see docs/MAKING_MODS.md.
#include <wml/wml.hpp>

namespace {

const WmlApi* g_api;
int g_attack_percent, g_min_units;

float MoreAttacks(const wml::Info& info, float wanted) {
    if (!std::strstr(info.subject_class, "Attack")) return wanted;
    return wanted * g_attack_percent / 100.0f;
}

bool WaitForUnits(wml::Mission mission, bool first_launch) {
    char name[200];
    return first_launch &&
           std::strstr(wml::ai::ShortClass(g_api, mission.p, name, sizeof name),
                       "CorridorAttack") &&
           static_cast<int>(mission.UnitCount()) < g_min_units;
}

}  // namespace

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    if (!api->config_int("example_ai", "enabled", 0)) return 1;
    g_attack_percent = api->config_int("example_ai", "attack_percent", 150);
    g_min_units = api->config_int("example_ai", "min_attack_units", 6);
    api->log(WML_INFO, "example_ai: attack missions %d%%, new corridor attacks wait for %d units",
             g_attack_percent, g_min_units);
    return wml::adjust_mission_count(api, MoreAttacks) && wml::hold_launch(api, WaitForUnits);
}
