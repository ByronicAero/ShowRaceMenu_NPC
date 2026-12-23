#pragma once

// ColourStore - every version of an NPC's face colours (.dds) once in a shared folder, under the number of its contents. Saves
// name the version they use instead of carrying the whole file.
// Full Global: saves have no looks, so nothing new is stored. What saves of the other version name stays, the rest is deleted at the
// game start.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ColourStore
{
    inline constexpr const char* kFolder = "Data/Textures/CharGen/ShowRaceMenuNPC/Saved";

    // Which stored file: the number of its contents + its size.
    struct Ref
    {
        std::uint64_t id = 0;
        std::uint64_t size = 0;
    };

    // Any thread: the file's contents (remembered until the file changes). Nothing: not readable.
    std::optional<Ref> Of(const std::filesystem::path& a_file);

    // Any thread: the file is in the store (copied there when it is not yet). Nothing: not possible, the save has to carry it.
    std::optional<Ref> Keep(const std::filesystem::path& a_file);

    // The stored file, or an empty path when it is not there (deleted / a save from another PC).
    std::filesystem::path Find(const Ref& a_ref);

    // Face colours for a look whose stored file is gone: only its skin tone (from its .jslot text), no makeup. False: not written.
    bool WritePlain(const std::filesystem::path& a_file, const std::string& a_jslot);

    // At a game save: the stored files it names are in use by this save folder (another MO2 profile's clean-up knows them then).
    void NoteSaved(const std::vector<Ref>& a_refs);

    // Background thread: stored files that no save names any more and that nobody used for a_days are deleted. Knows the saves
    // of every MO2 profile that was played; when one can't be read, nothing is deleted.
    void Clean(int a_days);
}
