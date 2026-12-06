#pragma once

// Logging - the actor lists of the menu's Logging page (0.4.84): scans the player's cell or an area around her and
// keeps one row per actor (name, sex, race, base / ref form ID, location, look state). 0.4.91: scans again by itself
// (after a load, on entering a cell, after a reset / session) and a second list of every Modified NPC in the game.
// 0.4.212 (user): a third list "Find" = every actor reference the game holds (any loaded or persistent one).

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
        RE::FormID  ref = 0;        // her reference (0.4.212: also when not loaded, for Teleport); 0 = none known
        bool        loaded = true;  // 0.4.212: 3D loaded - only then target / reset from the row
        std::string actor;
        std::string sex;
        std::string race;
        std::string plugin;    // 0.4.219: the plugin of her NPC record (else of her placed reference) - the Actors filter
        std::string relation;  // 0.4.217: her relationship rank with the player ("Friend", "Ally"...)
        std::string baseId;
        std::string refId;
        std::string location;
        std::string state;       // "Default", "LF Default" (Lazy Follower) or "Modified"
        bool        lf = false;  // a Lazy Follower (0.4.88: right-click Reset Lazy Follower, else Reset NPC)
        bool        unique = true;     // 0.5.13: her NPC record has the Unique flag (Hide Generic Names keeps her)
        bool        raceMenu = false;  // 0.5.10: her race is playable (listed in RaceMenu) - Race filter "RaceMenu Races"
        std::vector<std::string> missing;  // 0.5.36: Modified - what its saved look names that is not installed (RealMenu::MissingParts)
    };

    // Starts a scan on the main thread (any thread). a_meters: radius for kArea. Ignored while one runs. The mode and
    // radius are kept for the automatic scans (0.4.91).
    void Scan(Mode a_mode, float a_meters);

    // Any thread (0.4.91): the scan again with the last mode / radius (By Scan Area 30 m before any).
    void Rescan();

    // Any thread (0.4.91): the Modified list again (every NPC whose look differs from her plugin's / every Lazy
    // Follower this mod saved over, loaded or not). Ignored while one runs.
    void ScanModified();

    // Any thread (0.4.212): the Find list again - every actor reference in the game (not the player / disabled /
    // deleted), loaded or not. Ignored while one runs.
    void ScanAll();

    // Any thread (0.4.91): Rescan + ScanModified a_ms from now (after a load, a reset, a session). 0.4.216: + ScanAll once
    // the Find list was made.
    void RescanSoon(int a_ms);

    // SMF render thread (0.4.146): the Logging page was drawn - the automatic scans (load, cell, session, reset) run
    // only from then on (its first view scans by itself).
    void PageShown();

    // SMF render thread (0.5.1, user: Location column "old place, not updated"): at most once a second, the Location of
    // every listed actor whose 3D is loaded is read again on the game thread (the rest of the row stays as scanned).
    void RefreshLocations();

    // A scan is running.
    bool Scanning();
    bool ScanningModified();
    bool ScanningAll();

    // The rows of the last scan / Modified list (a copy; any thread).
    std::vector<Row> Rows();
    std::vector<Row> ModifiedRows();
    std::vector<Row> AllRows();

    // kDataLoaded (0.4.91): the player entering a cell starts a scan.
    void Install();
}
