#pragma once

// Anims - RaceMenu Enhancer's idle controls (Select Idle, Play / Pause, Replay, Stop) on the NPC during a session.
// FUCK-RACE.dll only ever plays idles on / freezes the player; its calls are hooked in memory and sent to the NPC.

namespace Anims
{
    // Before a session opens (main thread): hooks FUCK-RACE.dll 2.3.1's idle calls once (code bytes checked).
    void Install();

    // Session ended (main thread): un-freezes the NPC if Enhancer's pause froze her.
    void SessionEnd();
}
