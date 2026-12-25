"""Single source of truth for the AI hook API.

Generates include/wml/wml_ai_hooks.h and docs/HOOKS.md.

Usage:  python -I gen_api.py <project root>
Class lists and function locators come from tools/locators.json.
Edit the tables below, rerun, rebuild. Never edit the generated files.
"""
import collections
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hook_guidance import LIVE, TASKS, USE  # noqa: E402

NS = "Eugen::IA::IAStrat::"
SURE, LIKELY, GUESS = "confirmed", "likely", "tentative"

# ---------------------------------------------------------------------------
# Hooks on a function body (catch every caller).
# (group, id, rva, return, [(type, name)], confidence, description)
V = "void*"
FUNCTIONS = [
    ("Tick", "Global_Update", 0xd50400, "void", [(V, "updater")], SURE,
     "Top of the strategic AI. Once per AI tick: removes and creates per-player engines, runs "
     "Engine_LateUpdate for each, then Engine_Think for each once the match allows it."),
    ("Tick", "Engine_Init", 0xd3da20, "uint64_t",
     [(V, "engine"), ("uint64_t", "player"), (V, "a3"), (V, "a4"), (V, "a5"), (V, "a6")], LIKELY,
     "A new AI player engine is set up. Good place to reset per-player mod state."),
    ("Tick", "Engine_Think", 0xd3e0f0, "void", [(V, "engine"), ("uint32_t", "tick")], SURE,
     "One AI player's decision step: strategy switch, player requests, command zones, "
     "coordinated attacks, air strikes, currency, conditions. The best general 'on update' hook."),
    ("Tick", "Engine_LateUpdate", 0xd3e680, "void", [(V, "engine")], SURE,
     "One AI player's follow-up step: world events, condition refresh, attack paths, artillery "
     "and transport managers."),
    ("Strategy", "Engine_SwitchStrategy", 0xd3e230, "void", [(V, "engine")], LIKELY,
     "Called on every think. When a strategy name is pending for this player, loads it "
     "($/GFX/Skirmish/...) and installs it; otherwise returns at once."),
    ("Strategy", "Brain_ApplySequence", 0xda9b80, "void", [(V, "brain")], LIKELY,
     "Rebuilds the brain's mission generators from the engine's current strategy sequence "
     "(the NDF TSequenceGeneratorDescriptor lists)."),
    ("Strategy", "Brain_RunGenerators", 0xda8e70, "void", [(V, "brain")], SURE,
     "Walks the one-shot and the cyclic generator lists and tops up missions."),
    ("Strategy", "Brain_ProcessGenerator", 0xda97e0, "char",
     [(V, "brain"), (V, "descriptor"), (V, "tally"), ("uint32_t", "difficulty"),
      ("char", "allies_available"), ("char", "cyclic")], SURE,
     "Handles one generator entry. Returns 0 = skipped, 1 = satisfied, 2 = still short. "
     "Return 0 without calling the original to suppress a mission type."),
    ("Strategy", "Brain_CountForGenerator", 0xda93e0, "Count*",
     [(V, "brain"), ("Count*", "out"), (V, "descriptor"), (V, "generation_setting"),
      ("int", "cycle"), (V, "tally")], SURE,
     "Computes how many missions exist (out->current) and how many are wanted (out->target). "
     "The brain then adds missions until current reaches target, so changing out->target after "
     "calling the original scales the AI's activity. Keep it bounded."),
    ("Missions", "Brain_AddMission", 0xda7880, "void*", [(V, "brain"), (V, "descriptor")], SURE,
     "Creates a mission (TMacroAction) from a descriptor and registers it. Returns the mission."),
    ("Missions", "Brain_UpdateMissions", 0xda8150, "uint64_t", [(V, "brain")], SURE,
     "Ticks every live mission and removes the finished ones."),
    ("Missions", "Brain_CreateRequestedMissions", 0xc62cc0, "void", [(V, "brain")], SURE,
     "Turns new player requests to AI allies into missions."),
    ("Missions", "Brain_CancelDroppedRequests", 0xc62e40, "void", [(V, "brain")], SURE,
     "Cancels missions whose player request no longer exists."),
    ("Missions", "Mission_Tick", 0xd5c740, "bool", [(V, "mission")], SURE,
     "Per-tick update of one mission. Returns false when the mission should be destroyed."),
    ("Missions", "Mission_RunStateMachine", 0xd5c880, "bool", [(V, "mission")], SURE,
     "Advances the mission through MissionState. Compare Mission::State() before and after to "
     "observe every transition."),
    ("Missions", "Mission_Restart", 0xd5c840, "void", [(V, "mission")], SURE,
     "Sends a mission back to MissionState::Prepare."),
    ("Missions", "Mission_ReleaseUnits", 0xd5cad0, "void",
     [(V, "mission"), ("IdList*", "units"), ("char", "notify")], LIKELY,
     "Releases units from a mission back to the free pool."),
    ("Managers", "CommandZones_Refresh", 0xc1ba30, "void", [(V, "manager")], LIKELY,
     "Rebuilds the command-zone lists when flagged dirty."),
    ("Managers", "CommandZones_Assign", 0xc1bf50, "void", [(V, "manager")], LIKELY,
     "Prioritises command zones and hands them to capture-command-zone missions."),
    ("Managers", "AirStrikes_Update", 0xce4b40, "void", [(V, "manager")], LIKELY,
     "Air strike manager step."),
    ("Managers", "ArtilleryStrikes_Update", 0xce9ba0, "void", [(V, "manager")], LIKELY,
     "Artillery strike manager step: processes pending fire requests."),
    ("Managers", "Conditions_Update", 0xcf3180, "void", [(V, "manager")], LIKELY,
     "Evaluates registered conditions and fires their actions (drives unit behaviour trees)."),
    ("Managers", "Conditions_Refresh", 0xcf3530, "void", [(V, "manager")], SURE,
     "Calls the refresh method of every registered condition."),
    ("Managers", "AttackPaths_Update", 0xdab4b0, "void", [(V, "manager")], LIKELY,
     "Tactical attack path manager step."),
    ("Managers", "Transports_Update", 0xdb2630, "void", [(V, "manager")], SURE,
     "Updates every in-progress transport job."),
    ("Corridors", "Corridor_Choose", 0xc4e540, "uint32_t", [(V, "descriptor"), (V, "engine")], SURE,
     "Picks the corridor (lane) for a corridor attack or defense mission. Returns the corridor id, "
     "0xFFFFFFFF for none. Overriding the result redirects the AI's effort."),
    ("Corridors", "CorridorAttack_PickCorridor", 0xc48650, "int", [(V, "mission")], LIKELY,
     "A corridor attack choosing or refreshing its corridor (honours forced placement settings, "
     "otherwise calls Corridor_Choose)."),
    ("Corridors", "Corridors_Update", 0xcf6120, "void",
     [(V, "manager"), ("uint32_t", "tick"), (V, "objectives")], LIKELY,
     "Corridor manager evaluation, once per AI tick when the match allows it."),
    ("Map", "FrontLine_Update", 0xcfd620, "void", [(V, "frontline")], LIKELY,
     "Recomputes one alliance's front line / zone ownership."),
    ("Map", "ThreatMap_Update", 0xd00f50, "void", [(V, "map")], SURE,
     "Clears and rebuilds a gun-threat map. Read or edit the grid (ThreatMap accessor) after "
     "calling the original."),
    ("Map", "Danger_AtCell", 0xdba210, "float",
     [(V, "source"), ("uint32_t", "cell"), (V, "query"), ("uint32_t", "type")], LIKELY,
     "Danger of one map cell, as used by path costs. Very frequent, possibly multi-threaded."),
    ("Map", "Occupancy_Update", 0xd46720, "void",
     [(V, "occupancy"), ("IdList*", "first"), ("IdList*", "second")], LIKELY,
     "Updates which units occupy which positions."),
    ("Paths", "Path_Find", 0xd90a00, "bool",
     [(V, "finder"), ("int32_t*", "request"), (V, "cost"), (V, "out_path")], SURE,
     "AI path search over the square map. request[1] and request[2] are the end cells; cost is a "
     "TCostComputer (see Path_CellCost). Returns false if there is no path."),
    ("Units", "UnitAction_Update", 0xcbd160, "uint64_t", [(V, "action")], SURE,
     "Shared update of every unit-level behaviour-tree action (TActionIA_*). Very frequent."),
]

# ---------------------------------------------------------------------------
# Hooks on a vtable slot (per class).
MISSIONS = ["TMacroAction_%s_Specific" % n for n in (
    "AirReco", "Artillery", "CaptureCommandZone", "CorridorAttack", "CorridorDefense",
    "Defense", "ObjectiveAttack", "Supply")] + ["TMacroAction_AirStrike_Common",
                                                "TMacroAction_ProduceBuilding"]
# (group, id, slot, return, [(type,name)] after self, classes ("auto" = discover), confidence, text)
VIRTUALS = [
    ("Brain", "Brain_Start", 3, "void", [], ["TStrategeIA"], LIKELY,
     "One-time start-up work, guarded by an 'already started' flag."),
    ("Brain", "Brain_HandleRequests", 4, "void", [], ["TStrategeIA"], SURE,
     "Processes player requests to this AI (cancel dropped, create new)."),
    ("Brain", "Brain_OnUnitsRemoved", 5, "void", [("IdList*", "units")], ["TStrategeIA"], LIKELY,
     "Units left the AI's control; the brain forgets them."),
    ("Brain", "Brain_CountCustom", 7, "uint64_t",
     [(V, "descriptor"), (V, "generation_setting"), ("int", "cycle"), ("Count*", "out")],
     ["TStrategeIA"], SURE,
     "Fills out for generator types Brain_CountForGenerator does not handle itself (such as the "
     "division-ratio type)."),
    ("Brain", "Engine_CreateBrain", 7, "uint64_t", [], ["TIAStratEngine_Specific"], SURE,
     "Allocates the TStrategeIA for an engine."),
    ("Mission", "Mission_Initialize", 4, "uint64_t", [], "missions", SURE,
     "First state: set up targets and settings."),
    ("Mission", "Mission_Cancel", 6, "void", [("const void*", "reason")], "missions", SURE,
     "Cancels the mission. reason is an engine string; use CancelMission() to call it."),
    ("Mission", "Mission_GetLocation", 7, "float*",
     [("float*", "out_xy"), ("uint64_t", "a3"), ("uint64_t", "a4")], "missions", LIKELY,
     "World position the mission is about. Always pass a3 and a4 through unchanged."),
    ("Mission", "Mission_GetProductionRequest", 8, "void*", [(V, "production_setting")],
     "missions", LIKELY, "Which units the mission wants to buy."),
    ("Mission", "Mission_Prepare", 11, "bool", [], "missions", SURE,
     "State Prepare: choose a target or corridor. True moves on."),
    ("Mission", "Mission_BeginProduction", 12, "bool", [], "missions", SURE,
     "State RequestUnits: place the production order. False retries next tick."),
    ("Mission", "Mission_UpdateProduction", 13, "bool", [], "missions", LIKELY,
     "State Producing: wait for reinforcements."),
    ("Mission", "Mission_Launch", 14, "bool", [], "missions", SURE,
     "State ReadyToLaunch: start the operation. Return false (without calling the original) to "
     "hold the mission; it is asked again next tick. Running missions come back through here "
     "often, so distinguish a first launch from a relaunch."),
    ("Mission", "Mission_UpdateRunning", 15, "bool", [], "missions", SURE,
     "State Running: monitor and re-order units."),
    ("Mission", "Mission_OnFinished", 16, "void", [], "missions", SURE,
     "State Finishing: last call before units are released."),
    ("Mission", "Mission_Reset", 20, "void", [], "missions", LIKELY,
     "Clears run-time state before a restart."),
    ("Conditions", "Condition_Evaluate", 5, "bool", [], "auto:TCondition", LIKELY,
     "Behaviour-tree transition test (TCondition_*). Extremely frequent."),
    ("Conditions", "SequenceCondition_Evaluate", 9, "bool", [(V, "context")],
     "auto:TSequenceConditionDescriptor",
     SURE, "Strategy phase transition test (TSequenceCondition_* from NDF). Override the result "
     "to force or block a strategy transition."),
    ("Production", "Chooser_Commit", 5, "uint64_t", [(V, "a2"), (V, "choices")],
     ["TProductionChooser_Specific"], LIKELY, "Records the chosen production."),
    ("Production", "Chooser_RefreshCatalog", 6, "uint64_t", [], ["TProductionChooser_Specific"],
     LIKELY, "Rebuilds the list of buyable units when availability changed."),
    ("Production", "Chooser_Choose", 7, "uint64_t",
     [("int", "kind"), ("uint64_t", "context"), (V, "a4"), (V, "criteria_a"), (V, "criteria_b"),
      ("ChoiceList*", "out_choices"), ("int*", "out_value")],
     ["TProductionChooser_Specific"], LIKELY,
     "The unit purchase decision. After calling the original, out_choices holds the picked units "
     "(ProductionChoice). Reading is safe; editing the list is untested."),
    ("Production", "ProductionHandler_CreateChooser", 5, "void*",
     [(V, "out"), (V, "a3"), ("uint64_t", "player")], ["TProductionHandler_Specific"], SURE,
     "Creates the TProductionChooser for a player."),
    ("Units", "UnitAction_Restart", 8, "uint64_t", [], "auto:TActionIA", LIKELY,
     "A unit action is interrupted by a condition and will start again."),
    ("Units", "UnitAction_Tick", 10, "uint64_t", [], "auto:TActionIA", SURE,
     "Called on every update while the action is running."),
    ("Units", "UnitAction_Start", 11, "uint64_t", [], "auto:TActionIA", SURE,
     "Called once when the action starts; this is where orders are issued."),
    ("Paths", "Path_CellCost", 1, "float", [("uint32_t", "cell")],
     ["TCostComputerWithForestCover", "TCostComputerWithNearForestCover",
      "TCostComputerWithGroundModification", "TCostComputerWithGroundModificationAndDanger",
      "TCostComputerWithGroundModificationAndDangerStayInControlledZone"], SURE,
     "Extra cost of entering a map cell for one routing style. Return a larger value to make the "
     "AI avoid a cell. Extremely frequent, possibly multi-threaded."),
    ("Units", "UnitStateMachine_Build", 4, "uint64_t", [],
     ["TUnitStateMachine_Specific", "TUnitStateMachine_Airplane"], LIKELY,
     "Builds the behaviour tree for a unit."),
]

# ---- gameplay outside the AI -------------------------------------------------
FUNCTIONS += [
    ("Combat", "Damage_ProcessQueue", 0x73c090, "void", [], SURE,
     "Applies the damage events queued this tick. Run code before or after all damage lands."),
    ("Combat", "Damage_QueueHit", 0x732610, "void",
     [(V, "a1"), ("char", "a2"), ("float", "amount"), ("uint32_t", "a4"), (V, "a5"), (V, "a6"),
      ("float*", "a7")], LIKELY,
     "Turns a hit into queued damage events. amount is the incoming value; scale it to change "
     "damage from this path."),
    ("Combat", "Weapon_FireShot", 0x9d3f90, "void", [(V, "system"), ("uint32_t", "index")], LIKELY,
     "The list of waiting shot events (TShootMessage, system) is made larger to hold index of "
     "them. Follows firing, but not every shot comes through here."),
    ("Combat", "Missile_Launch", 0x9d1730, "void",
     [(V, "a1"), (V, "a2"), (V, "a3"), (V, "a4"), (V, "a5"), (V, "a6"), (V, "a7"), (V, "a8"),
      (V, "a9")], LIKELY, "Creates a missile or projectile."),
    ("Combat", "Weapons_SetEnabled", 0x17cefd0, "void", [(V, "unit_weapons"), ("int", "enabled")],
     SURE, "Switches every weapon of a unit on (1) or off (0)."),
    ("Combat", "Unit_Heal", 0x7350a0, "void",
     [(V, "damage_module"), ("uint32_t", "value_bits"), ("uint64_t", "kind")], LIKELY,
     "Restores health, as the heal-over-time effect does. value_bits holds a float."),
    ("Spotting", "Scanner_Update", 0x8d1ca0, "void", [(V, "scanner")], SURE,
     "The detection pass."),
    ("Spotting", "Visibility_Update", 0x9bc460, "void",
     [("uint32_t*", "state"), ("uint64_t", "a2")], SURE,
     "The visibility pass. Pass a2 through unchanged."),
    ("Spotting", "Vision_AddModifier", 0x5df3b0, "void",
     [(V, "scanner_settings"), ("Modifier*", "modifier")], SURE,
     "Adds a vision bonus or penalty to a unit."),
    ("Spotting", "Vision_RemoveModifier", 0x5df400, "void",
     [(V, "scanner_settings"), ("Modifier*", "modifier")], SURE,
     "Removes a vision modifier."),
    ("Economy", "Income_AddModifier", 0x79a170, "void",
     [(V, "module"), ("uint64_t", "kind"), (V, "id"), ("Modifier*", "modifier")], LIKELY,
     "Changes a team's income, as the 'give income' mission action does."),
    ("Economy", "Income_RemoveModifier", 0x79a1e0, "void",
     [(V, "module"), ("uint64_t", "kind"), (V, "id"), ("Modifier*", "modifier")], LIKELY,
     "Undoes Income_AddModifier."),
    ("Orders", "Order_Queue", 0x86d190, "void*", [(V, "queue"), (V, "message")], SURE,
     "An order (TExecuteOrderStandardMessage) is queued for execution."),
    ("World", "Transport_ProcessLoads", 0x979970, "void", [], LIKELY,
     "Processes queued requests to load units into transports."),
    ("World", "District_UnitEntered", 0x74d560, "void", [(V, "district"), (V, "unit")], LIKELY,
     "A unit entered a district (town block)."),
    ("World", "District_UnitLeft", 0x74d600, "void", [(V, "district"), (V, "unit"), ("char", "a3")],
     LIKELY, "A unit left a district."),
]

VIRTUALS += [
    ("World", "Sim_Tick", 8, "void", [], ["TWorldUpdaterGameSpecific_TacticalGameplay"], SURE,
     "One step of the tactical battle simulation. The general 'every tick' hook, for any match."),
    ("Economy", "Production_Start", 5, "uint64_t", [],
     ["TProductionUniteBase"], LIKELY, "A queued unit purchase starts."),
    ("Economy", "Production_Complete", 6, "uint64_t", [],
     ["TProductionUniteBase", "TProductionUniteOutworld"], LIKELY,
     "A purchased unit is ready: this announces the produced unit."),
    ("Effects", "UnitEffect_Apply", 9, "uint64_t", [(V, "unit"), ("uint64_t", "a3")], "effects", SURE,
     "A bonus or penalty (speed, vision, damage taken, concealment...) is applied to a unit. "
     "Skip the original to block it. Pass a3 through unchanged."),
    ("Effects", "UnitEffect_Remove", 10, "uint64_t", [(V, "unit")], "effects", SURE,
     "The effect is taken off again. If you block Apply, block this too."),
    ("World", "Entities_Appeared", 4, "void", [], "entities", LIKELY,
     "New entities (units and other things the game shows) are handed to the display. Read them "
     "with wml::appeared. Runs on the display side: watch only, and call nothing in the AI."),
    ("World", "Entities_Gone", 4, "void", [], "entities", LIKELY,
     "Entities are removed from the display: destroyed units among them. Read them with "
     "wml::gone. Runs on the display side: watch only, and call nothing in the AI."),
]

# Field offsets used by the accessor classes: (class, getter, offset, type, confidence, text)
FIELDS = [
    ("Engine", "Player", 0x10, "uint16_t", SURE, "player index"),
    ("Engine", "Brain", 0x18, V, SURE, "TStrategeIA*"),
    ("Engine", "Transports", 0x40, V, SURE, "TTransportManager*"),
    ("Engine", "ScriptedObjectives", 0x48, V, SURE, "TScriptedObjectivesManager*"),
    ("Engine", "Currency", 0x50, V, LIKELY, "TCurrencyManager*"),
    ("Engine", "ArtilleryStrikes", 0x58, V, SURE, "TArtilleryStrikeManager*"),
    ("Engine", "AirStrikes", 0x60, V, SURE, "TAirStrikeManager*"),
    ("Engine", "AttackPaths", 0x68, V, SURE, "TTacticalAttackPathManager*"),
    ("Engine", "CoordinatedAttacks", 0x70, V, SURE, "TCoordinatedAttackManager*"),
    ("Engine", "CommandZones", 0x78, V, SURE, "TCaptureCommandZoneManager*"),
    ("Engine", "Conditions", 0x80, V, SURE, "TConditionManager*"),
    ("Engine", "UnitStateMachines", 0x88, V, LIKELY, "TUnitStateMachineList*"),
    ("Engine", "Sequence", 0x98, V, LIKELY, "current strategy sequence"),
    ("Brain", "Engine", 0x08, V, SURE, "owning engine"),
    ("Brain", "MissionArray", 0x78, "void**", SURE, "array of mission pointers"),
    ("Brain", "MissionCount", 0x80, "uint32_t", SURE, "length of that array"),
    ("Brain", "Cycle", 0xd0, "int", LIKELY, "cyclic generator round"),
    ("Mission", "Engine", 0x18, V, SURE, "owning engine"),
    ("Mission", "Id", 0x20, "uint32_t", LIKELY, "mission id"),
    ("Mission", "Descriptor", 0x28, V, SURE, "TMacroActionDescriptor_*"),
    ("Mission", "UnitIds", 0x70, "uint32_t*", LIKELY, "ids of assigned units"),
    ("Mission", "UnitCount", 0x78, "uint32_t", SURE, "number of assigned units"),
    ("Mission", "State", 0x8c, "int", SURE, "MissionState"),
    ("ThreatMap", "Grid", 0x10, "uint8_t*", SURE, "bit-packed threat grid"),
    ("ThreatMap", "GridBytes", 0x18, "uint32_t", SURE, "size of the grid in bytes"),
    ("UnitAction", "Status", 0x3c, "int", LIKELY, "2 running, 4 finished"),
]


# ---------------------------------------------------------------------------
def params(plist, with_self=None):
    items = ([("void*", with_self)] if with_self else []) + plist
    return ", ".join("%s %s" % p for p in items)


def header(data, virtuals):
    out = ["// GENERATED by tools/gen_api.py - do not edit.",
           "// Included by <wml/wml_ai.h>. Descriptions are in docs/HOOKS.md.",
           "#pragma once", "",
           "namespace wml { namespace ai {", "",
           "constexpr uint32_t kGameBuild = %uu;  // build tested" % data["build"], "",
           "namespace hooks {", ""]
    for _, ident, rva, ret, plist, conf, _text in FUNCTIONS:
        out += ["struct %s {  // %s" % (ident, conf),
                "    using Fn = %s (*)(%s);" % (ret, params(plist)),
                '    static constexpr const char* locator = "%s";' % data["functions"][ident],
                '    static constexpr const char* name = "%s";' % ident,
                "};"]
    out.append("")
    for _, ident, slot, ret, plist, classes, conf, _text in virtuals:
        out += ["struct %s {  // %s" % (ident, conf),
                "    using Fn = %s (*)(%s);" % (ret, params(plist, "self")),
                "    static constexpr uint32_t slot = %u;" % slot,
                '    static constexpr const char* name = "%s";' % ident,
                "    static constexpr int class_count = %d;" % len(classes),
                "    static const char* class_at(int i) {",
                "        static const char* const names[] = {"]
        out += ['            "%s",' % c for c, _ in classes]
        out += ["        };", "        return names[i];", "    }",
                "    static uint32_t size_at(int i) {",
                "        static const uint32_t sizes[] = {%s};" % ", ".join(str(n) for _, n in classes),
                "        return sizes[i];", "    }", "};"]
    out += ["", "namespace helpers {  // used by CancelMission"]
    out += ['constexpr const char* %s = "%s";' % kv for kv in sorted(data["helpers"].items())]
    out += ["}", "", "}  // namespace hooks", ""]
    # every hook by name, for the loader's watch dispatchers
    for macro, names in (("WML_FUNCTION_HOOKS", [f[1] for f in FUNCTIONS]),
                         ("WML_VIRTUAL_HOOKS", [v[1] for v in virtuals])):
        out += ["#define %s(X) \\" % macro]
        out += ["    X(%s) \\" % n for n in names]
        out += ["    /* end */", ""]

    by_class = collections.OrderedDict()
    for cls, getter, off, typ, conf, text in FIELDS:
        by_class.setdefault(cls, []).append((getter, off, typ, conf, text))
    for cls, fields in by_class.items():
        out += ["// Read/write view over a game %s object." % cls.lower(),
                "struct %s {" % cls, "    uint8_t* p;",
                "    explicit %s(void* object) : p(static_cast<uint8_t*>(object)) {}" % cls]
        for getter, off, typ, conf, text in fields:
            out.append("    %s& %s() const { return *reinterpret_cast<%s*>(p + 0x%x); }  // %s (%s)"
                       % (typ, getter, typ, off, text, conf))
        out += ["};", ""]
    out += ["}}  // namespace wml::ai", ""]
    return "\n".join(out)


def hooks_doc(data, virtuals):
    out = ["# Named hook reference", "",
           "*Generated by `tools/gen_api.py`. Tested on WARNO build `%u`.*" % data["build"], "",
           "How sure the description is: **confirmed** = well established; **likely** = probably "
           "right, not proven; **tentative** = unproven. Check a hook with the tracer before relying "
           "on it. The method names are this project's own.", "",
           "**Live check:** %d of these %d hooks ran in a solo skirmish on build 1794999472. On the "
           "build above they were found and checked in the program file, not yet in a match. Not seen yet: "
           "%s." % (len(LIVE), len(FUNCTIONS) + len(virtuals), ", ".join(
               "`%s`" % h for h in sorted(
                   {f[1] for f in FUNCTIONS} | {v[1] for v in virtuals}) if h not in LIVE)), "",
           "## Function hooks", "",
           "Install with `wml::ai::Hook<wml::ai::hooks::NAME>(api, detour, &original)`. They fire "
           "for every caller.", ""]
    group = None
    for g, ident, rva, ret, plist, conf, text in FUNCTIONS:
        if g != group:
            out += ["### " + g, ""]
            group = g
        out += ["#### `%s`" % ident, "",
                "`%s (*)(%s)` · found by %s · %s" % (
                    ret, params(plist), "class slot" if data["functions"][ident].startswith("vt:")
                    else "byte pattern", conf), "",
                text, ""]
    out += ["## Virtual method hooks", "",
            "Install with `wml::ai::HookVirtual<...>(api, \"ClassName\", detour, &original)` for "
            "one class, or `wml::ai::HookFamily<...,Handler>(api)` for every listed class.", ""]
    group = None
    for g, ident, slot, ret, plist, classes, conf, text in virtuals:
        if g != group:
            out += ["### " + g, ""]
            group = g
        out += ["#### `%s`" % ident, "",
                "`%s (*)(%s)` · slot %u · %s" % (ret, params(plist, "self"), slot, conf), "",
                text, "",
                "<details><summary>%d class(es)</summary>" % len(classes), "",
                ", ".join("`%s`" % c.split("::")[-1] for c, _ in classes), "", "</details>", ""]
    out += ["## Object layouts", "", "| Object | Accessor | Offset | Type | Meaning | Confidence |",
            "|---|---|---|---|---|---|"]
    out += ["| %s | `%s()` | 0x%x | `%s` | %s | %s |" % (c, g, o, t, d, conf)
            for c, g, o, t, conf, d in FIELDS]
    return "\n".join(out) + "\n"


def which_doc(virtuals):
    hooks = [(g, ident, "function") for g, ident, *_ in FUNCTIONS]
    hooks += [(g, ident, "virtual") for g, ident, *_ in virtuals]
    kinds = {ident: kind for _, ident, kind in hooks}
    missing = [i for i in kinds if i not in USE]
    extra = [i for i in USE if i not in kinds]
    assert not missing and not extra, "guidance mismatch: %s / %s" % (missing, extra)

    out = ["# Which hook should I use?", "",
           "*Generated by `tools/gen_api.py` from `tools/hook_guidance.py`.*", "",
           "## Start here: the shared way", "",
           "These cannot collide with other mods ([how](COMPATIBILITY.md)). Reach for the hooks "
           "further down only to watch, or when nothing here fits.", "",
           "| I want to | Call |", "|---|---|",
           "| Make the AI run more or fewer missions | `wml::adjust_mission_count` |",
           "| Forbid a mission type | `wml::block_mission_type` |",
           "| Make attacks wait | `wml::hold_launch` |",
           "| Delay planning | `wml::hold_prepare` |",
           "| Block a strategy phase change | `wml::block_phase_change` |",
           "| Send effort down a different lane | `wml::choose_corridor` |",
           "| Change routes or caution | `wml::adjust_path_cost`, `wml::adjust_danger` |",
           "| Change damage | `wml::adjust_damage` |",
           "| Block a buff or penalty | `wml::block_unit_effect` |",
           "| Abort a mission | `wml::cancel_mission` |",
        "| Run a mission your own way | `wml::custom_mission` ([guide](CUSTOM_MISSIONS.md)) |",
        "| Order the computer's units | `wml::order_units`, `wml::order_mission` |",
        "| Start another mission | `wml::create_mission` |",
        "| Read a unit's health | `wml::unit_health` |",
           "| Observe anything below | `wml::watch`, `wml::watch_after` |", "",
           "## By goal", "", "| I want to | Use |", "|---|---|"]
    out += ["| %s | %s |" % (task, ", ".join("`%s`" % h for h in names)) for task, names in TASKS]
    out += ["", "## Choosing well", "",
            "- **Change the decision, not its effects.** Counts, lanes and launch timing are safer "
            "to change than unit orders.",
            "- **Prefer the rare hook.** One that runs 2,000 times a match is easier to debug than "
            "one that runs 5,000,000 times.",
            "- **Call the original** unless the entry says skipping is safe.",
            "- **Install with** `Hook<>` for *function* hooks, `HookVirtual<>` (one class) or "
            "`HookFamily<>` (all classes) for *virtual* ones.", "",
            "## Every hook", "",
            "*Calls* is how often it ran in one short test skirmish with four AI players. *Not yet "
            "run* means it has not been seen in a match.", ""]
    group = None
    order = list(dict.fromkeys(h[0] for h in hooks))
    for g, ident, kind in sorted(hooks, key=lambda h: order.index(h[0])):
        if g != group:
            out += ["### " + g, "", "| Hook | Kind | Use it when | Watch out | Calls |",
                    "|---|---|---|---|---|"]
            group = g
        when, care = USE[ident]
        calls = "{:,}".format(LIVE[ident]) if ident in LIVE else "not yet run"
        out.append("| `%s` | %s | %s | %s | %s |" % (ident, kind, when[0].upper() + when[1:],
                                                     care, calls))
    return "\n".join(_split_groups(out)) + "\n"


def _split_groups(lines):
    """Blank line before each heading that follows a table."""
    result = []
    for line in lines:
        if line.startswith("### ") and result and result[-1].startswith("|"):
            result.append("")
        result.append(line)
    return result


def main():
    root = sys.argv[1]
    data = json.load(open(os.path.join(root, "tools", "locators.json")))
    virtuals = [(g, ident, slot, ret, plist, data["virtual"][ident], conf, text)
                for g, ident, slot, ret, plist, _, conf, text in VIRTUALS]
    for f in FUNCTIONS:
        assert f[1] in data["functions"], "no locator for " + f[1]

    def write(rel, text):
        with open(os.path.join(root, rel), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)

    write("include/wml/wml_ai_hooks.h", header(data, virtuals))
    write("docs/HOOKS.md", hooks_doc(data, virtuals))
    write("docs/WHICH_HOOK.md", which_doc(virtuals))
    print("function hooks %d, virtual hooks %d" % (len(FUNCTIONS), len(virtuals)))


if __name__ == "__main__":
    main()
