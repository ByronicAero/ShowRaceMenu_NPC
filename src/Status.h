#pragma once

// Status - 0.4.169 (user: show which parts are switched off): every warning / error the plugin logs is also kept in
// memory (one row per distinct text, with a count) for the Logging page's "Plugin status" list. A hook that finds
// unexpected bytes ("not as expected", "not found", "not hooked") already logs a warning, so nothing else is needed.

namespace Status
{
    // One distinct warning / error text.
    struct Row
    {
        std::string text;
        std::string firstTime;  // "HH:MM:SS" of the first one
        bool        error = false;
        int         count = 0;
    };

    // The log sink to add next to the file sink (main.cpp SetupLog).
    std::shared_ptr<spdlog::sinks::sink> Sink();

    // Any thread: every row so far (oldest first).
    std::vector<Row> Rows();

    // 0.4.169 (user: one part per mod it works around): a mod this plugin has its own handling for, whether it is
    // installed, and what that handling does (Docs/compat-map.md lists the code for each).
    struct Mod
    {
        const char* name;
        const char* what;
        bool        found = false;
    };

    // Main / render thread, after kDataLoaded: every such mod with "found" filled in.
    std::vector<Mod> Mods();
}
