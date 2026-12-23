#pragma once

// CleanSave - the game save Clean Everything makes at its end, so the save on the drive is clean too.

namespace CleanSave
{
    // Any thread: one normal game save once the game is free (this mod's window closed; 10 min at most). It is the user's: never
    // deleted by this mod. A notification when it is made, and Logging is told.
    void Request();

    // kSaveGame: a_name = the save's file name.
    void OnGameSaved(const std::string& a_name);
}
