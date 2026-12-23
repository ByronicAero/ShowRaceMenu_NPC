#pragma once

// GlobalLooks - the Full Global version: an edited NPC has the same (newest) look in every save and every new game, a Reset NPC
// counts in all of them too, and nothing of a look is written into a save (RealMenu::LooksOutOfSave): without this plugin the
// NPCs are the original ones. NPCs only: a Lazy Follower's preset files stay as each save has them.
// Older saves can still have edits in them, so resets are remembered: Data\SKSE\Plugins\ShowRaceMenuNPC\ResetNPCs.txt.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace GlobalLooks
{
    // Always true in this version (kept so that the code matches the version with an option).
    bool On();

    // An NPC's look was reset / a new one was made at Done. a_owner = "_<plugin>_<id>" (RealMenu's OwnSuffix). Any thread.
    void NoteReset(const std::string& a_owner);
    void NoteDone(const std::string& a_owner);

    // The look a_name came from a pack: the running game was not saved with it (NeedsBody). Any thread.
    void NoteImported(const std::string& a_name);

    // No reset is remembered any more.
    void ForgetResets();

    // Before a game load / at a new game: no look on the drive is known to that game yet.
    void GameStarts();

    // Game load: files of the save that are not used are taken out of both lists (paths as the save has them).
    // Returns the looks on the drive that have to go.
    std::vector<std::string> SaveLoaded(std::map<std::string, std::string>& a_files, const std::vector<std::string>& a_named,
        std::vector<std::string>& a_skippedNames);

    // The loaded save is from a version that kept looks in the save.
    bool OlderSave();

    // The remembered resets, "_<plugin>_<id>" in lower case.
    std::vector<std::string> ResetOwners();

    // The look a_name belongs to an NPC that was reset: it is not put on, the NPC is reset in this save too.
    bool WasReset(const std::string& a_name);

    // The look a_name is not the one this save was made with: body sliders and scales have to come from its file.
    bool NeedsBody(const std::string& a_name);
}
