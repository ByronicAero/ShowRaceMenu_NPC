#pragma once

// SkinHair - hair that is part of an NPC's body skin. Some followers wear their physics hair as a piece of their skin armor
// ("Ashe - SMP_Hair.esp"), not as a head part: RaceMenu does not know it, so it stays under every other hair that is picked.
// It is hidden on the actor's 3D while the NPC has another hair and shown again with its own. The game colours only the hair on the
// head: a hair colour that is not the NPC's own is put on this hair here. No record is changed.
namespace SkinHair
{
    // Main thread, the plugins' looks are on the records: a_npc's skin, if it brings hair, goes with the hair a_npc has now.
    void NoteOwner(RE::TESNPC* a_npc);

    // Main thread: a_shown (RGB as a hair mesh shows it) is a colour a_npc's hair has by itself, not a picked one.
    void NoteColour(RE::TESNPC* a_npc, std::uint32_t a_shown);

    // Main thread: the hair of a_actor's skin hidden or shown, as its hair is now, and in its hair colour.
    void Follow(RE::Actor* a_actor);

    // Starts the check of all NPCs near the player, for the game run.
    void Start();
}
