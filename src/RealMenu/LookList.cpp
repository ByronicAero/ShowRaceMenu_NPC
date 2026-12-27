// LookList - what the Logging page shows: edited NPCs, missing parts, held back looks.

#include "Internal.h"

namespace RealMenu
{
    // a default NPC has her own preset (colours / makeup kept by this mod, 0.4.98).
    bool HasOwnPreset(RE::Actor* a_actor)
    {
        const auto name = OwnPresetName(a_actor);
        if (name.empty()) {
            return false;
        }
        std::lock_guard lock(g_ownLookLock);
        return g_ownLookFiles.contains(OwnStem(name));
    }

    // This mod saved over the Lazy Follower's preset (a .srmnpc.bak of her RaceMenu / Erin preset exists).
    bool LfSaved(const std::pair<std::string, std::string>& a_presets)
    {
        std::error_code ec;
        if (!a_presets.first.empty()) {
            auto jslot = PresetJslot(a_presets.first);
            jslot = SideFile(jslot, "bak");
            if (std::filesystem::exists(jslot, ec)) {
                return true;
            }
        }
        if (!a_presets.second.empty()) {
            auto erin = LookFiles::ErinPreset(PathText(PresetPath(a_presets.second).filename()));
            erin = SideFile(erin, "bak");
            return std::filesystem::exists(erin, ec);
        }
        return false;
    }

    std::vector<std::string> LookStates(const std::vector<RE::Actor*>& a_actors, std::vector<bool>* a_lf)
    {
        const auto lf = LfFollowers();
        std::vector<std::string> out;
        for (auto actor : a_actors) {
            auto base = actor ? actor->GetActorBase() : nullptr;
            if (a_lf) {
                a_lf->push_back(false);
            }
            if (!base) {
                out.emplace_back("?");
                continue;
            }
            auto it = lf.find(actor->GetFormID());
            if (it == lf.end()) {
                it = lf.find(base->GetFormID());
            }
            if (it != lf.end() && (!it->second.first.empty() || !it->second.second.empty())) {
                if (a_lf) {
                    a_lf->back() = true;
                }
                out.emplace_back(LfSaved(it->second) ? "Modified" : "LF Default");  // was "Default preset" (user)
                continue;
            }
            auto npc = base;
            auto own = g_ownLooks.find(npc->GetFormID());
            if (own == g_ownLooks.end()) {  // a leveled actor's made-up base: its face NPC's record
                npc = base->GetRootFaceNPC();
                if (npc == base) {
                    npc = TemplateOf(base);  // detached from it
                }
                own = npc ? g_ownLooks.find(npc->GetFormID()) : g_ownLooks.end();
            }
            // Modified = this mod saved
            // her look (any edit + Done writes her own preset, 0.4.102). The compare with her plugin record (0.4.84) and
            // the shown-paint check (0.4.101) also caught what the save / other mods change on records and overlays.
            if (HasOwnPreset(actor)) {
                out.emplace_back("Modified");
                continue;
            }
            {
                std::lock_guard lock(g_editedThisRunLock);  // made while playing, edited this game run
                if (actor && g_editedThisRun.contains(actor->GetFormID())) {
                    out.emplace_back("Modified");
                    continue;
                }
            }
            out.emplace_back(own == g_ownLooks.end() ? "?" : "Default");
        }
        return out;
    }

    std::vector<ModifiedForm> ModifiedForms()
    {
        std::vector<ModifiedForm>    out;
        std::unordered_set<RE::FormID> lfBases;
        for (const auto& [id, presets] : LfFollowers()) {
            if (presets.first.empty() && presets.second.empty()) {
                continue;
            }
            auto form = RE::TESForm::LookupByID(id);
            auto actor = form ? form->As<RE::Actor>() : nullptr;
            auto base = actor ? actor->GetActorBase() : form ? form->As<RE::TESNPC>() : nullptr;
            if (base) {
                lfBases.insert(base->GetFormID());
            }
            if (LfSaved(presets)) {
                out.push_back({ id, true });
            }
        }
        // Record changes alone no longer count (only this mod's own presets below); logged as a count only.
        std::size_t differ = 0;
        for (const auto& [id, own] : g_ownLooks) {
            auto npc = lfBases.contains(id) ? nullptr : RE::TESForm::LookupByID<RE::TESNPC>(id);
            if (npc && !SameAsOwnLook(npc, own)) {
                ++differ;
            }
        }
        logger::info("RealMenu: Modified list - {} NPC record(s) differ from their plugin look (save / other mods; not counted as Modified)", differ);
        {
            // Actors made while playing edited this game run (while they still exist)
            std::lock_guard lock(g_editedThisRunLock);
            for (const auto id : g_editedThisRun) {
                if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && !actor->IsDeleted()) {
                    out.push_back({ id, false });
                }
            }
        }
        // Default NPCs with their own preset (file name ends "_<plugin>_<local id>").
        std::vector<std::string> stems;
        {
            std::lock_guard lock(g_ownLookLock);
            stems.assign(g_ownLookFiles.begin(), g_ownLookFiles.end());
        }
        if (auto handler = RE::TESDataHandler::GetSingleton(); handler && !stems.empty()) {
            for (const auto& stem : stems) {
                const auto last = stem.rfind('_');
                if (last == std::string::npos || last + 1 >= stem.size()) {
                    continue;
                }
                const auto local = static_cast<RE::FormID>(std::strtoul(stem.c_str() + last + 1, nullptr, 16));
                const auto head = Lower(stem.substr(0, last));
                for (auto file : handler->files) {
                    if (!file || !head.ends_with("_" + Lower(std::string(file->GetFilename())))) {
                        continue;
                    }
                    auto id = handler->LookupFormID(local, file->GetFilename());
                    // OwnSuffix
                    // names the file GetFile(0) gives (here USSEP), but the form ID can belong to an earlier plugin
                    // (Skyrim.esm) - then the ID under each plugin is tried, the form whose first file is this one taken
                    if (!id || !RE::TESForm::LookupByID(id)) {
                        id = 0;
                        for (auto other : handler->files) {
                            const auto cand = other ? handler->LookupFormID(local, other->GetFilename()) : 0;
                            auto       form = cand ? RE::TESForm::LookupByID(cand) : nullptr;
                            auto       first = form ? form->GetFile(0) : nullptr;
                            if (first && _stricmp(first->GetFilename().data(), file->GetFilename().data()) == 0) {
                                id = cand;
                                break;
                            }
                        }
                    }
                    if (id && std::none_of(out.begin(), out.end(), [id](const ModifiedForm& a_m) { return a_m.id == id; })) {
                        out.push_back({ id, false });
                    } else if (!id) {
                        logger::info("RealMenu: Modified list - own look {} names no form found now", stem);
                    }
                    break;
                }
            }
        }
        return out;
    }

    // 0.5.36 missing parts: per look file, its write time and the lines found (main thread; files change only at Done).
    std::mutex                                                                                  g_missingLock;
    std::unordered_map<std::string, std::pair<std::filesystem::file_time_type, std::vector<MissingPart>>> g_missingCache;
    std::unordered_map<std::string, bool>                                                       g_dataFileSeen;  // lower path -> exists
    std::unordered_set<std::string>                                                             g_missingWarned;  // logged once each

    // a file the game can load (loose or in a BSA), a_root "textures" / "meshes" put in front when missing.
    bool DataFileExists(std::string a_path, std::string_view a_root)
    {
        std::ranges::replace(a_path, '/', '\\');
        while (!a_path.empty() && a_path.front() == '\\') {
            a_path.erase(0, 1);
        }
        auto low = Lower(a_path);
        if (low.starts_with("data\\")) {
            a_path.erase(0, 5);
            low.erase(0, 5);
        }
        if (!low.starts_with(std::string(a_root) + "\\")) {
            a_path = std::format("{}\\{}", a_root, a_path);
            low = std::format("{}\\{}", a_root, low);
        }
        if (auto it = g_dataFileSeen.find(low); it != g_dataFileSeen.end()) {
            return it->second;
        }
        GameFile inFile(a_path);
        auto& in = *inFile;
        const bool ok = in.good();
        g_dataFileSeen.emplace(low, ok);
        return ok;
    }

    // The form of a skee identifier "Mod.esp|1099BC"; a_why gets the reason when there is none.
    RE::TESForm* IdentifierForm(const std::string& a_id, std::string& a_why)
    {
        const auto bar = a_id.find('|');
        auto       dh = RE::TESDataHandler::GetSingleton();
        if (bar == std::string::npos || !dh) {
            a_why = "not readable";
            return nullptr;
        }
        const auto mod = a_id.substr(0, bar);
        auto       file = dh->LookupModByName(mod);
        if (!file || file->compileIndex == 0xFF) {
            a_why = std::format("{} isn't installed or is turned off", mod);
            return nullptr;
        }
        auto local = static_cast<RE::FormID>(std::strtoul(a_id.c_str() + bar + 1, nullptr, 16));
        local = file->IsLight() ? local & 0xFFF : local & 0xFFFFFF;  // skee writes ID & 0xFFFFFF (re-notes: light plugins)
        auto form = RE::TESForm::LookupByID(dh->LookupFormID(local, mod));
        if (!form) {
            a_why = std::format("{} doesn't have it anymore", mod);
        }
        return form;
    }

    // Name of a head part type for the list.
    const char* PartTypeName(RE::BGSHeadPart::HeadPartType a_type)
    {
        switch (a_type) {
        case RE::BGSHeadPart::HeadPartType::kFace:
            return "Head";
        case RE::BGSHeadPart::HeadPartType::kEyes:
            return "Eyes";
        case RE::BGSHeadPart::HeadPartType::kHair:
            return "Hair";
        case RE::BGSHeadPart::HeadPartType::kFacialHair:
            return "Facial Hair";
        case RE::BGSHeadPart::HeadPartType::kScar:
            return "Scar";
        case RE::BGSHeadPart::HeadPartType::kEyebrows:
            return "Brow";
        default:
            return "Head Part";
        }
    }

    // What a look file (.jslot) names that the game does not have: head parts (mod / record / mesh), the Skin
    // Texture set, visible makeup / tint layer textures, overlay textures, face textures. One entry each; the same line only once.
    std::vector<MissingPart> MissingInLook(const std::filesystem::path& a_jslot)
    {
        std::vector<MissingPart> out;
        std::ifstream            in(a_jslot);
        if (!in) {
            return out;
        }
        const auto root = nlohmann::json::parse(in, nullptr, false);
        if (!root.is_object()) {
            return out;
        }
        auto add = [&out](MissingPart a_part) {
            a_part.kind = util::Capitals(std::move(a_part.kind));  // look files have older spellings
            const auto line = a_part.Line();
            const auto same = std::ranges::find_if(out, [&line](const MissingPart& a_p) { return a_p.Line() == line; });
            if (same == out.end()) {
                out.push_back(std::move(a_part));
            } else {
                if (!a_part.detail.empty()) {
                    same->detail += "; " + a_part.detail;
                }
                if (a_part.layer.empty()) {
                    same->layer.clear();  // also picked for another layer
                }
            }
        };
        // something of a plugin (a_id = "Mod.esp|1099BC")
        auto addOf = [&add](std::string a_kind, const std::string& a_id, const std::string& a_why) {
            add({ std::move(a_kind), a_id.substr(0, a_id.find('|')), " isn't enabled or missing data", std::format("{}: {}", a_id, a_why) });
        };
        auto str = [](const nlohmann::json& a_j, const char* a_key) {
            return a_j.is_object() && a_j.contains(a_key) && a_j[a_key].is_string() ? a_j[a_key].get<std::string>() : std::string();
        };
        if (root.contains("headParts") && root["headParts"].is_array()) {
            for (const auto& e : root["headParts"]) {
                const auto id = str(e, "formIdentifier");
                if (id.empty()) {
                    continue;
                }
                std::string why;
                auto        form = IdentifierForm(id, why);
                auto        part = form ? form->As<RE::BGSHeadPart>() : nullptr;
                // without the part's mod only this mod's own note tells what it was (skee's "type" is the place in the list)
                auto kind = part ? std::string(PartTypeName(part->type.get())) : str(e, kPartKind);
                if (kind.empty()) {
                    kind = "Head part";  // saved before 2.0.2, or a RaceMenu preset
                }
                if (!form) {
                    addOf(kind, id, why);
                } else if (!part) {
                    addOf(kind, id, "not a head part anymore");
                } else if (const char* model = part->GetModel(); model && *model && !PartMeshOf(part) && !DataFileExists(model, "meshes")) {
                    addOf(kind, id, std::format("{}, no mesh {}", part->GetFormEditorID(), model));
                }
            }
        }
        if (root.contains("actor") && root["actor"].is_object()) {
            if (const auto id = str(root["actor"], "headTexture"); !id.empty()) {
                std::string why;
                if (!IdentifierForm(id, why)) {
                    addOf("Skin Texture", id, why);
                }
            }
        }
        if (root.contains("tintInfo") && root["tintInfo"].is_array()) {
            for (const auto& e : root["tintInfo"]) {
                const auto tex = str(e, "texture");
                const auto color = e.is_object() && e.contains("color") && e["color"].is_number() ? e["color"].get<std::int64_t>() : 0;
                if (!tex.empty() && ((color >> 24) & 0xFF) != 0 && !DataFileExists(tex, "textures")) {  // shown layers only
                    add({ "Makeup", "", std::format("not installed: {}", tex), "", str(e, "srmnpcBase").empty() ? TintKey(tex.c_str()) : std::string() });
                }
            }
        }
        if (root.contains("overrides") && root["overrides"].is_array()) {
            for (const auto& node : root["overrides"]) {
                const auto name = str(node, "node");
                if (!node.is_object() || !node.contains("values") || !node["values"].is_array()) {
                    continue;
                }
                constexpr int kAlpha = 8;  // skee's key for how much of the layer shows
                if (std::ranges::any_of(node["values"], [](const auto& a_v) {
                        return a_v.is_object() && a_v.contains("key") && a_v["key"] == kAlpha && a_v.contains("data") && a_v["data"].is_number() &&
                               a_v["data"].template get<double>() <= 0.0;
                    })) {
                    continue;  // an empty layer: nothing of it was ever seen
                }
                for (const auto& v : node["values"]) {
                    const auto tex = str(v, "data");
                    if (tex.size() > 4 && Lower(tex).ends_with(".dds") && !util::NamesWord(PathText(PathOf(tex).filename()), "blank") &&
                        !DataFileExists(tex, "textures")) {
                        add({ name.substr(0, name.find(" [")) + " paint", "", std::format("not installed: {}", tex), "" });  // "Body [Ovl1]" -> "Body Paint"
                    }
                }
            }
        }
        if (root.contains("faceTextures") && root["faceTextures"].is_array()) {
            for (const auto& e : root["faceTextures"]) {
                if (const auto tex = str(e, "texture"); !tex.empty() && !DataFileExists(tex, "textures")) {
                    add({ "Face texture", "", std::format("not installed: {}", tex), "" });
                }
            }
        }
        return out;
    }

    // The "_<plugin>_<id>" of an NPC record ("" = made while playing).
    std::string SuffixOfNpc(RE::TESNPC* a_npc)
    {
        auto file = a_npc && a_npc->GetFormID() < 0xFF000000 ? a_npc->GetFile(0) : nullptr;
        if (!file) {
            return {};
        }
        const auto local = file->IsLight() ? a_npc->GetFormID() & 0xFFF : a_npc->GetFormID() & 0xFFFFFF;
        return std::format("_{}_{:06X}", file->GetFilename(), local);
    }

    // The newest own look file (stem) of an NPC record that has no actor loaded ("" = none).
    std::string OwnStemOfNpc(RE::TESNPC* a_npc)
    {
        const auto suffix = SuffixOfNpc(a_npc);
        if (suffix.empty()) {
            return {};
        }
        std::lock_guard lock(g_ownLookLock);
        std::string     best;
        int             bestVersion = -1;
        for (const auto& stem : g_ownLookFiles) {
            if (OwnStemMatches(stem, suffix)) {
                if (const auto v = OwnVersion(stem, suffix.size()); v > bestVersion) {
                    best = stem;
                    bestVersion = v;
                }
            }
        }
        return best;
    }

    // The file of a saved look: a Lazy Follower's RaceMenu preset, else this mod's own look file. Empty = none. a_actor null: by
    // its record; a_lf = LfFollowers().
    std::filesystem::path SavedLookFile(RE::Actor* a_actor, RE::TESNPC* a_npc,
        const std::unordered_map<RE::FormID, std::pair<std::string, std::string>>& a_lf)
    {
        auto it = a_actor ? a_lf.find(a_actor->GetFormID()) : a_lf.end();
        if (it == a_lf.end()) {
            it = a_lf.find(a_npc->GetFormID());
        }
        if (it != a_lf.end() && !it->second.first.empty()) {
            return PresetJslot(it->second.first);
        }
        std::string stem;
        if (a_actor) {
            stem = OwnPresetName(a_actor);
            std::lock_guard ownLock(g_ownLookLock);
            if (!g_ownLookFiles.contains(OwnStem(stem))) {
                stem.clear();
            }
        } else {
            stem = OwnStemOfNpc(a_npc);
        }
        return stem.empty() ? std::filesystem::path() : PresetJslot(stem);
    }

    // a_actor has an edited look that is not put on now: Safe Mode, or held back after crashes.
    bool LookKeptOff(RE::Actor* a_actor)
    {
        auto base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return false;
        }
        const auto preset = LfField(a_actor, "Preset");
        if (!preset.empty() && !LookFiles::IsFollower(preset)) {
            return false;  // a Lazy Follower with its original preset
        }
        const auto file = preset.empty() ? SavedLookFile(a_actor, base, {}) : PresetJslot(preset);
        return !file.empty() && (LookGuard::SafeMode() || LookGuard::IsHeldBack(file));
    }

    std::vector<bool> HeldBackLooks(const std::vector<RE::Actor*>& a_actors, const std::vector<RE::TESNPC*>& a_npcs)
    {
        std::vector<bool> out(a_actors.size(), false);
        if (LookGuard::HeldBack().empty()) {
            return out;
        }
        const auto lf = LfFollowers();
        for (std::size_t i = 0; i < a_actors.size(); ++i) {
            auto npc = a_actors[i] ? a_actors[i]->GetActorBase() : i < a_npcs.size() ? a_npcs[i] : nullptr;
            const auto file = npc ? SavedLookFile(a_actors[i], npc, lf) : std::filesystem::path();
            out[i] = !file.empty() && LookGuard::IsHeldBack(file);
        }
        return out;
    }

    std::vector<std::vector<MissingPart>> MissingParts(const std::vector<RE::Actor*>& a_actors, const std::vector<RE::TESNPC*>& a_npcs)
    {
        std::vector<std::vector<MissingPart>> out(a_actors.size());
        const auto                            lf = LfFollowers();
        std::lock_guard                       lock(g_missingLock);
        for (std::size_t i = 0; i < a_actors.size(); ++i) {
            auto actor = a_actors[i];
            auto npc = actor ? actor->GetActorBase() : i < a_npcs.size() ? a_npcs[i] : nullptr;
            if (!npc) {
                continue;
            }
            const auto jslot = SavedLookFile(actor, npc, lf);
            if (jslot.empty()) {
                continue;
            }
            std::error_code ec;
            const auto      time = std::filesystem::last_write_time(jslot, ec);
            if (ec) {
                continue;
            }
            const auto key = Lower(PathText(jslot));
            auto       cached = g_missingCache.find(key);
            if (cached == g_missingCache.end() || cached->second.first != time) {
                cached = g_missingCache.insert_or_assign(key, std::make_pair(time, MissingInLook(jslot))).first;
            }
            out[i] = cached->second.second;
            const auto who = std::format("{} [{:08X}]", npc->GetName() ? npc->GetName() : "?", actor ? actor->GetFormID() : npc->GetFormID());
            // Makeup the NPC's race names itself and nobody picked: its own mod came without the file, the look lacks nothing
            if (std::ranges::any_of(out[i], [](const MissingPart& a_p) { return !a_p.layer.empty(); })) {
                std::set<std::string> own;
                AddRaceLayers(npc->race, npc->IsFemale(), own);
                if (actor) {
                    AddRaceLayers(actor->GetRace(), npc->IsFemale(), own);
                }
                std::erase_if(out[i], [&](const MissingPart& a_p) {
                    if (a_p.layer.empty() || !own.contains(a_p.layer)) {
                        return false;
                    }
                    if (g_missingWarned.insert(who + a_p.Line()).second) {
                        logger::info("RealMenu: {} - its own race names a makeup file that is not there: {} (no warning)", who, a_p.layer);
                    }
                    return true;
                });
            }
            for (const auto& part : out[i]) {
                const auto line = part.Line();
                if (g_missingWarned.insert(who + line).second) {  // Plugin Status > Warning (once per run)
                    logger::warn("Missing part: {}: {} (look file {})", who, line, PathText(jslot.filename()));
                    if (!part.detail.empty()) {
                        logger::info("RealMenu: missing part of {} - {}", who, part.detail);
                    }
                }
            }
        }
        return out;
    }
}
