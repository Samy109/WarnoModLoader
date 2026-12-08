// Smallest possible mod: proves the loader runs and can see the game's classes.
// Installs no hooks and changes nothing.
#include <wml/wml_api.h>

WML_EXPORT int WmlModInit(const WmlApi* api) {
    api->log(WML_INFO, "hello: loaded, game build %u", api->game_build());
    const char* probes[] = {
        "Eugen::IA::IAStrat::TStrategeIA",
        "Eugen::IA::IAStrat::TMacroAction_Common",
        "Eugen::IA::IAStrat::TProductionChooser_Specific",
    };
    for (const char* name : probes)
        api->log(WML_INFO, "hello: %s has %u virtual methods", name, api->vtable_size(name, 0));
    return 1;
}
