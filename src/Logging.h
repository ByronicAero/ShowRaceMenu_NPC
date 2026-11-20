#pragma once

// Logging - the actor lists of the menu's Logging page (0.4.84): scans the player's cell or an area around her and
// keeps one row per actor (name, sex, race, base / ref form ID, location, look state). 0.4.91: scans again by itself
// (after a load, on entering a cell, after a reset / session) and a second list of every Modified NPC in the game.

namespace Logging
{
    // How a scan finds actors.
    enum class Mode
    {
        kCell,  // every actor in the player's current cell
        kArea,  // loaded actors within a radius around the player
    };

    // One actor of the last scan (texts ready to draw).
    struct Row
    {
        RE::FormID  ref = 0;  // 0 = not loaded (Modified list only): no target / reset from the row
        std::string actor;
        std::string sex;
        std::string race;
        std::string baseId;
        std::string refId;
        std::string location;
        std::string state;       // "Default", "LF Default" (Lazy Follower) or "Modified"
        bool        lf = false;  // a Lazy Follower (0.4.88: right-click Reset Lazy Follower, else Reset NPC)
    };

    // Starts a scan on the main thread (any thread). a_meters: radius for kArea. Ignored while one runs. The mode and
    // radius are kept for the automatic scans (0.4.91).
    void Scan(Mode a_mode, float a_meters);

    // Any thread (0.4.91): the scan again with the last mode / radius (By Scan Area 30 m before any).
    void Rescan();

    // Any thread (0.4.91): the Modified list again (every NPC whose look differs from her plugin's / every Lazy
    // Follower this mod saved over, loaded or not). Ignored while one runs.
    void ScanModified();

    // Any thread (0.4.91): Rescan + ScanModified a_ms from now (after a load, a reset, a session).
    void RescanSoon(int a_ms);

    // SMF render thread (0.4.146): the Logging page was drawn - the automatic scans (load, cell, session, reset) run
    // only from then on (its first view scans by itself).
    void PageShown();

    // A scan is running.
    bool Scanning();
    bool ScanningModified();

    // The rows of the last scan / Modified list (a copy; any thread).
    std::vector<Row> Rows();
    std::vector<Row> ModifiedRows();

    // kDataLoaded (0.4.91): the player entering a cell starts a scan.
    void Install();
}
