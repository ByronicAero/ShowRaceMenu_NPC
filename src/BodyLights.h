#pragma once

namespace BodyLights
{
    // Main thread, before the game builds a_npc's body anew: the lights on it are noted.
    void Before(RE::Actor* a_npc);

    // Main thread, after it: the new body and gear get those lights at once and in the next frames.
    void After(RE::Actor* a_npc);
}
