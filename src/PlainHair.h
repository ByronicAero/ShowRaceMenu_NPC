#pragma once

// PlainHair - hair and eyebrows whose mesh takes no hair colour (Frieren's): their mod made it with the plain shader, so the hair colour did nothing.
// Once a colour is picked for the NPC (eyebrows: Brow Color, else the hair's if that is such a hair too) the mesh gets the shader of a hair and that colour; with the NPC's own colour it looks as its mod
// made it. Only the actor's 3D; no record or file is changed.
namespace PlainHair
{
    // Main thread: a_geo has a material made here; PartColours leaves it alone.
    bool Paints(RE::BSGeometry* a_geo);

    // Main thread: a_geo are eyebrows with a material made here (their colour can be another one than the hair's).
    bool PaintsBrows(RE::BSGeometry* a_geo);

    // Starts the check of the NPCs near the player, for the game run.
    void Start();
}
