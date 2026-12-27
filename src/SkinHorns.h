#pragma once

// SkinHorns - horns that are part of a body skin. Some followers (Cubbi) wear their horns as a piece of their skin armor, not
// as a head part: RaceMenu does not know them, so nothing in it could take them off. "NPC Horns" in RaceMenu's Hair tab hides
// them on the actor's 3D or shows them again. No record is changed.
namespace SkinHorns
{
    // Main or UI thread: the skin a_npc has now brings horns.
    bool Has(RE::TESNPC* a_npc);

    // Any thread: the horns of a_npc are hidden / are to be hidden.
    bool Hidden(RE::TESNPC* a_npc);
    void Hide(RE::TESNPC* a_npc, bool a_hide);
    void ShowAll();  // a game is loading: the looks of that save hide them again

    // Main thread: the horns of a_actor's skin hidden or shown, as wanted.
    void Follow(RE::Actor* a_actor);

    // Starts the check of the actors near the player, for the game run.
    void Start();
}
