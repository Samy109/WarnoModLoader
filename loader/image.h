// Read-only view of the loaded game image: sections and class lookup.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace wml {

bool IndexImage(void* module_base);          // call once before anything below
uintptr_t ImageBase();
uint32_t ImageBuild();                       // PE TimeDateStamp
void* RvaToPtr(uint32_t rva);
size_t ClassCount();

void** FindVtable(const char* class_name, uint32_t this_offset);
uint32_t VtableSize(const char* class_name, uint32_t this_offset);
bool ObjectClass(const void* obj, char* out, size_t out_size);
bool ObjectIsA(const void* obj, const char* class_name);
bool SafeRead(const void* src, void* dst, size_t size);

// Every vtable in the image: readable class name, sub-object offset, table, size.
using VtableVisitor =
    std::function<void(const std::string&, uint32_t, void**, uint32_t)>;
void ForEachVtable(const VtableVisitor& visit);

// '*' matches any run of characters.
bool GlobMatch(const char* pattern, const char* text);

// Ownership, account, online-service and networking code is not open to hooks.
bool IsProtectedClass(const std::string& readable_or_mangled);
bool IsProtectedAddress(const void* function);

// Address of a function, found without any fixed address. Returns an RVA, or 0.
//   "vt:<class>|<sub-object offset>|<slot>"   the game's own vtable entry
//   "sig:48 89 ?? ..."                        the one function starting like this
// Results are cached, so a function can still be located after it was hooked.
uint32_t FindFunction(const char* locator);

// Bytes of the function at `p` according to the exception table (0 if unknown).
size_t FunctionBytes(const void* p);

// The game's "this session is multiplayer" byte, found through the network
// action manager class. nullptr if the code no longer looks as expected.
const uint8_t* FindMultiplayerFlag();

// Where the AI keeps each unit's damage: records[index], 32 bytes each, with the
// damage taken at +4 and the maximum at +8. Both are read from the game's own code.
struct UnitHealthSource {
    const uint8_t* const* world_owner = nullptr;   // *world_owner + 0x30 is the world
    uint32_t records_offset = 0;                   // world + this points to the records
};
bool FindUnitHealth(UnitHealthSource& out);

// "Eugen::IA::TFoo" -> "TFoo@IA@Eugen@@"  (raw ".?AV..." names pass through).
std::string MangleTail(const char* class_name);

}  // namespace wml
