#include "hook.h"

#include <windows.h>

#include <cstring>
#include <map>
#include <mutex>
#include <vector>

namespace wml {
namespace {

// Operand layout of an opcode.
enum : uint32_t { kModRM = 1, kImm8 = 2, kImmZ = 4, kRel32 = 8, kImmV = 16, kBad = 0x80000000u };

uint32_t OneByte(uint8_t op) {
    if (op < 0x40) {                       // add/or/adc/sbb/and/sub/xor/cmp blocks
        switch (op & 7) {
            case 0: case 1: case 2: case 3: return kModRM;
            case 4: return kImm8;
            case 5: return kImmZ;
            default: return kBad;
        }
    }
    if (op >= 0x50 && op <= 0x5F) return 0;            // push/pop
    if (op >= 0xB0 && op <= 0xB7) return kImm8;
    if (op >= 0xB8 && op <= 0xBF) return kImmV;
    switch (op) {
        case 0x63: case 0x84: case 0x85: case 0x86: case 0x87: case 0x88:
        case 0x89: case 0x8A: case 0x8B: case 0x8D: case 0xD1: case 0xD3:
        case 0xF6: case 0xF7: case 0xFF: return kModRM;
        case 0x68: return kImmZ;
        case 0x69: return kModRM | kImmZ;
        case 0x6A: return kImm8;
        case 0x6B: case 0x80: case 0x83: case 0xC0: case 0xC1: case 0xC6:
            return kModRM | kImm8;
        case 0x81: case 0xC7: return kModRM | kImmZ;
        case 0x90: case 0x98: case 0x99: case 0x9C: case 0x9D: return 0;
        case 0xA8: return kImm8;
        case 0xA9: return kImmZ;
        case 0xE8: case 0xE9: return kRel32;
        default: return kBad;              // includes ret, int3 and rel8 branches
    }
}

uint32_t TwoByte(uint8_t op) {
    if (op >= 0x40 && op <= 0x4F) return kModRM;       // cmov
    if (op >= 0x90 && op <= 0x9F) return kModRM;       // setcc
    if (op >= 0x50 && op <= 0x6F) return kModRM;       // SSE
    if (op >= 0xD1 && op <= 0xFE) return kModRM;       // SSE integer and conversions
    switch (op) {
        case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15:
        case 0x16: case 0x17: case 0x1F: case 0x28: case 0x29: case 0x2A:
        case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x2F: case 0x7E:
        case 0x7F: case 0xAF: case 0xB6: case 0xB7: case 0xBE: case 0xBF:
        case 0xD6: case 0xEF: return kModRM;
        case 0x70: case 0xC6: return kModRM | kImm8;
        default: return kBad;
    }
}

constexpr size_t kPatchSize = 5;            // jmp rel32
constexpr size_t kBlockSize = 128;          // relay slot + relay + trampoline

std::mutex g_mutex;
std::map<void*, void**> g_inline;           // target -> chain slot

// What each hooked pointer holds with mods off and with mods on.
struct Switch { void* game; void* mods; };
std::map<void**, Switch> g_switches;

void Remember(void** slot, void* game, void* mods) {
    auto it = g_switches.find(slot);
    if (it == g_switches.end()) g_switches[slot] = {game, mods};
    else it->second.mods = mods;
}

constexpr size_t kChunk = 0x10000;

uint8_t* AllocNear(uint8_t* target) {
    static std::vector<std::pair<uint8_t*, size_t>> pages;  // chunk, bytes used
    const intptr_t kRange = 0x70000000;
    auto near_enough = [&](uint8_t* p) {
        intptr_t d = p - target;
        return d > -kRange && d < kRange;
    };
    for (auto it = pages.rbegin(); it != pages.rend(); ++it) {
        auto& page = *it;
        if (near_enough(page.first) && page.second + kBlockSize <= kChunk) {
            uint8_t* out = page.first + page.second;
            page.second += kBlockSize;
            return out;
        }
    }
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const uintptr_t gran = si.dwAllocationGranularity;
    const uintptr_t base = reinterpret_cast<uintptr_t>(target) & ~(gran - 1);
    static uintptr_t resume = 0;            // do not rescan regions already full
    if (!resume) resume = gran;
    for (uintptr_t step = resume; step < static_cast<uintptr_t>(kRange); step += gran) {
        for (uintptr_t addr : {base - step, base + step}) {
            void* p = VirtualAlloc(reinterpret_cast<void*>(addr), kChunk,
                                   MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (p) {
                pages.push_back({static_cast<uint8_t*>(p), kBlockSize});
                resume = step;
                return static_cast<uint8_t*>(p);
            }
        }
    }
    return nullptr;
}

// Length of the function at `p` according to its module's exception table
// (.pdata). Functions without unwind data (leaves) have no entry: returns 0.
size_t FunctionLength(const uint8_t* p) {
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(p, &info, sizeof info) || !info.AllocationBase) return 0;
    const auto* base = static_cast<const uint8_t*>(info.AllocationBase);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    const auto* table = reinterpret_cast<const RUNTIME_FUNCTION*>(base + dir.VirtualAddress);
    const DWORD rva = static_cast<DWORD>(p - base);
    size_t low = 0, high = dir.Size / sizeof(RUNTIME_FUNCTION);
    while (low < high) {
        const size_t mid = (low + high) / 2;
        if (table[mid].BeginAddress == rva) return table[mid].EndAddress - rva;
        if (table[mid].BeginAddress < rva) low = mid + 1;
        else high = mid;
    }
    return 0;
}

// Does any short or conditional branch after the prologue target (0, moved)?
// Walks whole instructions; if it meets one it cannot decode, it treats every
// remaining byte as a possible branch, which can only refuse more.
bool BranchesInto(const uint8_t* src, size_t moved) {
    const size_t length = FunctionLength(src);
    const size_t limit = length && length < 160 ? length : 160;
    const auto bad = [&](ptrdiff_t to) { return to > 0 && to < static_cast<ptrdiff_t>(moved); };
    bool exact = true;
    size_t i = moved;
    while (i + 1 < limit) {
        // Without a table entry, stop at the padding between functions.
        if (!length && src[i] == 0xCC) break;
        const uint8_t op = src[i];
        const bool short_branch = op == 0xEB || (op & 0xF0) == 0x70;
        if (short_branch && bad(static_cast<ptrdiff_t>(i) + 2 + static_cast<int8_t>(src[i + 1])))
            return true;
        if (!exact) { ++i; continue; }
        Insn insn;
        if (short_branch) {
            i += 2;
        } else if (op == 0xC3 || op == 0xCC) {
            if (!length) break;
            i += 1;
        } else if (op == 0xE9) {                                     // jmp rel32
            if (i + 5 > limit) break;
            int32_t rel;
            std::memcpy(&rel, src + i + 1, 4);
            if (bad(static_cast<ptrdiff_t>(i) + 5 + rel)) return true;
            i += 5;
        } else if (op == 0x0F && (src[i + 1] & 0xF0) == 0x80) {      // jcc rel32
            if (i + 6 > limit) break;
            int32_t rel;
            std::memcpy(&rel, src + i + 2, 4);
            if (bad(static_cast<ptrdiff_t>(i) + 6 + rel)) return true;
            i += 6;
        } else if (DecodeInsn(src + i, insn)) {
            i += insn.length;
        } else {
            exact = false;
        }
    }
    return false;
}

bool Fits32(intptr_t v) { return v >= INT32_MIN && v <= INT32_MAX; }

void WriteRel32(uint8_t* at, intptr_t value) {
    int32_t v = static_cast<int32_t>(value);
    std::memcpy(at, &v, 4);
}

bool Fail(const char** error, const char* why) {
    if (error) *error = why;
    return false;
}

}  // namespace

bool DecodeInsn(const uint8_t* p, Insn& out) {
    out = Insn{};
    uint32_t i = 0;
    bool op16 = false, rex_w = false;
    while (p[i] == 0x66 || p[i] == 0xF2 || p[i] == 0xF3) {
        if (p[i] == 0x66) op16 = true;
        if (++i > 3) return false;
    }
    if ((p[i] & 0xF0) == 0x40) rex_w = (p[i++] & 8) != 0;

    uint8_t op = p[i++];
    uint32_t flags;
    const bool two = op == 0x0F;
    if (two) {
        op = p[i++];
        flags = TwoByte(op);
    } else {
        flags = OneByte(op);
    }
    if (flags & kBad) return false;

    if (flags & kModRM) {
        const uint8_t modrm = p[i++];
        const uint8_t mod = modrm >> 6, reg = (modrm >> 3) & 7, rm = modrm & 7;
        uint32_t disp = mod == 1 ? 1 : mod == 2 ? 4 : 0;
        if (mod != 3 && rm == 4) {
            const uint8_t sib = p[i++];
            if (mod == 0 && (sib & 7) == 5) disp = 4;
        } else if (mod == 0 && rm == 5) {
            disp = 4;
            out.rel_offset = static_cast<int32_t>(i);
        }
        i += disp;
        // test r/m, imm lives in group F6/F7 with /0 or /1.
        if (!two && (op == 0xF6 || op == 0xF7) && reg < 2)
            i += op == 0xF6 ? 1 : (op16 ? 2 : 4);
    }
    if (flags & kImm8) i += 1;
    if (flags & kImmZ) i += op16 ? 2 : 4;
    if (flags & kImmV) i += rex_w ? 8 : (op16 ? 2 : 4);
    if (flags & kRel32) {
        out.rel_offset = static_cast<int32_t>(i);
        i += 4;
    }
    out.length = i;
    return true;
}

bool HookPointer(void** slot, void* detour, void** original, const char** error) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(slot, &mbi, sizeof mbi) &&
        (mbi.Protect == PAGE_READWRITE || mbi.Protect == PAGE_EXECUTE_READWRITE)) {
        if (original) *original = *slot;
        InterlockedExchangePointer(slot, detour);
        return true;
    }
    const bool exec = mbi.Protect == PAGE_EXECUTE || mbi.Protect == PAGE_EXECUTE_READ ||
                      mbi.Protect == PAGE_EXECUTE_WRITECOPY;
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), exec ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE, &old))
        return Fail(error, "VirtualProtect failed on pointer slot");
    if (original) *original = *slot;
    InterlockedExchangePointer(slot, detour);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

bool HookVtableSlot(void** slot, void* detour, void** original, const char** error) {
    std::lock_guard<std::mutex> lock(g_mutex);
    void* before = nullptr;
    if (!HookPointer(slot, detour, &before, error)) return false;
    if (original) *original = before;
    Remember(slot, before, detour);
    return true;
}

void SetBypass(bool bypass) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const char* ignored;
    for (const auto& entry : g_switches)
        HookPointer(entry.first, bypass ? entry.second.game : entry.second.mods, nullptr, &ignored);
}

bool HookFunction(void* target, void* detour, void** original, const char** error) {
    std::lock_guard<std::mutex> lock(g_mutex);

    auto existing = g_inline.find(target);
    if (existing != g_inline.end()) {                  // chain onto earlier hook
        if (original) *original = *existing->second;
        InterlockedExchangePointer(existing->second, detour);
        Remember(existing->second, nullptr, detour);
        return true;
    }

    uint8_t* src = static_cast<uint8_t*>(target);
    uint8_t* block = AllocNear(src);
    if (!block) return Fail(error, "no free memory within jump range");

    void** slot = reinterpret_cast<void**>(block);     // +0   chain head
    uint8_t* relay = block + 8;                        // +8   jmp [slot]
    uint8_t* tramp = block + 16;                       // +16  moved instructions

    relay[0] = 0xFF;
    relay[1] = 0x25;
    WriteRel32(relay + 2, reinterpret_cast<uint8_t*>(slot) - (relay + 6));

    size_t moved = 0;
    while (moved < kPatchSize) {
        Insn insn;
        if (!DecodeInsn(src + moved, insn))
            return Fail(error, "function starts with an instruction that cannot be relocated");
        // A moved call would return into the trampoline, which has no unwind
        // data, so an exception or stack walk inside the callee would crash.
        const uint8_t* op = src + moved;
        while ((*op & 0xF0) == 0x40 || *op == 0x66) ++op;
        if (*op == 0xE8 || (*op == 0xFF && ((op[1] >> 3) & 7) == 2))
            return Fail(error, "function calls out within its first bytes");
        std::memcpy(tramp + moved, src + moved, insn.length);
        if (insn.rel_offset >= 0) {
            int32_t rel;
            std::memcpy(&rel, src + moved + insn.rel_offset, 4);
            const intptr_t fixed = static_cast<intptr_t>(rel) + (src - tramp);
            if (!Fits32(fixed)) return Fail(error, "relative operand out of range after move");
            WriteRel32(tramp + moved + insn.rel_offset, fixed);
        }
        moved += insn.length;
    }
    // A branch back into the overwritten bytes would land mid-instruction.
    if (BranchesInto(src, moved))
        return Fail(error, "function branches back into its first bytes");
    uint8_t* back = tramp + moved;
    back[0] = 0xE9;
    WriteRel32(back + 1, (src + moved) - (back + 5));

    *slot = detour;
    if (original) *original = tramp;

    DWORD old;
    if (!VirtualProtect(src, moved, PAGE_EXECUTE_READWRITE, &old))
        return Fail(error, "VirtualProtect failed on target code");
    src[0] = 0xE9;
    WriteRel32(src + 1, relay - (src + 5));
    std::memset(src + kPatchSize, 0xCC, moved - kPatchSize);
    VirtualProtect(src, moved, old, &old);
    FlushInstructionCache(GetCurrentProcess(), src, moved);
    FlushInstructionCache(GetCurrentProcess(), block, kBlockSize);

    g_inline[target] = slot;
    Remember(slot, tramp, detour);
    return true;
}

}  // namespace wml
