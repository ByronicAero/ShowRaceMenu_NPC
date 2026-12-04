#pragma once

// Tint - the face tint .dds RaceMenu's LoadCharacterEx loads with a preset (Textures\CharGen\Exported\<name>.dds).

namespace Tint
{
    // Main thread. Copies the actor's FaceGen tint file (loose or from a BSA) to a_file. False + a_error on failure.
    // 0.4.247: a_premade - always its plugin's pre-made FaceGen tint (not the file its face uses now).
    bool ExportFaceTint(RE::Actor* a_actor, const std::filesystem::path& a_file, std::string& a_error, bool a_premade = false);
}
