// Hooking primitives. No third-party dependencies.
#pragma once
#include <cstddef>
#include <cstdint>

namespace wml {

struct Insn {
    uint32_t length = 0;
    int32_t rel_offset = -1;  // offset of a RIP-relative disp32 / rel32 field, or -1
};

// Decodes the subset of x86-64 that MSVC emits in prologues and short leading
// code. Returns false for anything it cannot relocate safely.
bool DecodeInsn(const uint8_t* p, Insn& out);

// Detour the function at `target`. `original` receives the next link in the chain.
bool HookFunction(void* target, void* detour, void** original, const char** error);

// Overwrite a single pointer (vtable or import slot). `original` receives the old value.
bool HookPointer(void** slot, void* detour, void** original, const char** error);

// HookPointer for a mod's vtable hook: SetBypass() controls it.
bool HookVtableSlot(void** slot, void* detour, void** original, const char** error);

// true: every mod hook installed so far goes straight to the game's own code.
// false: the hooks are live again. Each switch is one atomic pointer write.
void SetBypass(bool bypass);

}  // namespace wml
