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

    // Any thread: the rows with a_part in their text go (what they warn about is solved). Returns how many.
    std::size_t Clear(std::string_view a_part);

    // a mod this plugin has its own handling for, whether it is
    // installed, and what that handling does (Docs/compat-map.md lists the code for each).
    struct Mod
    {
        const char* name;
        const char* what;
        bool        found = false;
    };

    // Main / render thread, after kDataLoaded: every such mod with "found" filled in.
    std::vector<Mod> Mods();

    // kDataLoaded, own thread - every loaded SKSE
    // plugin DLL that uses RaceMenu's own class ("RaceSexMenu" in the file) and that this plugin has no handling for is
    // logged as a warning (it may change the player instead of the NPC while RaceMenu is open on her).
    void ScanAddons();
    // Any thread: the DLL file names ScanAddons found (empty until it ran).
    std::vector<std::string> UnknownAddons();

    // Menu thread: RaceMenu Enhancer's preset panel switches race and sex before a load by itself now (its 'Switch Race/Sex').
    // On an NPC that takes long: it waits for the player to change. Read from its settings files, at most once a second.
    bool EnhancerSwitchesRace();

    // RaceMenu did not answer this plugin's interface request: skse64.log tells why (not loaded / SKSE's start-up message
    // stopped at another plugin before it); one warning for the Plugin Status list.
    void ExplainSilentRaceMenu();
}
