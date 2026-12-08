// A mission type of our own: "pincer". It takes over the computer's attacks once they
// have their units, sends half to each side of the target, then closes in. Off by default.
// Written up in docs/CUSTOM_MISSIONS.md. Experimental.
#include <windows.h>

#include <map>

#include <wml/wml.hpp>

namespace {

const WmlApi* g_api;
float g_spread;                 // how far to each side, in map units
int g_flank_ms, g_total_ms;

struct Target {
    float x, y;
    uint32_t id;            // mission id: a later mission can reuse the same address
};
std::map<void*, Target> g_targets;          // learned from the game
struct State {
    ULONGLONG began = 0, last = 0;
};
std::map<void*, State> g_running;

// The game asks missions where they are heading: remember the answer.
void OnLocation(float*, void* mission, float* out_xy, uint64_t, uint64_t) {
    float xy[2];
    if (out_xy && g_api->safe_read(out_xy, xy, sizeof xy) && (xy[0] || xy[1]))
        g_targets[mission] = {xy[0], xy[1], wml::Mission(mission).Id()};
}

int Claim(void* mission, void*) {
    const wml::Mission m(mission);
    const auto it = g_targets.find(mission);
    const bool known = it != g_targets.end() && it->second.id == m.Id();
    if (known && m.UnitCount()) return 1;
    static int said;
    if (said < 10) {
        ++said;
        g_api->log(WML_INFO, "pincer: left an attack to the game (%s, %u units)",
                   known ? "target known" : "no target known", m.UnitCount());
    }
    return 0;
}

void Start(void* mission, void*) {
    g_running[mission] = {GetTickCount64(), 0};
    const Target t = g_targets[mission];
    g_api->log(WML_INFO, "pincer: %u units against %.0f, %.0f",
               wml::Mission(mission).UnitCount(), t.x, t.y);
}

int Update(void* mission, void*) {
    const wml::Mission m(mission);
    State& state = g_running[mission];
    const ULONGLONG now = GetTickCount64();
    if (!m.UnitCount() || now - state.began > static_cast<ULONGLONG>(g_total_ms)) {
        g_running.erase(mission);
        return 0;                                    // finished
    }
    if (state.last && now - state.last < 15000) return 1;   // do not repeat orders every tick
    state.last = now;

    const Target t = g_targets[mission];
    if (now - state.began < static_cast<ULONGLONG>(g_flank_ms)) {
        uint32_t left[256], right[256], nl = 0, nr = 0;
        for (uint32_t i = 0; i < m.UnitCount() && i < 512; ++i) {
            const uint32_t id = wml::mission_unit(g_api, mission, i);
            if (i % 2) right[nr++] = id;
            else left[nl++] = id;
        }
        wml::order_units(g_api, left, nl, wml::Order::MoveAndAttack, t.x - g_spread, t.y);
        wml::order_units(g_api, right, nr, wml::Order::MoveAndAttack, t.x + g_spread, t.y);
    } else {
        wml::order_mission(g_api, mission, wml::Order::MoveAndAttack, t.x, t.y);
    }
    return 1;
}

}  // namespace

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    if (!api->config_int("pincer", "enabled", 0)) return 1;
    g_spread = static_cast<float>(api->config_int("pincer", "spread", 30000));
    g_flank_ms = 1000 * api->config_int("pincer", "flank_seconds", 45);
    g_total_ms = 1000 * api->config_int("pincer", "mission_seconds", 240);

    WmlMissionType pincer{};
    pincer.host = "Attack";                 // corridor and objective attacks
    pincer.claim = Claim;
    pincer.start = Start;
    pincer.update = Update;
    const bool location = wml::watch_after<wml::ai::hooks::Mission_GetLocation>(api, OnLocation);
    return location && wml::custom_mission(api, pincer);
}
