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

    // Any thread: the same at once, for a head just built or given its textures (without it the colour came some frames later).
    // The game builds heads on other threads too: there only the player's at once (bright copies of dark textures if made already), an NPC's next
    // on the main thread.
    void Now(RE::Actor* a_actor);

    // The colouring runs right inside a head build, on whichever thread that is: bright copies of textures may be used, not made.
    bool OnlyReadyTextures();

    // One at a time looks after the colours (PlainHair too). Never waited for: the check of the actors nearby comes again.
    std::recursive_mutex& Working();

    // Main thread: a_geo shows a colour of its own now (not the hair's).
    bool Paints(RE::BSGeometry* a_geo);

    // Starts the check of the actors near the player, for the game run.
    void Start();
}
