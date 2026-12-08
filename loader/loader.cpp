// WARNO Mod Loader. Built as XINPUT9_1_0.dll and placed next to WARNO.exe.
//
// Start-up: DllMain redirects the game's import of _initterm_e. That is the
// first thing the game's C runtime calls, after the loader lock is released
// and before any game code or thread, so mods can be loaded and hooks patched
// there safely.
#include <windows.h>
#include <share.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "../include/wml/wml_api.h"
#include "hook.h"
#include "image.h"
#include "runtime.h"

namespace {

using wml::runtime::Log;

// ---- multiplayer guard -----------------------------------------------------
// The game keeps a "this session is multiplayer" byte,
// set by TCoreNetworkActionManager. While it is set, every mod hook is
// bypassed. It is located through the class's name at every start; if it cannot
// be found, no mods load at all.
const uint8_t* g_multiplayer_flag = nullptr;
// The build the typed hooks were checked against. Others are attempted.
constexpr uint32_t kTestedBuild = 1794999472u;

DWORD WINAPI GuardThread(void*) {
    const volatile uint8_t* flag = g_multiplayer_flag;
    bool bypassed = false;
    for (;;) {
        const bool multiplayer = *flag != 0;
        if (multiplayer != bypassed) {
            wml::SetBypass(multiplayer);
            bypassed = multiplayer;
            Log(WML_INFO, multiplayer ? "guard: multiplayer session, mod hooks switched off"
                                      : "guard: solo session, mod hooks switched on");
        }
        Sleep(100);
    }
}

void Bootstrap() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring path = exe;
    const std::wstring dir = path.substr(0, path.find_last_of(L'\\')) + L"\\wml";
    wml::runtime::Configure(dir, nullptr, WML_DEBUG);
    if (!wml::runtime::ConfigInt("loader", "enabled", 0)) return;     // opt-in via wml.ini
    wml::runtime::Configure(dir, _wfsopen((dir + L"\\wml.log").c_str(), L"w", _SH_DENYWR),
                            WML_DEBUG);
    if (!wml::IndexImage(GetModuleHandleW(nullptr))) {
        Log(WML_ERROR, "could not read the game image; no mods loaded");
        return;
    }
    Log(WML_INFO, "WML api %u, game build %u, %zu classes indexed", WML_API_VERSION,
        wml::ImageBuild(), wml::ClassCount());
#ifndef WML_TEST_HOST
    g_multiplayer_flag = wml::FindMultiplayerFlag();
    if (!g_multiplayer_flag) {
        Log(WML_ERROR, "cannot tell multiplayer apart in this game version; no mods loaded");
        return;
    }
    if (wml::ImageBuild() != kTestedBuild)
        Log(WML_WARN, "game build %u is newer than the tested %u: hooks that cannot be found "
                      "are skipped; check your mods behave", wml::ImageBuild(), kTestedBuild);
#endif
    for (const std::wstring& mod : wml::runtime::ModsInLoadOrder()) wml::runtime::LoadMod(mod);
    wml::runtime::FinishInstall();
#ifdef WML_TEST_HOST
    Log(WML_INFO, "test build: no multiplayer guard");
#else
    if (HANDLE guard = CreateThread(nullptr, 0, GuardThread, nullptr, 0, nullptr)) {
        CloseHandle(guard);
    } else {
        wml::SetBypass(true);
        Log(WML_ERROR, "could not start the multiplayer guard: mod hooks switched off");
    }
#endif
    Log(WML_INFO, "start-up complete");
}

using InitTermE = int(__cdecl*)(void*, void*);
InitTermE g_real_initterm_e = nullptr;

int __cdecl InitTermEDetour(void* first, void* last) {
    static bool done = false;
    if (!done) {
        done = true;
        Bootstrap();
    }
    return g_real_initterm_e(first, last);
}

// Find the IAT entry for `function` in the main executable and redirect it.
bool HookImport(const char* function, void* detour, void** original) {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(
        base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; desc->Name; ++desc) {
        if (!desc->OriginalFirstThunk) continue;
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + desc->OriginalFirstThunk);
        auto* iat = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + desc->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            auto* by_name = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(by_name->Name, function)) continue;
            const char* error;
            return wml::HookPointer(reinterpret_cast<void**>(&iat->u1.Function), detour, original,
                                    &error);
        }
    }
    return false;
}

// ---- XInput forwarding -----------------------------------------------------

FARPROC System(const char* name) {
    static HMODULE real = [] {
        wchar_t path[MAX_PATH];
        GetSystemDirectoryW(path, MAX_PATH);
        return LoadLibraryW((std::wstring(path) + L"\\XINPUT9_1_0.dll").c_str());
    }();
    return real ? GetProcAddress(real, name) : nullptr;
}

}  // namespace

#define FORWARD(name, params, args)                                              \
    extern "C" DWORD WINAPI Proxy_##name params {                                \
        static auto fn = reinterpret_cast<DWORD(WINAPI*) params>(System(#name)); \
        return fn ? fn args : ERROR_DEVICE_NOT_CONNECTED;                        \
    }
FORWARD(XInputGetState, (DWORD i, void* s), (i, s))
FORWARD(XInputSetState, (DWORD i, void* v), (i, v))
FORWARD(XInputGetCapabilities, (DWORD i, DWORD f, void* c), (i, f, c))
FORWARD(XInputGetDSoundAudioDeviceGuids, (DWORD i, GUID* r, GUID* c), (i, r, c))

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        HookImport("_initterm_e", InitTermEDetour, reinterpret_cast<void**>(&g_real_initterm_e));
    }
    return TRUE;
}
