#pragma once

// Profile - diagnostic: what the game's threads run during the long frames while a RaceMenu is open (Logging checkbox on).

namespace Profile
{
    // Main thread, a RaceMenu opened: starts the sampler thread. It ends by itself when a_open says no and writes its result
    // to the log. a_open: any thread.
    void Start(std::function<bool()> a_open);
}
