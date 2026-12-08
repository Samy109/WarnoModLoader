// Hook anything without writing code. In wml.ini:
//
//   [probe]
//   enabled=1
//   pattern=Eugen::UI::*Camera*     ; classes to watch ('*' wildcard)
//   slot=-1                         ; one vtable slot, or -1 for all
//
// Calls are counted and the busiest methods are written to wml.log. Changes
// nothing in the game.
#include <windows.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <vector>

#include <wml/wml_api.h>
#include <wml/wml_slots.h>   // named slot numbers, if you edit this

namespace {

const WmlApi* g_api;
std::mutex g_mutex;
std::map<const WmlMethod*, unsigned long long> g_calls;
ULONGLONG g_last;

void Count(WmlContext*, void* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    ++g_calls[static_cast<const WmlMethod*>(user)];
    const ULONGLONG now = GetTickCount64();
    if (now - g_last < 30000) return;
    g_last = now;
    std::vector<std::pair<unsigned long long, const WmlMethod*>> top;
    for (const auto& entry : g_calls) top.push_back({entry.second, entry.first});
    std::sort(top.rbegin(), top.rend());
    g_api->log(WML_INFO, "probe: %zu methods called so far; busiest:", top.size());
    for (size_t i = 0; i < top.size() && i < 40; ++i) {
        const WmlMethod* m = top[i].second;
        g_api->log(WML_INFO, "probe: %10llu  %s [slot %u, offset %u, rva 0x%x]", top[i].first,
                   m->class_name, m->slot, m->this_offset, m->rva);
    }
}

}  // namespace

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    if (!api->config_int("probe", "enabled", 0)) return 1;
    if (api->api_version < 3) return 0;
    char pattern[256];
    api->config_string("probe", "pattern", "", pattern, sizeof pattern);
    if (!pattern[0]) {
        api->log(WML_WARN, "probe: set [probe] pattern in wml.ini");
        return 1;
    }
    g_last = GetTickCount64();
    api->observe_matching(pattern, api->config_int("probe", "slot", -1), Count, nullptr);
    return 1;
}
