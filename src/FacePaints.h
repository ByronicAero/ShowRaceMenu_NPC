#pragma once

// FacePaints - RaceMenu's face paint layers ("Face [Ovl0]"...) are meshes of their own next to the head. They keep a pointer to the head they
// were made for. When that head is replaced and the layers stay, the pointer leads to freed memory: sooner or later the layers get
// no valid place, the actor's bounds with them, and the game stops drawing the whole actor. The pointer is set to the head shown now.
namespace FacePaints
{
    // Main thread: a_actor's face paint layers go with the head it has now.
    void Follow(RE::Actor* a_actor, bool a_note = false);

    // Starts the check of the player and all NPCs near, for the game run.
    void Start();
}
