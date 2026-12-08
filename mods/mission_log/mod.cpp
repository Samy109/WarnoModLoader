// Read-only: writes the AI's decisions to wml.log - every mission it creates and
// every state change that mission goes through. It only watches, so it can run
// next to any other mod.
#include <mutex>
#include <unordered_map>

#include <wml/wml.hpp>

namespace hooks = wml::ai::hooks;

namespace {

const WmlApi* g_api;
std::mutex g_mutex;
std::unordered_map<void*, int> g_state;

void OnNewMission(void* mission, void* brain, void* /*descriptor*/) {
    char name[200];
    const wml::ai::Engine engine(wml::ai::Brain(brain).Engine());
    g_api->log(WML_INFO, "player %u: new mission %p %s", engine.Player(), mission,
               wml::ai::ShortClass(g_api, mission, name, sizeof name));
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.erase(mission);          // the allocator may reuse an address
}

void OnStateMachine(bool alive, void* mission) {
    const wml::ai::Mission m(mission);
    const int state = m.State();
    std::lock_guard<std::mutex> lock(g_mutex);
    int& last = g_state[mission];
    if (state != last || !alive) {
        char name[200];
        g_api->log(WML_INFO, "player %u: %s %p %s -> %s (%u units)%s",
                   wml::ai::Engine(m.Engine()).Player(),
                   wml::ai::ShortClass(g_api, mission, name, sizeof name), mission,
                   wml::ai::StateName(last), wml::ai::StateName(state), m.UnitCount(),
                   alive ? "" : " [ended]");
        last = state;
    }
    if (!alive) g_state.erase(mission);
}

}  // namespace

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    return wml::watch_after<hooks::Brain_AddMission>(api, OnNewMission) &&
           wml::watch_after<hooks::Mission_RunStateMachine>(api, OnStateMachine);
}
