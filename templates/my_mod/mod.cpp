// Starter mod. Copy this folder to mods\<your_mod_name>, rename the config
// section below to match, then run build.ps1 and install.ps1.
//
// As written it only logs every mission the AI creates.
#include <wml/wml.hpp>

namespace hooks = wml::ai::hooks;

namespace {

const char* const kName = "my_mod";   // must match the folder name
const WmlApi* g_api;

// "watch_after" gets the result first, then the hook's arguments.
void OnNewMission(void* mission, void* brain, void* /*descriptor*/) {
    char name[200];
    const wml::ai::Engine engine(wml::ai::Brain(brain).Engine());
    g_api->log(WML_INFO, "%s: player %u created %s", kName, engine.Player(),
               wml::ai::ShortClass(g_api, mission, name, sizeof name));
}

}  // namespace

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    if (!api->config_int(kName, "enabled", 1)) return 1;
    // Register everything here. Return 0 if something was refused.
    return wml::watch_after<hooks::Brain_AddMission>(api, OnNewMission);
}
