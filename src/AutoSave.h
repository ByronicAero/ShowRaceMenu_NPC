#pragma once

// AutoSave - 0.5.40 (user: "we might have to bring back the auto save"; picked: after Done only). The Logging page option
// "Auto Save after Done", off by default. On: once RaceMenu on an NPC closed with Done after a real edit, a normal game
// save is made so the edit is in a save at once (each save keeps its own NPC looks - loading an older save puts its
// looks back). This mod keeps its own last 3 of these saves and deletes older ones; your saves are never touched.

namespace AutoSave
{
    // Any thread: the option is on.
    bool Enabled();

    // Main thread, RealMenu::End: an NPC session closed. a_edited = Done after an edit (Leave / no edit = no save).
    void SessionClosed(const std::string& a_who, bool a_edited);

    // Any thread (0.5.11, user: Uninstall Mod then a save): one normal game save once the game is free (the menu closed;
    // 10 min at most). Kept as yours (not one of this mod's last 3, never deleted); a notification + Logging is told.
    void SaveForUninstall();

    // kSaveGame: a_name = the save's file name - the one this mod asked for is remembered (and its 4th-oldest deleted).
    void OnGameSaved(const std::string& a_name);
}
