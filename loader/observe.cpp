#include "observe.h"

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <mutex>

#include "hook.h"

static_assert(offsetof(WmlContext, rcx) == 0x00, "thunk.asm layout");
static_assert(offsetof(WmlContext, stack) == 0x30, "thunk.asm layout");
static_assert(offsetof(WmlContext, hook) == 0x38, "thunk.asm layout");
static_assert(offsetof(WmlContext, xmm) == 0x40, "thunk.asm layout");
static_assert(offsetof(WmlContext, skip) == 0xA0, "thunk.asm layout");

extern "C" void WmlThunk();

namespace {

struct Observer {
    WmlObserveFn callback;
    void* user;
    void* original;
};

constexpr size_t kStubSize = 64;    // Observer (24) + code (24), rounded up

// Executable memory for stubs. Never freed: hooks live as long as the process.
uint8_t* NewStub() {
    static std::mutex mutex;
    static uint8_t* page = nullptr;
    static size_t used = 0;
    std::lock_guard<std::mutex> lock(mutex);
    if (!page || used + kStubSize > 0x10000) {
        page = static_cast<uint8_t*>(
            VirtualAlloc(nullptr, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        used = 0;
        if (!page) return nullptr;
    }
    uint8_t* out = page + used;
    used += kStubSize;
    return out;
}

// Block layout: [Observer][mov r11, observer][jmp WmlThunk]
Observer* MakeObserver(WmlObserveFn callback, void* user, void** entry) {
    uint8_t* block = NewStub();
    if (!block) return nullptr;
    auto* observer = reinterpret_cast<Observer*>(block);
    *observer = {callback, user, nullptr};
    uint8_t* code = block + sizeof(Observer);
    code[0] = 0x49;
    code[1] = 0xBB;                                  // mov r11, imm64
    std::memcpy(code + 2, &observer, 8);
    code[10] = 0xFF;
    code[11] = 0x25;                                 // jmp qword [rip+0]
    std::memset(code + 12, 0, 4);
    void* thunk = reinterpret_cast<void*>(&WmlThunk);
    std::memcpy(code + 16, &thunk, 8);
    FlushInstructionCache(GetCurrentProcess(), code, 24);
    *entry = code;
    return observer;
}

}  // namespace

extern "C" void* WmlDispatch(WmlContext* context) {
    auto* observer = static_cast<Observer*>(context->hook);
    context->hook = observer->user;
    observer->callback(context, observer->user);
    return context->skip ? nullptr : observer->original;
}

namespace wml {

bool ObserveFunction(void* target, WmlObserveFn callback, void* user, const char** error) {
    void* entry = nullptr;
    Observer* observer = MakeObserver(callback, user, &entry);
    if (!observer) {
        *error = "out of memory for hook stub";
        return false;
    }
    return HookFunction(target, entry, &observer->original, error);
}

bool ObserveSlot(void** slot, WmlObserveFn callback, void* user, const char** error) {
    void* entry = nullptr;
    Observer* observer = MakeObserver(callback, user, &entry);
    if (!observer) {
        *error = "out of memory for hook stub";
        return false;
    }
    return HookVtableSlot(slot, entry, &observer->original, error);
}

}  // namespace wml
