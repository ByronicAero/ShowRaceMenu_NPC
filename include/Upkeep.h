#pragma once

// Upkeep - how long this mod's repeating checks (face paint layers, hair and horns in body skins, missed looks) take on the game's main
// thread. One log line a minute with Logging on: tells whether a lag near many edited NPCs is one of them.

#include <algorithm>
#include <chrono>

namespace Upkeep
{
    using Clock = std::chrono::steady_clock;

    inline double            g_total = 0.0;  // ms since g_since; all of it main thread only
    inline double            g_longest = 0.0;
    inline int               g_runs = 0;
    inline Clock::time_point g_since = Clock::now();

    // One run of a check: from here to the end of the scope.
    struct Run
    {
        Clock::time_point start = Clock::now();

        ~Run()
        {
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            g_total += ms;
            g_longest = std::max(g_longest, ms);
            ++g_runs;
        }
    };

    // Main thread, now and then: the line for the last minute, then from zero.
    inline void Report(bool a_log, int a_actors)
    {
        const auto now = Clock::now();
        const auto seconds = std::chrono::duration<double>(now - g_since).count();
        if (seconds < 60.0) {
            return;
        }
        if (a_log && g_runs > 0) {
            logger::info("Upkeep: {} checks in {:.0f} s took {:.0f} ms together, the longest {:.1f} ms ({} NPCs near)", g_runs, seconds, g_total, g_longest, a_actors);
        }
        g_total = g_longest = 0.0;
        g_runs = 0;
        g_since = now;
    }
}
