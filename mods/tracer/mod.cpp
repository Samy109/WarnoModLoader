// Read-only: counts how often each named hook runs. Use it to check a hook
// fires when you expect before writing behaviour on top of it.
#include <windows.h>

#include <atomic>
#include <cstring>

#include <wml/wml.hpp>

namespace {

const WmlApi* g_api;
int g_first_calls = 3;
ULONGLONG g_summary_ms = 30000;

struct Counter {
    const char* name;
    std::atomic<unsigned long long> calls{0};
};

#define WML_NAME(hook) {#hook},
Counter g_counters[] = {WML_FUNCTION_HOOKS(WML_NAME) WML_VIRTUAL_HOOKS(WML_NAME)};
#undef WML_NAME

void Summarize() {
    static std::atomic<ULONGLONG> last{0};
    const ULONGLONG now = GetTickCount64();
    ULONGLONG previous = last.load();
    if (now - previous < g_summary_ms || !last.compare_exchange_strong(previous, now)) return;
    g_api->log(WML_INFO, "trace: ---- call totals ----");
    for (const Counter& c : g_counters)
        if (c.calls) g_api->log(WML_INFO, "trace: %-34s %llu", c.name, c.calls.load());
}

void Hit(const WmlEvent* event, void* user) {
    Counter& c = *static_cast<Counter*>(user);
    const auto n = ++c.calls;
    if (n <= static_cast<unsigned long long>(g_first_calls))
        g_api->log(WML_INFO, "trace: %s call #%llu on thread %lu", c.name, n, GetCurrentThreadId());
    if (!std::strcmp(event->hook, "Global_Update") ||
        !std::strcmp(event->hook, "Damage_ProcessQueue"))
        Summarize();
}

}  // namespace

WML_EXPORT int WmlModInit(const WmlApi* api) {
    g_api = api;
    if (api->api_version < 5) return 0;
    g_first_calls = api->config_int("tracer", "first_calls", 3);
    g_summary_ms = 1000ull * api->config_int("tracer", "summary_seconds", 30);
    int failed = 0;
    for (Counter& c : g_counters)
        if (!api->watch(c.name, WML_BEFORE, Hit, &c)) ++failed;
    api->log(failed ? WML_WARN : WML_INFO, "tracer: watching, %d refused", failed);
    return failed == 0;
}
