#pragma once

// Tint - the face tint .dds RaceMenu's LoadCharacterEx loads with a preset (Textures\CharGen\Exported\<name>.dds).

namespace Tint
{
    // Main thread. Copies the actor's FaceGen tint file (loose or from a BSA) to a_file. False + a_error on failure.
    // a_premade - always its plugin's pre-made FaceGen tint (not the file its face uses now).
    bool ExportFaceTint(RE::Actor* a_actor, const std::filesystem::path& a_file, std::string& a_error, bool a_premade = false);

    // The path of an NPC's FaceGen colours file inside Data (its face template's when it has one), "" when unknown. The file may not exist.
    std::string FaceFileOf(RE::TESNPC* a_npc);

    // The tint texture file of the actor's loaded face, relative to Data ("" when there is none). 0.5.19: for BakedTint.
    std::string LoadedTintPath(RE::Actor* a_actor);
}
