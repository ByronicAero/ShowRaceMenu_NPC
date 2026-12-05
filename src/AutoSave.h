#pragma once

// AutoSave - 0.5.8 (user): the Logging page option "Auto Save (backup saves)". Off by default. On: a game save right
// before this mod opens RaceMenu (on an NPC or on yourself) = the backup, and one after that RaceMenu closes. 0.5.9: the
// game's own normal saves (listed under the character, with a picture); this mod deletes its own oldest beyond 3 of each.

namespace AutoSave
{
    // Any thread: the option is on.
    bool Enabled();

    // Main thread: option on = the "before" save, then a_then about 1 s later (main thread); off = a_then now.
    // a_who names the actor for the log.
    void Before(const std::string& a_who, std::function<void()> a_then);

    // kSaveGame (0.5.9): a_name = the save's file name - one this mod asked for is remembered (and its 4th-oldest deleted).
    void OnGameSaved(const std::string& a_name);

    // kDataLoaded: RaceMenu close -> the "after" save of a session Before started.
    void Install();
}
