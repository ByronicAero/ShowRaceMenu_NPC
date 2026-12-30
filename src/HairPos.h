#pragma once

// HairPos - Hair Positioner 2.5 / 2.6 on an NPC. HairPositioner.dll only edits "the player": its player lookup is hooked in
// memory and returns the NPC. 0.5.59: with Hair Positioner's own script this plugin does the rest (store swap, re-apply);
// the patched RaceMenuHairPositioner script, if installed, still does it itself.

#include "Papyrus.h"

namespace HairPos
{
    // kDataLoaded: hooks HairPositioner.dll's player lookup (bytes checked) and listens for the script / 3D loads.
    void Install();

    // kPreLoadGame / kNewGame: back to the real player, list of edited NPCs emptied (the script re-sends it).
    void Reset();

    // co-save record of the player's real values when a
    // save happens while Hair Positioner is on an NPC (RaceSwitch's co-save calls OnSave / OnLoadRecord).
    constexpr std::uint32_t kRepairRecord = 'HPRS';

    // Main thread: a_script is Hair Positioner's own (not patched) script - RealMenu keeps its target on the player.
    bool KeepScriptOnPlayer(RE::BSScript::Object* a_script);

    // Chain steps at a session start (before RaceMenu opens on a_npc): the patched script's event, or (its own script)
    // the player's values seeded, the NPC's values into the script's store, the DLL on the NPC.
    void AddSessionStartSteps(Papyrus::Chain& a_chain, RE::Actor* a_npc);

    // Main thread, session end (menu closed): the NPC's values kept on it, the player's store back, 1.5 s later the DLL
    // back on the player with the player's values (or the patched script's event).
    void SessionEnd(RE::Actor* a_npc);

    // Main thread: the own look of a_npc is on (its head was rebuilt, its values are in RaceMenu's store): they go onto its mesh.
    void LookIsOn(RE::Actor* a_npc);

    // Main thread: HairFit moved a_geo's points by a_steps times a_share under Hair Positioner's offset.
    void HairShifted(RE::BSGeometry* a_geo, const std::vector<RE::NiPoint3>& a_steps, float a_share);

    // Main thread: Hair Positioner can have moved a_actor's hair: it has values that do, or none are known yet.
    bool CanHaveMoved(RE::Actor* a_actor);

    // Co-save (from RaceSwitch's callbacks) and after a game load (kPostLoadGame): the repair of a save made inside a swap.
    void OnSave(SKSE::SerializationInterface* a_intfc);
    void OnLoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);
    void AfterLoad();

    // Chain steps: ModEvent a_event(a_form) for the patched script (SRMNPC_HPTarget / SRMNPC_HPEnd / SRMNPC_HPApply).
    void AddFormEventSteps(Papyrus::Chain& a_chain, const char* a_event, RE::TESForm* a_form);

    // Sends ModEvent a_event(a_form) now.
    void SendFormEvent(const char* a_event, RE::TESForm* a_form);
}
