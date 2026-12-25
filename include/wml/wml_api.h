/* WARNO Mod Loader (WML) - public C ABI for mods.
 *
 * A mod is a 64-bit DLL placed in <game>\wml\mods\ that exports:
 *
 *     WML_EXPORT int WmlModInit(const WmlApi* api);   // return 1 on success
 *
 * WmlModInit runs once, before the game's own startup code. All hooks MUST be
 * installed from inside WmlModInit: no other game thread exists yet, which is
 * what makes patching safe. Later hook calls are refused.
 */
#ifndef WML_API_H
#define WML_API_H

#include <stddef.h>
#include <stdint.h>

#define WML_API_VERSION 10u

#ifdef __cplusplus
#define WML_EXPORT extern "C" __declspec(dllexport)
extern "C" {
#else
#define WML_EXPORT __declspec(dllexport)
#endif

enum WmlLogLevel { WML_DEBUG = 0, WML_INFO = 1, WML_WARN = 2, WML_ERROR = 3 };

/* Registers at the entry of an observed function (x64 Windows convention):
 * integer/pointer arguments 1-4 are rcx, rdx, r8, r9 (rcx is `this` for a
 * method); floating point arguments 1-4 are in xmm[0..3] by position; argument
 * N >= 5 is stack[N]. Changes are passed on to the original function.
 * Set skip = 1 to return to the caller without running it; the return value is
 * then rax (integers, pointers, bool) or xmm[0] (float). */
typedef struct WmlContext {
    uint64_t rcx, rdx, r8, r9, rax, r10;
    uint64_t* stack;
    void* hook;          /* same value as the callback's `user` */
    float xmm[6][4];
    uint64_t skip;
} WmlContext;

typedef void (*WmlObserveFn)(WmlContext* context, void* user);

/* What observe_matching passes as `user`: which method this call is. */
typedef struct WmlMethod {
    const char* class_name;
    uint32_t this_offset;
    uint32_t slot;
    uint32_t rva;
    void* user;          /* the value you gave observe_matching */
} WmlMethod;

/* ---- shared decisions (api_version >= 5) ----------------------------------
 * The loader owns these hooks and calls the game itself, so mods cannot starve
 * or silently override one another. Prefer them over raw hooks.
 * Each decision allows exactly one way of taking part. */
enum WmlDecision {
    WML_MISSION_COUNT = 0, /* adjust: missions wanted of one type            */
    WML_DAMAGE,            /* adjust: incoming damage of a hit               */
    WML_DANGER,            /* adjust: AI danger of a map cell (hot, threads) */
    WML_PATH_COST,         /* adjust: AI route cost of a cell (hot, threads) */
    WML_LAUNCH,            /* veto: hold an operation back                   */
    WML_PREPARE,           /* veto: delay a mission's planning               */
    WML_MISSION_TYPE,      /* veto: do not create this mission type          */
    WML_PHASE_CHANGE,      /* veto: block a strategy transition              */
    WML_UNIT_EFFECT,       /* veto: block a bonus or penalty                 */
    WML_CORRIDOR,          /* replace: which lane to work (one mod only)     */
    WML_DECISION_COUNT
};

typedef struct WmlDecisionInfo {
    uint32_t player;           /* AI player index, 0xFFFF if not applicable   */
    void* subject;             /* mission, descriptor, effect ... (see docs)  */
    void* context;             /* brain, engine, unit id ... (see docs)       */
    uint64_t extra;            /* LAUNCH/PREPARE: 1 until it first launches;
                                  DANGER/PATH_COST: the map cell             */
    const char* subject_class; /* class of subject, NULL for the hot ones     */
} WmlDecisionInfo;

/* Return the new value. The loader keeps it within safe limits. */
typedef float (*WmlAdjustFn)(const WmlDecisionInfo* info, float value, void* user);
/* Return non-zero to hold or block. */
typedef int (*WmlVetoFn)(const WmlDecisionInfo* info, void* user);
/* Return the choice to use; `current` is the game's own. */
typedef uint32_t (*WmlReplaceFn)(const WmlDecisionInfo* info, uint32_t current, void* user);

/* ---- watching a named hook (any number of mods, cannot change anything) --- */
enum WmlWhen { WML_BEFORE = 0, WML_AFTER = 1 };
typedef struct WmlEvent {
    const char* hook;          /* e.g. "Engine_Think"                         */
    const char* class_name;    /* virtual hooks: the object's class, else NULL */
    uint64_t args[10];         /* raw argument values (floats: their bits)    */
    int arg_count;
    uint64_t result;           /* WML_AFTER only                              */
    int when;
} WmlEvent;
typedef void (*WmlEventFn)(const WmlEvent* event, void* user);

/* ---- custom missions (api_version >= 7) -----------------------------------
 * A mod takes over a mission of a game type once it has gathered its units. From
 * then on the game's own orders to those units are dropped and `update` runs the
 * mission, on the AI thread. */
typedef struct WmlMissionType {
    const char* host;                              /* part of the class name, e.g. "ObjectiveAttack" */
    int (*claim)(void* mission, void* user);       /* take this one over? NULL = always */
    void (*start)(void* mission, void* user);      /* may be NULL */
    int (*update)(void* mission, void* user);      /* return 0 to end the mission */
    void* user;
} WmlMissionType;

/* A unit as the computer's side of the game knows it (api_version >= 8). */
typedef struct WmlUnit {
    uint32_t id;
    uint16_t owner;          /* player number */
    uint16_t relation;       /* to the player asked about: see WML_ENEMY */
    int seen;                /* non-zero if that player can see it now */
    float x, y, z;           /* map position */
    float health;            /* 1 untouched .. 0, or -1 if unknown */
} WmlUnit;
#define WML_ENEMY 2

/* What a unit is (api_version >= 9). */
enum WmlKindFlags {
    WML_PLANE = 1, WML_HELICOPTER = 2, WML_INFANTRY = 4, WML_SUPPLY = 8, WML_COMMAND = 16,
    WML_TRANSPORT = 32
};
typedef struct WmlKind {
    uint32_t flags;          /* WmlKindFlags */
    int32_t armour;          /* the armour level the computer rates it at */
    int32_t category;        /* 1 ground, 2 helicopter, 3 aircraft, 0 other */
    float range[4];          /* longest weapon range against each target category */
} WmlKind;

typedef struct WmlApi {
    uint32_t struct_size;   /* sizeof(WmlApi) of the running loader */
    uint32_t api_version;   /* WML_API_VERSION of the running loader */

    /* ---- logging (thread safe, written to <game>\wml\wml.log) ---- */
    void (*log)(int level, const char* fmt, ...);

    /* ---- game image ---- */
    uintptr_t (*game_base)(void);
    uint32_t (*game_build)(void);            /* PE timestamp of WARNO.exe */
    void* (*rva_to_ptr)(uint32_t rva);       /* NULL if outside the image */

    /* ---- runtime type information ----
     * class_name accepts "Eugen::IA::IAStrat::TStrategeIA" or a raw MSVC name
     * such as ".?AVTStrategeIA@IAStrat@IA@Eugen@@". */

    /* Vtable for `class_name`, sub-object at byte offset `this_offset`. */
    void** (*find_vtable)(const char* class_name, uint32_t this_offset);
    /* Number of virtual functions in that vtable (0 if not found). */
    uint32_t (*vtable_size)(const char* class_name, uint32_t this_offset);
    /* Writes the object's class name into out. Returns 0 if obj is not a game
     * object with type information. Safe to call on a bad pointer. */
    int (*object_class)(const void* obj, char* out, size_t out_size);
    /* 1 if obj is `class_name` or derives from it. */
    int (*object_is_a)(const void* obj, const char* class_name);

    /* ---- hooking (only valid inside WmlModInit) ----
     * Both calls return 1 on success and write the function your detour must
     * call to continue the chain into *original (written before the hook goes
     * live). Several mods may hook one target; the last installed runs first. */

    /* Replace one vtable slot. Affects only objects of exactly this class. */
    int (*hook_vslot)(const char* class_name, uint32_t this_offset, uint32_t slot,
                      void* detour, void** original);
    /* Detour a function body. Affects every caller. Use for non-virtuals. */
    int (*hook_function)(uint32_t rva, void* detour, void** original);

    /* ---- helpers ---- */
    /* Copy memory without crashing. Returns 0 if any byte was unreadable. */
    int (*safe_read)(const void* src, void* dst, size_t size);
    /* Value from <game>\wml\wml.ini, section = your mod's name. */
    int (*config_int)(const char* section, const char* key, int fallback);
    void (*config_string)(const char* section, const char* key, const char* fallback,
                          char* out, uint32_t out_size);

    /* ---- api_version >= 2: signature-free hooks, valid inside WmlModInit ----
     * Run `fn` on entry to any function or virtual method. No signature to get
     * wrong: all argument registers are preserved. The callback may run on any
     * thread. */
    int (*observe_function)(uint32_t rva, WmlObserveFn fn, void* user);
    int (*observe_vslot)(const char* class_name, uint32_t this_offset, uint32_t slot,
                         WmlObserveFn fn, void* user);

    /* ---- api_version >= 3 ----
     * Observe one slot (or every slot, slot = -1) of every class whose name
     * matches `class_pattern` ('*' is a wildcard, e.g. "Eugen::UI::*Camera*").
     * fn receives a const WmlMethod* as `user`. Returns the number installed.
     * Broad patterns can install thousands of hooks and slow the game.
     * Ownership, account, online and networking classes are always skipped. */
    int (*observe_matching)(const char* class_pattern, int slot, WmlObserveFn fn, void* user);

    /* ---- api_version >= 4 ----
     * Locate a function without a fixed address. Returns its RVA or 0.
     *   "vt:Eugen::IA::IAStrat::TStrategeIA_Common|0|9"   a class's vtable entry
     *   "sig:55 56 57 48 83 EC ?? ..."                    a unique byte pattern */
    uint32_t (*find_function)(const char* locator);

    /* ---- api_version >= 5: registration, only inside WmlModInit ----
     * Return 0 if refused (wrong kind for the decision, already replaced, or
     * no such hook). */
    int (*adjust)(int decision, WmlAdjustFn fn, void* user);
    int (*veto)(int decision, WmlVetoFn fn, void* user);
    int (*replace)(int decision, WmlReplaceFn fn, void* user);
    int (*watch)(const char* hook_name, int when, WmlEventFn fn, void* user);

    /* ---- safe actions: call from any hook or callback ----
     * Queued, then run after the AI finishes its update, when it is no longer
     * walking its own lists. */
    void (*defer)(void (*fn)(void* user), void* user);
    void (*cancel_mission)(void* mission, const char* reason);

    /* ---- api_version >= 6 ----
     * Health of a unit the computer knows about, by the 32-bit id missions and
     * Brain_OnUnitsRemoved use. Writes damage taken and the most it can take.
     * Returns 0 if there is no such unit or this game version cannot be read. */
    int (*unit_health)(uint32_t unit_id, float* damage, float* max_damage);
    /* Have a computer player start a mission of a descriptor taken from its own
     * strategy (a mission's Descriptor(), or one a generator hook passed you).
     * Queued like cancel_mission, and limited to 50 per match. */
    void (*create_mission)(void* brain, void* descriptor);

    /* ---- api_version >= 7 ----
     * Register inside WmlModInit. The first type that claims a mission keeps it. */
    int (*custom_mission)(const WmlMissionType* type);
    /* Order the computer's units (ids as in missions). `order` is the game's own
     * order number (see wml::Order). Queued like cancel_mission. */
    void (*order_units)(const uint32_t* unit_ids, uint32_t count, int order,
                        float x, float y, float z);

    /* ---- api_version >= 8: where units are. AI thread only; tested game build only.
     * `viewer` is the computer player asking (its Engine().Player()). */
    int (*unit_info)(uint32_t unit_id, uint16_t viewer, WmlUnit* out);
    /* Writes every unit, up to `room`; returns how many were written. */
    uint32_t (*list_units)(uint16_t viewer, WmlUnit* out, uint32_t room);

    /* ---- api_version >= 9: AI thread only; tested game build only. */
    int (*unit_kind)(uint32_t unit_id, WmlKind* out);

    /* ---- api_version >= 10: AI thread only.
     * Drop the computer's own orders to these units while they stay in `mission`,
     * so an order you give them sticks; its other units carry on as usual. Needs a
     * custom mission type registered (one that never claims will do). Returns 0
     * otherwise. */
    int (*hold_units)(void* mission, const uint32_t* unit_ids, uint32_t count);
} WmlApi;

typedef int (*WmlModInitFn)(const WmlApi* api);

#ifdef __cplusplus
}
#endif
#endif /* WML_API_H */
