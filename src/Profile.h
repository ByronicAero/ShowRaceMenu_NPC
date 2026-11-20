#pragma once

// Profile - diagnostic (0.4.72): finds what the game's threads run during the long frames ("freezes") of an NPC session.
// Kept for later use (user, 2026-11-15); off unless RealMenu.cpp's kProfileFreezes is set to true.

namespace Profile
{
    // Main thread, right after a session became active: starts the sampler thread for this session. It ends by itself
    // when the session ends and writes its result to the log.
    void Start();
}
