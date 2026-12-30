#pragma once

// HairFit - option 'Dynamic Head Hair': a hair made for normal heads sits right on a mod race's head of another size (Frieren's),
// for NPCs and the player. Only the actor's 3D; no record, file or save is changed.
namespace HairFit
{
    // Starts the check of the player and the NPCs nearby, for the game run.
    void Start();

    // a_actor's head just got another part or was built anew: its hair is fitted before it is drawn (the check would come a frame later).
    // Any thread; it never waits: while another check runs it does nothing.
    void Now(RE::Actor* a_actor);
}
