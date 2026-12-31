#pragma once

namespace BodyLights
{
    // Main thread, before the game builds a_npc's body anew: the lights on it are noted.
    void Before(RE::Actor* a_npc);

    // Main thread. The player's own RaceMenu opens and builds the body anew: Opens before it, Opened after it. The new body gets the lights the
    // old one had, and in the next seconds also those that are new in the scene (RaceMenu's own light in front of the face). Without that it
    // stays dark until the next rebuild, which RaceMenu's script asks for and we leave out.
    void Opens(RE::Actor* a_player);
    void Opened(RE::Actor* a_player);

    // Main thread: a_light, one of the scene's, shines on all of a_npc, wherever it was when it came on. The game connects a light only to what
    // is near it at that moment. Returns how many meshes did not have it yet.
    int Shine(RE::Actor* a_npc, const RE::NiLight* a_light);

    // Main thread, after it: the new body and gear get those lights at once and in the next frames.
    void After(RE::Actor* a_npc);
}
