#pragma once

// Util - small game helpers several files used to keep their own copy of (merged 0.5.131). Included by PCH.h.
// The plain text helpers (util::Lower / Hex / NowMs) are in TextUtil.h.

namespace util
{
    // a_fn on the main thread after a_ms.
    inline void After(int a_ms, std::function<void()> a_fn)
    {
        std::thread([a_ms, fn = std::move(a_fn)]() mutable {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
            SKSE::GetTaskInterface()->AddTask(std::move(fn));
        }).detach();
    }

    // Name of a loaded texture ("-" for none).
    inline std::string TexName(RE::NiSourceTexture* a_tex)
    {
        return a_tex && a_tex->name.c_str() && *a_tex->name.c_str() ? a_tex->name.c_str() : "-";
    }

    // The actor's loaded face: geometry, its lighting shader property and material (all null if none).
    struct Face
    {
        RE::BSGeometry*                   geo = nullptr;
        RE::BSLightingShaderProperty*     shader = nullptr;
        RE::BSLightingShaderMaterialBase* mat = nullptr;
    };

    // The face of a_actor's loaded head (empty Face if none).
    inline Face FaceOf(RE::Actor* a_actor)
    {
        Face f;
        auto obj = a_actor ? a_actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace) : nullptr;
        f.geo = obj ? obj->AsGeometry() : nullptr;
        auto prop = f.geo ? f.geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
        f.shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        f.mat = f.shader ? static_cast<RE::BSLightingShaderMaterialBase*>(f.shader->material) : nullptr;
        return f;
    }

    // The folders the game can save to, the likeliest first; only ones that hold a save (a .skse). a_why = what was tried.
    // CommonLib's name of the game's folder under My Games is wrong on some builds ("Skyrim.INI" on 1.6.1170), so the known names
    // are tried too. sLocalSavePath: MO2 changes it for profiles with their own saves.
    inline std::vector<std::filesystem::path> SaveFolders(std::string& a_why)
    {
        namespace fs = std::filesystem;
        std::vector<fs::path> out;
        const auto            log = SKSE::log::log_directory();  // ...\My Games\<game>\SKSE
        if (!log) {
            a_why = "no My Games folder";
            return out;
        }
        std::string local = "Saves";
        if (auto ini = RE::INISettingCollection::GetSingleton()) {
            if (auto s = ini->GetSetting("sLocalSavePath:General"); s && s->GetType() == RE::Setting::Type::kString && s->data.s && *s->data.s) {
                local = s->data.s;
            }
        }
        while (!local.empty() && (local.back() == '\\' || local.back() == '/')) {
            local.pop_back();
        }
        const auto            games = log->parent_path().parent_path();
        std::vector<fs::path> tries;
        for (const auto& game : { log->parent_path().filename(), fs::path("Skyrim Special Edition"), fs::path("Skyrim Special Edition GOG") }) {
            if (std::ranges::find(tries, game) != tries.end()) {
                continue;
            }
            tries.push_back(game);
            const auto             folder = games / game / PathOf(local);
            std::error_code        ec;
            fs::directory_iterator it(folder, ec), end;
            bool                   found = false;
            for (; !found && !ec && it != end; it.increment(ec)) {
                found = it->path().extension() == L".skse";
            }
            if (found) {
                out.push_back(folder);
            } else {
                a_why += std::format("{}{}\\{}: {}", a_why.empty() ? "" : "; ", PathText(game), local, ec ? "not there" : "no save");
            }
        }
        return out;
    }
}
