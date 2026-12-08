// Stand-in for the game: imports XINPUT9_1_0.dll and uses the dynamic CRT, so
// the loader starts exactly as it does inside WARNO.exe.
#include <windows.h>
#include <xinput.h>

#include <cstdio>

struct Probe { virtual ~Probe() {} };   // gives the image some type information to index

int main() {
    Probe* probe = new Probe();
    XINPUT_STATE state{};
    const DWORD result = XInputGetState(0, &state);
    delete probe;
    HMODULE loader = GetModuleHandleW(L"XINPUT9_1_0.dll");
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(loader, path, MAX_PATH);
    std::printf("XInputGetState=%lu proxy=%ls\n", result, path);
    return result == ERROR_SUCCESS || result == ERROR_DEVICE_NOT_CONNECTED ? 0 : 1;
}
