#pragma once

#include "MissingPart.h"

// Logging - the actor lists of the menu's Logging page (0.4.84): scans the player's cell or an area around her and
// keeps one row per actor (name, sex, race, base / ref form ID, location, look state). 0.4.91: scans again by itself
// (after a load, on entering a cell, after a reset / session) and a second list of every Modified NPC in the game.
// a third list "Find" = every actor reference the game holds (any loaded or persistent one).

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
        RE::FormID  base = 0;       // her NPC record (a 'not placed' Find row: Teleport to Me places one)
        RE::FormID  record = 0;     // its NPC record, every row (Export)
        bool        loaded = true;  // 3D loaded - only then target / reset from the row
        std::string actor;
        std::string ownName;   // its record's name, when a quest shows another one (Serana as "Mysterious Woman") - search only
        std::string sex;
        std::string race;
        std::string plugin;    // the plugin of her NPC record (else of her placed reference) - the Actors filter
        std::string pluginLast;  // the LAST plugin changing her NPC record when it is another one (a replacer) - also matches the Mod filter
        std::string lookAddon;   // the last plugin that really changed her look (PluginLooks) - column NPC Addon
        std::string relation;  // her relationship rank with the player ("Friend", "Ally"...)
        std::string baseId;
        std::string refId;
        std::string location;
        std::string state;       // "Default", "LF Default" (Lazy Follower) or "Modified"
        bool        dead = false;  // a dead body: "(dead)" after its name, no Teleport to Me
        bool        lf = false;  // a Lazy Follower (0.4.88: right-click Reset Lazy Follower, else Reset NPC)
        bool        unique = true;     // her NPC record has the Unique flag (Hide Generic Names keeps her)
        bool        raceMenu = false;  // her race is playable (listed in RaceMenu) - Race filter "RaceMenu Races"
        std::vector<MissingPart> missing;  // Modified - what its saved look names that is not installed (RealMenu::MissingParts)
        bool        heldBack = false;  // Modified - its saved look is held back after crashes (LookGuard)
        std::string unsupported;  // the plugin whose head parts RaceMenu can't edit (RealMenu::UnsupportedLook), "" = none
    };

    // Main thread: a row for each NPC record, as the Modified list has it (an empty one for null).
    std::vector<Row> RowsOf(const std::vector<RE::TESNPC*>& a_npcs);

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

    // An NPC opened in RaceMenu or picked in the Find tab - first in the Recent list
    // (30 kept, in the settings file, so it lasts between game runs). Any thread; a_ref may be 0 (a record with no actor).
    void NoteRecent(RE::FormID a_ref, RE::FormID a_base);

    // Any thread (0.5.43): the Recent list's rows made again on the main thread. Ignored while one runs.
    void ScanRecent();
    bool ScanningRecent();
    std::vector<Row> RecentRows();
    // Any thread: empties the Recent list, also in the settings file. The NPCs and their looks stay as they are.
    void ClearRecent();
    // Any thread: takes these NPCs (ref, base; one of them may be 0) off the Recent list.
    void ClearRecent(std::vector<std::pair<RE::FormID, RE::FormID>> a_npcs);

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

    // Logging > Options "Clean Everything" state.
    enum class Uninstall
    {
        kNone,
        kProcessing,  // resetting every Modified NPC
        kDone,        // finished (cleared again by the next Done with an edit)
    };

    // Any thread (0.5.11): the Modified list made again, then Reset NPC on every row, one after the other (2 s apart).
    // Ignored while one runs.
    void UninstallAll();

    // Main thread: Reset NPC on an NPC record with no actor in the game, done on a hidden copy. False: could not be done.
    bool ResetUnplaced(RE::FormID a_base, const char* a_what);

    // Any thread: Reset NPC on every Modified NPC (the list is made again first); nothing else is deleted, no game save.
    // Ignored while it or Clean Everything runs. RevertSkipped: NPCs of the last run that could not be reset.
    void        RevertAll();
    bool        Reverting();
    std::size_t RevertSkipped();
    std::size_t RevertUnplaced();  // ... and Lazy Followers that are not in the world

    // Any thread: the state and how many Modified rows could not be reset (not in memory now / RaceMenu was open).
    Uninstall    UninstallState();
    std::size_t  UninstallSkipped();
    // The files of this mod it deleted (number, bytes); 0 = none / kept because an NPC was skipped.
    std::pair<std::size_t, std::uintmax_t> UninstallDeleted();

    // Any thread (0.5.11): an NPC was edited and saved with Done - the "Done" of Clean Everything goes away.
    void NoteModified();

    // Any thread (0.5.11, user: save after Done): Clean Everything's game save was made / it is made.
    void NoteUninstallSaved();
    bool UninstallSaved();
}
