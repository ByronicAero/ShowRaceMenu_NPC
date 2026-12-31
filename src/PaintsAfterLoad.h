#pragma once

// PaintsAfterLoad - the body, hand and feet paints of an edited NPC when its body is loaded anew (another area, Teleport, a door). RaceMenu
// for 1.5.97 still has them, but now and then does not make their shapes for the new body: the paints were gone until RaceMenu was opened on the NPC.
namespace PaintsAfterLoad
{
    // Main thread, about ten times a second for each NPC near: looks at a new body for a moment, missing shapes are made.
    void Follow(RE::Actor* a_actor);
}
