// Tint - the face tint RaceMenu's LoadCharacterEx needs next to a preset (Textures\CharGen\Exported\<name>.dds).
// Copies, through the game's file system (loose file or BSA), the tint the NPC's face uses right now - e.g.
// Textures\CharGen\Exported\Ciel.dds from an earlier RaceMenu preset (0.2.10; 0.2.7-0.2.9 always took the FaceGen
// tint, so a face with a preset tint lost it). Only the texture's file name is read, no GPU memory. Fallback:
//   Textures\Actors\Character\FaceGenData\FaceTint\<plugin>\<form ID without load order, 8 hex>.dds
// Before (copied from Lazy Followers NG) the loaded tint texture was read back from the GPU with the immediate D3D11
// context; that crashed the NVIDIA driver twice (0.2.3, 0.2.6: the game uses the context at the same time).

#include "Tint.h"

namespace Tint
{
    namespace
    {
        // The NPC whose FaceGen files the game uses: the face template if there is one, else the NPC itself.
        RE::TESNPC* FaceNPC(RE::Actor* a_actor)
        {
            auto npc = a_actor->GetActorBase();
            return npc && npc->faceNPC ? npc->faceNPC : npc;
        }

        // FaceGen tint path of a_npc inside Data, "" when its plugin is unknown.
        std::string FaceTintPath(RE::TESNPC* a_npc)
        {
            auto file = a_npc ? a_npc->GetFile(0) : nullptr;
            if (!file) {
                return {};
            }
            const std::uint32_t local = file->IsLight() ? (a_npc->GetFormID() & 0xFFF) : (a_npc->GetFormID() & 0xFFFFFF);
            return std::format("Textures\\Actors\\Character\\FaceGenData\\FaceTint\\{}\\{:08X}.dds", file->GetFilename(), local);
        }
    }

    std::string FaceFileOf(RE::TESNPC* a_npc) { return FaceTintPath(a_npc && a_npc->faceNPC ? a_npc->faceNPC : a_npc); }

    // The tint texture file of the actor's loaded face, relative to Data ("" when there is none).
    std::string LoadedTintPath(RE::Actor* a_actor)
    {
        auto obj = a_actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace);
        auto geo = obj ? obj->AsGeometry() : nullptr;
        if (!geo) {
            return {};
        }
        auto prop = geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
        auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        auto mat = shader ? shader->material : nullptr;
        if (!mat || mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
            return {};
        }
        auto        tint = static_cast<RE::BSLightingShaderMaterialFacegen*>(mat)->tintTexture.get();
        std::string name = tint && tint->name.c_str() ? tint->name.c_str() : "";
        std::string low = name;
        std::ranges::transform(low, low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (low.starts_with("data\\") || low.starts_with("data/")) {
            name = name.substr(5);
        }
        return name;
    }

    bool ExportFaceTint(RE::Actor* a_actor, const std::filesystem::path& a_file, std::string& a_error, bool a_premade)
    {
        if (!a_actor) {
            a_error = "no actor";
            return false;
        }
        auto path = a_premade ? std::string() : LoadedTintPath(a_actor);  // a_premade -> the FaceGen file below
        if (!path.empty()) {
            // Already our own file (an earlier session on this NPC): nothing to copy, it must not be truncated.
            std::string lowPath = path, lowFile = PathText(a_file.filename());
            std::ranges::transform(lowPath, lowPath.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            std::ranges::transform(lowFile, lowFile.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lowPath.ends_with(lowFile)) {
                logger::info("Tint: the face already uses {} - kept", path);
                return true;
            }
        } else {
            path = FaceTintPath(FaceNPC(a_actor));
        }
        if (path.empty()) {
            a_error = "the NPC's plugin is unknown";
            return false;
        }
        GameFile inFile(path);
        auto& in = *inFile;
        if (!in.good() || !in.stream) {
            a_error = "no tint file at " + path;
            return false;
        }
        const std::uint32_t size = in.stream->totalSize;
        if (size == 0) {
            a_error = "empty tint file at " + path;
            return false;
        }
        std::vector<char> data(size);
        if (!in.read(data.data(), size)) {
            a_error = "could not read " + path;
            return false;
        }

        std::error_code ec;
        std::filesystem::create_directories(a_file.parent_path(), ec);
        std::ofstream out(a_file, std::ios::binary | std::ios::trunc);
        if (!out) {
            a_error = "could not write " + PathText(a_file);
            return false;
        }
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!out) {
            a_error = "could not write " + PathText(a_file);
            return false;
        }
        logger::info("Tint: {} ({} bytes) copied to {}", path, size, PathText(a_file));
        return true;
    }
}
