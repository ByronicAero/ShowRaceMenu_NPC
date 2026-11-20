#pragma once

// HairPos - Hair Positioner 2.5 on an NPC (with the patched RaceMenuHairPositioner script). HairPositioner.dll only
// edits "the player": its player lookup is hooked in memory and returns the actor the script asks for.

#include "Papyrus.h"

namespace HairPos
{
    // kDataLoaded: hooks HairPositioner.dll's player lookup (bytes checked) and listens for the script / 3D loads.
    void Install();

    // kPreLoadGame / kNewGame: back to the real player, list of edited NPCs emptied (the script re-sends it).
    void Reset();

    // Chain steps: ModEvent a_event(a_form) for the patched script (SRMNPC_HPTarget / SRMNPC_HPEnd / SRMNPC_HPApply).
    void AddFormEventSteps(Papyrus::Chain& a_chain, const char* a_event, RE::TESForm* a_form);

    // Sends ModEvent a_event(a_form) now.
    void SendFormEvent(const char* a_event, RE::TESForm* a_form);
}
