#include "image.h"

#include <windows.h>

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace wml {
namespace {

struct Locator {                // the compiler's x64 type locator record
    uint32_t signature, offset, cd_offset, type_rva, hierarchy_rva, self_rva;
};
struct Vtable {
    uint32_t offset;
    void** table;
    uint32_t size;
    std::vector<void*> original;    // entries as shipped, before any hook
};

uint8_t* g_base = nullptr;
uint32_t g_size = 0, g_build = 0;
uint8_t *g_text = nullptr, *g_text_end = nullptr;
std::unordered_map<std::string, std::vector<Vtable>> g_classes;  // keyed by ".?AV..."
std::unordered_set<const void*> g_protected;   // functions only protected classes use
std::unordered_map<std::string, uint32_t> g_found;   // locator -> rva
std::mutex g_found_mutex;
std::vector<uint8_t> g_pristine;               // .text as shipped, for pattern search
const RUNTIME_FUNCTION* g_pdata = nullptr;
size_t g_pdata_count = 0;

// Plain ".?AVName@Ns@@" becomes "Ns::Name"; templates are returned raw.
std::string Readable(const char* raw) {
    if (std::strlen(raw) <= 4 || raw[4] == '?') return raw;
    std::vector<std::string> parts;
    std::string current;
    for (const char* p = raw + 4; *p; ++p) {
        if (*p == '@') {
            if (!current.empty()) parts.push_back(current);
            current.clear();
        } else {
            current += *p;
        }
    }
    std::string out;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) out += (out.empty() ? "" : "::") + *it;
    return out;
}

const char* TypeName(uint32_t type_rva) {
    return reinterpret_cast<const char*>(g_base + type_rva + 16);
}

// Locator for a live object, validated so that garbage pointers are rejected.
bool LocatorOf(const void* obj, Locator& out) {
    void** vtable = nullptr;
    const uint8_t* col = nullptr;
    if (!obj || !SafeRead(obj, &vtable, sizeof vtable) || !vtable) return false;
    if (!SafeRead(vtable - 1, &col, sizeof col)) return false;
    if (col < g_base || col + sizeof(Locator) > g_base + g_size) return false;
    if (!SafeRead(col, &out, sizeof out)) return false;
    return out.signature == 1 && g_base + out.self_rva == col && out.type_rva < g_size;
}

const std::vector<Vtable>* Lookup(const char* class_name) {
    if (!class_name) return nullptr;
    if (class_name[0] == '.') {
        auto it = g_classes.find(class_name);
        return it == g_classes.end() ? nullptr : &it->second;
    }
    const std::string tail = MangleTail(class_name);
    for (const char* prefix : {".?AV", ".?AU"}) {
        auto it = g_classes.find(prefix + tail);
        if (it != g_classes.end()) return &it->second;
    }
    return nullptr;
}

const Vtable* LookupAt(const char* class_name, uint32_t offset) {
    if (const auto* list = Lookup(class_name))
        for (const Vtable& v : *list)
            if (v.offset == offset) return &v;
    return nullptr;
}

}  // namespace

std::string MangleTail(const char* class_name) {
    std::vector<std::string> parts;
    std::string current;
    for (const char* p = class_name; *p; ++p) {
        if (p[0] == ':' && p[1] == ':') {
            parts.push_back(current);
            current.clear();
            ++p;
        } else {
            current += *p;
        }
    }
    parts.push_back(current);
    std::string out;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) out += *it + "@";
    return out + "@";
}

bool SafeRead(const void* src, void* dst, size_t size) {
    __try {
        std::memcpy(dst, src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IndexImage(void* module_base) {
    g_base = static_cast<uint8_t*>(module_base);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(g_base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(g_base + dos->e_lfanew);
    g_size = nt->OptionalHeader.SizeOfImage;
    g_build = nt->FileHeader.TimeDateStamp;
    g_classes.clear();

    struct Range { uint8_t* begin; uint8_t* end; };
    Range rdata{}, data{};
    auto* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        char name[9] = {};
        std::memcpy(name, section->Name, 8);
        Range r{g_base + section->VirtualAddress,
                g_base + section->VirtualAddress + section->Misc.VirtualSize};
        if (!std::strcmp(name, ".text")) { g_text = r.begin; g_text_end = r.end; }
        if (!std::strcmp(name, ".rdata")) rdata = r;
        if (!std::strcmp(name, ".data")) data = r;
    }
    if (!g_text || !rdata.begin) return false;

    std::unordered_map<const void*, const Locator*> locators;
    for (const Range& r : {rdata, data}) {
        for (uint8_t* p = r.begin; p && p + sizeof(Locator) <= r.end; p += 4) {
            auto* col = reinterpret_cast<const Locator*>(p);
            if (col->signature == 1 && col->self_rva == static_cast<uint32_t>(p - g_base) &&
                col->type_rva && col->type_rva < g_size)
                locators.emplace(p, col);
        }
    }

    // A vtable is immediately preceded by a pointer to its locator.
    auto** q = reinterpret_cast<void**>(rdata.begin);
    auto** q_end = reinterpret_cast<void**>(rdata.begin + ((rdata.end - rdata.begin) & ~7));
    for (; q < q_end; ++q) {
        auto it = locators.find(*q);
        if (it == locators.end()) continue;
        void** table = q + 1;
        uint32_t n = 0;
        while (table + n < q_end && static_cast<uint8_t*>(table[n]) >= g_text &&
               static_cast<uint8_t*>(table[n]) < g_text_end)
            ++n;
        g_classes[TypeName(it->second->type_rva)].push_back(
            {it->second->offset, table, n, std::vector<void*>(table, table + n)});
    }
    const auto& unwind = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    g_pdata = reinterpret_cast<const RUNTIME_FUNCTION*>(g_base + unwind.VirtualAddress);
    g_pdata_count = unwind.Size / sizeof(RUNTIME_FUNCTION);
    g_found.clear();
    g_pristine.assign(g_text, g_text_end);

    g_protected.clear();
    std::unordered_set<const void*> open;
    for (const auto& entry : g_classes) {
        const bool closed = IsProtectedClass(entry.first);
        for (const Vtable& v : entry.second)
            for (uint32_t i = 0; i < v.size; ++i)
                (closed ? g_protected : open).insert(v.table[i]);
    }
    // Code shared with ordinary classes (folded stubs) stays hookable.
    for (const void* p : open) g_protected.erase(p);
    return !g_classes.empty();
}

size_t FunctionBytes(const void* p) {
    const DWORD rva = static_cast<DWORD>(static_cast<const uint8_t*>(p) - g_base);
    size_t low = 0, high = g_pdata_count;
    while (low < high) {
        const size_t mid = (low + high) / 2;
        if (g_pdata[mid].BeginAddress == rva) return g_pdata[mid].EndAddress - rva;
        if (g_pdata[mid].BeginAddress < rva) low = mid + 1;
        else high = mid;
    }
    return 0;
}

namespace {

// "48 8B ?? 05" -> bytes with -1 for wildcards.
std::vector<int> ParsePattern(const char* text) {
    std::vector<int> out;
    while (*text) {
        if (*text == ' ') { ++text; continue; }
        if (*text == '?') {
            out.push_back(-1);
            while (*text == '?') ++text;
        } else {
            char* end;
            const unsigned long byte = std::strtoul(text, &end, 16);
            if (end == text || byte > 0xFF) return {};
            out.push_back(static_cast<int>(byte));
            text = end;
        }
    }
    return out;
}

// `at` is an address in the live image; the comparison reads the clean copy, so
// functions that have already been hooked still match.
bool Matches(const uint8_t* live, const std::vector<int>& pattern) {
    if (live + pattern.size() > g_text_end) return false;
    const uint8_t* at = g_pristine.data() + (live - g_text);
    for (size_t i = 0; i < pattern.size(); ++i)
        if (pattern[i] >= 0 && at[i] != pattern[i]) return false;
    return true;
}

// The single function that starts with the pattern; 0 if none or several.
// "#k/m <pattern>" means: exactly m functions match, take number k (from 0) in
// address order. Used for twins that differ only in the addresses they call.
uint32_t ScanPattern(const char* text) {
    int index = 0, expected = 1;
    if (*text == '#') {
        char* end;
        index = static_cast<int>(std::strtol(text + 1, &end, 10));
        if (*end != '/') return 0;
        expected = static_cast<int>(std::strtol(end + 1, &end, 10));
        text = end;
    }
    const std::vector<int> pattern = ParsePattern(text);
    if (pattern.size() < 8 || pattern[0] < 0) return 0;
    const uint8_t* found = nullptr;
    int count = 0;
    for (size_t i = 0; i < g_pdata_count; ++i) {       // function starts
        const uint8_t* at = g_base + g_pdata[i].BeginAddress;
        if (at >= g_text && Matches(at, pattern)) {
            if (count == index) found = at;
            ++count;
        }
    }
    if (count == 0) {                                  // leaf functions have no entry
        for (const uint8_t* at = g_text; at < g_text_end; at += 16)
            if (Matches(at, pattern)) {
                if (count == index) found = at;
                ++count;
            }
    }
    return count == expected && found ? static_cast<uint32_t>(found - g_base) : 0;
}

}  // namespace

uint32_t FindFunction(const char* locator) {
    if (!locator || !g_base) return 0;
    std::lock_guard<std::mutex> lock(g_found_mutex);
    auto cached = g_found.find(locator);
    if (cached != g_found.end()) return cached->second;

    uint32_t rva = 0;
    if (!std::strncmp(locator, "sig:", 4)) {
        rva = ScanPattern(locator + 4);
    } else if (!std::strncmp(locator, "vt:", 3)) {
        const std::string text = locator + 3;
        const size_t a = text.find('|'), b = text.find('|', a + 1);
        if (a != std::string::npos && b != std::string::npos) {
            const uint32_t offset = std::strtoul(text.c_str() + a + 1, nullptr, 10);
            const uint32_t slot = std::strtoul(text.c_str() + b + 1, nullptr, 10);
            if (const Vtable* v = LookupAt(text.substr(0, a).c_str(), offset))
                if (slot < v->size)
                    rva = static_cast<uint32_t>(static_cast<uint8_t*>(v->original[slot]) - g_base);
        }
    }
    if (rva) g_found[locator] = rva;
    return rva;
}

const uint8_t* FindMultiplayerFlag() {
    const Vtable* v = LookupAt("Eugen::IA::TCoreNetworkActionManager", 0);
    if (!v || v->size < 2) return nullptr;
    const uint8_t* code = static_cast<const uint8_t*>(v->original[1]);
    const size_t length = FunctionBytes(code);
    // call <accessor> ; lea rcx,[rax+28h]
    for (size_t i = 0; i + 9 <= length; ++i) {
        if (code[i] != 0xE8 || std::memcmp(code + i + 5, "\x48\x8D\x48\x28", 4)) continue;
        int32_t rel;
        std::memcpy(&rel, code + i + 1, 4);
        const uint8_t* accessor = code + i + 5 + rel;
        // push rbp ; mov rbp,rsp ; lea rax,[rip+X]
        if (accessor < g_text || accessor + 11 > g_text_end ||
            std::memcmp(accessor, "\x55\x48\x89\xE5\x48\x8D\x05", 7))
            continue;
        std::memcpy(&rel, accessor + 7, 4);
        const uint8_t* flag = accessor + 11 + rel + 0x28;
        if (flag > g_base && flag < g_base + g_size) return flag;
    }
    return nullptr;
}

bool FindUnitHealth(UnitHealthSource& out) {
    // The AI's "unit health" condition asks for the world, then for the record.
    const Vtable* v = LookupAt("Eugen::IA::IAStrat::TCondition_UnitHealthStatus", 0);
    if (!v || v->size < 6) return false;
    const uint8_t* code = static_cast<const uint8_t*>(v->original[5]);
    const size_t length = FunctionBytes(code);
    UnitHealthSource found;
    for (size_t i = 0; i + 5 <= length; ++i) {
        if (code[i] != 0xE8) continue;
        int32_t rel;
        std::memcpy(&rel, code + i + 1, 4);
        const uint8_t* target = code + i + 5 + rel;
        if (target < g_text || target + 48 > g_text_end) continue;
        for (size_t j = 0; j + 11 <= 48; ++j) {
            // mov rax,[rip+X] ; mov rax,[rax+30h]
            if (!found.world_owner && !std::memcmp(target + j, "\x48\x8B\x05", 3) &&
                !std::memcmp(target + j + 7, "\x48\x8B\x40\x30", 4)) {
                std::memcpy(&rel, target + j + 3, 4);
                const uint8_t* global = target + j + 7 + rel;
                if (global > g_base && global < g_base + g_size)
                    found.world_owner = reinterpret_cast<const uint8_t* const*>(global);
            }
            // shl rax,5 ; add rax,[rsi+X]
            if (!found.records_offset && !std::memcmp(target + j, "\x48\xC1\xE0\x05\x48\x03\x86", 7))
                std::memcpy(&found.records_offset, target + j + 7, 4);
        }
    }
    if (!found.world_owner || !found.records_offset || found.records_offset > 0x10000) return false;
    out = found;
    return true;
}

bool IsProtectedClass(const std::string& name) {
    static const char* const kWords[] = {
        "Steam",   "DLC",         "Dlc",         "Ownership",  "Entitlement", "License",
        "Licence", "Network",     "Lobby",       "Matchmak",   "Socket",      "LeaderBoard",
        "Leaderboard", "Ladder",  "Account",     "Login",      "Authenti",    "Crypt",
        "Certificate", "Http",    "EugNet",      "Eugnet",     "Server"};
    for (const char* word : kWords)
        if (name.find(word) != std::string::npos) return true;
    return false;
}

bool IsProtectedAddress(const void* function) { return g_protected.count(function) != 0; }

void ForEachVtable(const VtableVisitor& visit) {
    for (const auto& entry : g_classes) {
        const std::string name = Readable(entry.first.c_str());
        for (const Vtable& v : entry.second) visit(name, v.offset, v.table, v.size);
    }
}

bool GlobMatch(const char* pattern, const char* text) {
    const char *star = nullptr, *resume = nullptr;
    while (*text) {
        if (*pattern == '*') {
            star = pattern++;
            resume = text;
        } else if (*pattern == *text) {
            ++pattern;
            ++text;
        } else if (star) {
            pattern = star + 1;
            text = ++resume;
        } else {
            return false;
        }
    }
    while (*pattern == '*') ++pattern;
    return !*pattern;
}

uintptr_t ImageBase() { return reinterpret_cast<uintptr_t>(g_base); }
uint32_t ImageBuild() { return g_build; }
size_t ClassCount() { return g_classes.size(); }
void* RvaToPtr(uint32_t rva) { return rva < g_size ? g_base + rva : nullptr; }

void** FindVtable(const char* class_name, uint32_t this_offset) {
    const Vtable* v = LookupAt(class_name, this_offset);
    return v ? v->table : nullptr;
}

uint32_t VtableSize(const char* class_name, uint32_t this_offset) {
    const Vtable* v = LookupAt(class_name, this_offset);
    return v ? v->size : 0;
}

bool ObjectClass(const void* obj, char* out, size_t out_size) {
    Locator col;
    if (!out || !out_size || !LocatorOf(obj, col)) return false;
    const std::string pretty = Readable(TypeName(col.type_rva));
    strncpy_s(out, out_size, pretty.c_str(), _TRUNCATE);
    return true;
}

bool ObjectIsA(const void* obj, const char* class_name) {
    Locator col;
    if (!class_name || !LocatorOf(obj, col)) return false;
    if (class_name[0] == '.' && std::strlen(class_name) <= 4) return false;
    const std::string tail =
        class_name[0] == '.' ? std::string(class_name + 4) : MangleTail(class_name);
    const auto* chd = reinterpret_cast<const uint32_t*>(g_base + col.hierarchy_rva);
    const uint32_t count = chd[2];
    const auto* array = reinterpret_cast<const uint32_t*>(g_base + chd[3]);
    for (uint32_t i = 0; i < count && i < 256; ++i) {
        const auto* base_desc = reinterpret_cast<const uint32_t*>(g_base + array[i]);
        const char* name = TypeName(base_desc[0]);
        if (std::strlen(name) > 4 && tail == name + 4) return true;
    }
    return false;
}

}  // namespace wml
