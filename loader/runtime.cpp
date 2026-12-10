#include "runtime.h"

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <mutex>
#include <set>

#include "bindings.h"
#include "events.h"
#include "hook.h"
#include "image.h"
#include "observe.h"

namespace wml { namespace runtime {
namespace {

std::wstring g_dir;
FILE* g_log = nullptr;
int g_min_level = WML_DEBUG;
std::mutex g_log_mutex;

bool g_hooks_open = false;
DWORD g_init_thread = 0;
int g_current_mod = -1;                 // the mod inside WmlModInit
int g_mods_loaded = 0;
int g_installed = 0, g_failed = 0;
std::vector<std::pair<uint32_t, int>> g_raw;   // (function rva, mod) of raw hooks

void WriteLog(int level, const char* fmt, va_list args) {
    if (!g_log || level < g_min_level) return;
    static const char* kNames[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::lock_guard<std::mutex> lock(g_log_mutex);
    fprintf(g_log, "%02u:%02u:%02u.%03u %-5s ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
            kNames[level < 0 || level > 3 ? 1 : level]);
    vfprintf(g_log, fmt, args);
    fputc('\n', g_log);
    fflush(g_log);
}

bool Registering(const char* what) {
    if (g_hooks_open && GetCurrentThreadId() == g_init_thread) return true;
    Log(WML_ERROR, "%s refused: only possible inside WmlModInit", what);
    return false;
}

void RememberRaw(const void* function) {
    if (g_current_mod >= 0)
        g_raw.push_back(
            {static_cast<uint32_t>(static_cast<const uint8_t*>(function) -
                                   reinterpret_cast<const uint8_t*>(wml::ImageBase())),
             g_current_mod});
}

int Result(bool ok) {
    ++(ok ? g_installed : g_failed);
    return ok;
}

constexpr const char* kProtected = "protected (ownership/online/network code)";

int HookVslot(const char* cls, uint32_t offset, uint32_t slot, void* detour, void** original) {
    if (!Registering("hook_vslot") || !cls || !detour) return 0;
    void** table = wml::FindVtable(cls, offset);
    const char* error = "no such class or slot";
    bool ok = false;
    if (wml::IsProtectedClass(cls)) {
        error = kProtected;
    } else if (table && slot < wml::VtableSize(cls, offset)) {
        const void* before = table[slot];
        ok = wml::HookVtableSlot(&table[slot], detour, original, &error);
        if (ok) RememberRaw(before);
    }
    if (!ok) Log(WML_ERROR, "hook_vslot %s[%u]: %s", cls, slot, error);
    return Result(ok);
}

int HookRva(uint32_t rva, void* detour, void** original) {
    if (!Registering("hook_function") || !detour) return 0;
    void* target = wml::RvaToPtr(rva);
    const char* error = "address outside the game image";
    bool ok = false;
    if (target && wml::IsProtectedAddress(target)) error = kProtected;
    else if (target) ok = wml::HookFunction(target, detour, original, &error);
    if (ok) RememberRaw(target);
    else Log(WML_ERROR, "hook_function 0x%X: %s", rva, error);
    return Result(ok);
}

int ObserveRva(uint32_t rva, WmlObserveFn fn, void* user) {
    if (!Registering("observe_function") || !fn) return 0;
    void* target = wml::RvaToPtr(rva);
    const char* error = "address outside the game image";
    bool ok = false;
    if (target && wml::IsProtectedAddress(target)) error = kProtected;
    else if (target) ok = wml::ObserveFunction(target, fn, user, &error);
    if (!ok) Log(WML_ERROR, "observe_function 0x%X: %s", rva, error);
    return Result(ok);
}

int ObserveVslot(const char* cls, uint32_t offset, uint32_t slot, WmlObserveFn fn, void* user) {
    if (!Registering("observe_vslot") || !cls || !fn) return 0;
    void** table = wml::FindVtable(cls, offset);
    const char* error = "no such class or slot";
    bool ok = false;
    if (wml::IsProtectedClass(cls)) error = kProtected;
    else if (table && slot < wml::VtableSize(cls, offset))
        ok = wml::ObserveSlot(&table[slot], fn, user, &error);
    if (!ok) Log(WML_ERROR, "observe_vslot %s[%u]: %s", cls, slot, error);
    return Result(ok);
}

int ObserveMatching(const char* pattern, int slot, WmlObserveFn fn, void* user) {
    if (!Registering("observe_matching") || !pattern || !fn) return 0;
    int installed = 0, failed = 0;
    wml::ForEachVtable([&](const std::string& name, uint32_t offset, void** table, uint32_t size) {
        if (!wml::GlobMatch(pattern, name.c_str()) || wml::IsProtectedClass(name)) return;
        for (uint32_t i = 0; i < size; ++i) {
            if (slot >= 0 && i != static_cast<uint32_t>(slot)) continue;
            auto* method = new WmlMethod{
                _strdup(name.c_str()), offset, i,
                static_cast<uint32_t>(reinterpret_cast<uintptr_t>(table[i]) - wml::ImageBase()),
                user};
            const char* error = "";
            if (Result(wml::ObserveSlot(&table[i], fn, method, &error))) ++installed;
            else ++failed;
        }
    });
    Log(failed ? WML_WARN : WML_INFO, "observe_matching %s slot %d: %d installed, %d failed",
        pattern, slot, installed, failed);
    return installed;
}

int Adjust(int decision, WmlAdjustFn fn, void* user) {
    return Registering("adjust") &&
           events::Add(decision, events::Kind::Adjust, reinterpret_cast<void*>(fn), user,
                       g_current_mod);
}
int Veto(int decision, WmlVetoFn fn, void* user) {
    return Registering("veto") && events::Add(decision, events::Kind::Veto,
                                              reinterpret_cast<void*>(fn), user, g_current_mod);
}
int Replace(int decision, WmlReplaceFn fn, void* user) {
    return Registering("replace") &&
           events::Add(decision, events::Kind::Replace, reinterpret_cast<void*>(fn), user,
                       g_current_mod);
}
int Watch(const char* hook, int when, WmlEventFn fn, void* user) {
    if (!Registering("watch") || !fn) return 0;
    if (!bindings::KnownHook(hook)) {
        Log(WML_ERROR, "watch: there is no hook called '%s'", hook ? hook : "");
        return 0;
    }
    events::AddWatch(hook, when, fn, user, g_current_mod);
    return 1;
}

int CustomMission(const WmlMissionType* type) {
    return Registering("custom_mission") && type && bindings::AddMissionType(*type);
}

std::wstring Widen(const char* s) {
    wchar_t buf[512] = {};
    MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, buf, 511);
    return buf;
}

std::wstring Ini() { return g_dir + L"\\wml.ini"; }

void ConfigString(const char* section, const char* key, const char* fallback, char* out,
                  uint32_t out_size) {
    if (!out || !out_size) return;
    wchar_t buf[1024];
    GetPrivateProfileStringW(Widen(section).c_str(), Widen(key).c_str(), Widen(fallback).c_str(),
                             buf, 1024, Ini().c_str());
    if (!WideCharToMultiByte(CP_UTF8, 0, buf, -1, out, out_size, nullptr, nullptr))
        out[out_size - 1] = 0;
}

const WmlApi g_api = {
    sizeof(WmlApi),
    WML_API_VERSION,
    Log,
    wml::ImageBase,
    wml::ImageBuild,
    wml::RvaToPtr,
    wml::FindVtable,
    wml::VtableSize,
    [](const void* obj, char* out, size_t n) -> int { return wml::ObjectClass(obj, out, n); },
    [](const void* obj, const char* cls) -> int { return wml::ObjectIsA(obj, cls); },
    HookVslot,
    HookRva,
    [](const void* src, void* dst, size_t n) -> int { return wml::SafeRead(src, dst, n); },
    ConfigInt,
    ConfigString,
    ObserveRva,
    ObserveVslot,
    ObserveMatching,
    wml::FindFunction,
    Adjust,
    Veto,
    Replace,
    Watch,
    bindings::Defer,
    bindings::CancelMission,
    bindings::UnitHealth,
    bindings::CreateMission,
    CustomMission,
    bindings::OrderUnits,
    bindings::UnitInfo,
    bindings::ListUnits,
    bindings::UnitKind,
    bindings::HoldUnits,
};

// Separate function because __try cannot share a frame with C++ destructors.
int CallModInit(WmlModInitFn init) {
    __try {
        return init(&g_api);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        events::Disable(g_current_mod, "crashed while loading");
        return 0;
    }
}

}  // namespace

void Log(int level, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteLog(level, fmt, args);
    va_end(args);
}

int ConfigInt(const char* section, const char* key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntW(Widen(section).c_str(), Widen(key).c_str(),
                                                  fallback, Ini().c_str()));
}

void Configure(const std::wstring& dir, FILE* log, int min_level) {
    g_dir = dir;
    g_log = log;
    g_min_level = min_level;
    g_init_thread = GetCurrentThreadId();
    g_hooks_open = true;
    g_current_mod = -1;
    g_mods_loaded = g_installed = g_failed = 0;
    g_raw.clear();
    events::Reset(Log);
    bindings::ResetMissionTypes();
}

std::vector<std::wstring> ModsInLoadOrder() {
    const std::wstring mods = g_dir + L"\\mods\\";
    std::vector<std::wstring> found;
    WIN32_FIND_DATAW data;
    HANDLE h = FindFirstFileW((mods + L"*.dll").c_str(), &data);
    if (h == INVALID_HANDLE_VALUE) return found;
    do {
        const std::wstring name = data.cFileName;
        const std::wstring section = name.substr(0, name.rfind(L'.'));
        if (GetPrivateProfileIntW(section.c_str(), L"enabled", 1, Ini().c_str()))
            found.push_back(section);
        else
            Log(WML_INFO, "%ls: disabled in wml.ini", name.c_str());
    } while (FindNextFileW(h, &data));
    FindClose(h);
    std::sort(found.begin(), found.end(),
              [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });

    char order[1024];
    ConfigString("loader", "order", "", order, sizeof order);
    std::vector<std::wstring> sorted;
    std::string name;
    for (const char* p = order;; ++p) {
        if (*p && *p != ',') {
            if (*p != ' ') name += *p;
            continue;
        }
        auto it = std::find_if(found.begin(), found.end(), [&](const std::wstring& f) {
            return !_wcsicmp(f.c_str(), Widen(name.c_str()).c_str());
        });
        if (it != found.end()) {
            sorted.push_back(*it);
            found.erase(it);
        }
        name.clear();
        if (!*p) break;
    }
    sorted.insert(sorted.end(), found.begin(), found.end());
    for (std::wstring& s : sorted) s = mods + s + L".dll";
    return sorted;
}

bool LoadMod(const std::wstring& path) {
    const std::wstring file = path.substr(path.find_last_of(L"\\/") + 1);
    char name[200] = {};
    WideCharToMultiByte(CP_UTF8, 0, file.substr(0, file.rfind(L'.')).c_str(), -1, name, 199,
                        nullptr, nullptr);
    HMODULE module = LoadLibraryW(path.c_str());
    if (!module) {
        Log(WML_ERROR, "%s: LoadLibrary failed (%lu)", name, GetLastError());
        return false;
    }
    auto init = reinterpret_cast<WmlModInitFn>(GetProcAddress(module, "WmlModInit"));
    if (!init) {
        Log(WML_ERROR, "%s: no WmlModInit export", name);
        return false;
    }
    Log(WML_INFO, "loading %s", name);
    g_current_mod = events::AddMod(name);
    const bool ok = CallModInit(init) != 0;
    if (!ok) Log(WML_ERROR, "%s: WmlModInit failed", name);
    g_current_mod = -1;
    ++g_mods_loaded;                      // never unloaded: it may have live hooks
    return ok;
}

void FinishInstall() {
    bindings::Limits limits;
    limits.max_extra_missions = ConfigInt("loader", "max_extra_missions", limits.max_extra_missions);
    limits.max_hold = ConfigInt("loader", "max_hold", limits.max_hold);
    const std::vector<std::pair<uint32_t, int>> raw = g_raw;
    g_failed += bindings::Install(&g_api, limits, g_mods_loaded > 0);
    g_hooks_open = false;
    events::Report();

    // Raw hooks sit under the shared ones: say so where they meet.
    static std::vector<std::pair<uint32_t, int>> s_raw;
    s_raw = raw;
    bindings::ForEachInstalled([](const char* hook, uint32_t rva) {
        std::set<int> mods;
        for (const auto& r : s_raw)
            if (r.first == rva) mods.insert(r.second);
        for (int mod : mods)
            Log(WML_WARN, "%s has a raw hook on %s, which other mods also use: if it skips the "
                          "original, the game's own behaviour is lost for everyone",
                events::ModName(mod), hook);
    });
}

void TakeCounts(int& installed, int& failed) {
    installed = g_installed;
    failed = g_failed;
    g_installed = g_failed = 0;
}

}}  // namespace wml::runtime
