#pragma once

#include "PartColoursCore.h"

// PartColours - a beard and eyebrows in a colour of their own. Skyrim has one hair colour per character and puts it on every hair tinted
// mesh of the head. Here the beard's and the eyebrows' meshes get another tint on the actor's 3D; no record is changed. The game and
// RaceMenu put the hair colour on them again with every head build and colour change, so near actors are looked at ten times a second
// (in RaceMenu every frame).
namespace PartColours
{
    // Any thread: the own colours of a_npc's record.
    Colours Of(RE::TESNPC* a_npc);
    void    Put(RE::TESNPC* a_npc, const Colours& a_colours);
    void    Forget();  // a game is loading: the looks of that save put them on again

    // Any thread: a_part takes the facial hair's colour: a beard, or the lashes UBE and Erin have in that slot. Not ears (Cubbi).
    bool IsFacialHair(RE::BGSHeadPart* a_part);

    // Main thread: the colours onto a_actor's meshes, or the hair's again.
    void Follow(RE::Actor* a_actor);

    // Any thread: the same at once, for a head just built or given its textures (without it the colour came some frames later). Off the main
    // thread it is done there next.
    void Now(RE::Actor* a_actor);

    // Main thread: a_geo shows a colour of its own now (not the hair's).
    bool Paints(RE::BSGeometry* a_geo);

    // Starts the check of the actors near the player, for the game run.
    void Start();
}
