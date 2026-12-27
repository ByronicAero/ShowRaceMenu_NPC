// Followers - Lazy Followers and ErinRace: their presets, skins and head parts.

#include "Internal.h"

namespace RealMenu
{
    // Skin Texture slider (0.4.7). 955B80 -> 954C90 reloads the face material from the race's face details set
    // (the slider value). The Erin race's sets have no file paths (MuErinRace gives the player the real files; an
    // NPC's Erin skin comes from her Erin extra preset, put back on every 3D load), so an Erin NPC got the game's
    // blank default textures: blue-white face (Frida + 0.4.6 log, re-notes). In a session, when the chosen set has
    // no diffuse file, her own face texture set (skin + tint) is loaded back the way the game loads one; a race
    // whose sets have files keeps the game's result.
    // Erin NPC (0.4.10): the player's Erin skin is MuErinRace's "complexion" (its per-frame update loads
    // faceN files for the player only); its list is the race's face details list, so Skin Texture value N =
    // complexion N (player 8 = face9). For an NPC Erin has ErinRace.SetSkinByComplexionNumber(actor, N) +
    // UpdateSkin(actor) - what its own Skin Selector does; Erin keeps the number per NPC. Out of range: nothing.
    void SetErinSkin(RE::NiPointer<RE::Actor> a_npc, std::int32_t a_number)
    {
        auto       base = a_npc->GetActorBase();
        const bool female = base && base->IsFemale();
        auto       max = std::make_shared<std::int32_t>(-1);
        auto       chain = Papyrus::Chain::Make();
        chain->Then([max, female](Papyrus::Done a_done) {
            return Papyrus::CallStatic("ErinRace", "GetMaxComplexionNumber", [max, a_done](const Papyrus::Variable& a_v) {
                *max = a_v.IsInt() ? a_v.GetSInt() : -1;
                a_done(a_v);
            }, female);
        });
        chain->Then([max, a_npc, a_number](Papyrus::Done a_done) {
            if (a_number < 0 || a_number >= *max) {
                logger::info("RealMenu: Erin skin {} not set (ErinRace has {} for its sex)", a_number, *max);
                return false;
            }
            logger::info("RealMenu: Erin skin {} set on {} (ErinRace.SetSkinByComplexionNumber)", a_number, a_npc->GetDisplayFullName());
            g_erinSkin = a_number;
            return Papyrus::CallStatic("ErinRace", "SetSkinByComplexionNumber", a_done, a_npc.get(), a_number);
        });
        chain->Then([max, a_npc](Papyrus::Done a_done) {
            return *max > 0 && Papyrus::CallStatic("ErinRace", "UpdateSkin", a_done, a_npc.get());
        });
        chain->Run();
    }

    // Erin's SkinID for skin number N: 0 = "Default", N = the N-th .ec file (name order) in
    // ErinRace/Complexion/<Female|Male> - how MuErinRace fills its complexion slider (ErinRace.log). Empty = none.
    std::string ErinSkinId(std::int32_t a_number, bool a_female)
    {
        if (a_number == 0) {
            return "Default";
        }
        const std::filesystem::path dir = a_female ? "Data/SKSE/Plugins/ErinRace/Complexion/Female" : "Data/SKSE/Plugins/ErinRace/Complexion/Male";
        std::vector<std::string>    files;
        for (const auto& entry : std::filesystem::directory_iterator(dir)) {
            if (entry.is_regular_file() && Lower(PathText(entry.path().extension())) == ".ec") {
                files.push_back(PathText(entry.path().filename()));
            }
        }
        std::ranges::sort(files, [](const std::string& a_l, const std::string& a_r) { return Lower(a_l) < Lower(a_r); });
        return a_number > 0 && static_cast<std::size_t>(a_number) <= files.size() ? files[a_number - 1] : std::string();
    }

    // Lazy Followers NG's answer to 'SRLQ' (LF NG 1.3.4+): it calls add once per follower with a preset
    // and sets answered. Same layout in LF NG's main.cpp.
    struct LfFollowersQuery
    {
        std::uint32_t version = 1;
        bool          answered = false;
        void*         ctx = nullptr;
        void (*add)(void* a_ctx, RE::FormID a_ref, const char* a_preset, const char* a_erinPreset) = nullptr;
        bool asksForLooks = false;  // version 2, answer: it asks for edited looks
    };

    bool g_lfAsksForLooks = false;  // main thread

    // Lazy Followers: follower ref (or base ID, keep file) -> { RaceMenu preset, Erin preset }. 0.4.145: asked from
    // Lazy Followers NG (every follower with a preset, Keep in New Game or not); an older LF NG: its keep file
    // ("Keep in New Game" followers only: "Actor" = "__formData|<plugin>|0x<id>", "Preset", "ErinPreset").
    std::unordered_map<RE::FormID, std::pair<std::string, std::string>> LfFollowers()
    {
        std::unordered_map<RE::FormID, std::pair<std::string, std::string>> lf;
        LfFollowersQuery query;
        query.version = 2;
        query.ctx = &lf;
        query.add = [](void* a_ctx, RE::FormID a_ref, const char* a_preset, const char* a_erinPreset) {
            if (a_ref) {
                (*static_cast<std::unordered_map<RE::FormID, std::pair<std::string, std::string>>*>(a_ctx))[a_ref] = {
                    a_preset ? a_preset : "", a_erinPreset ? a_erinPreset : ""
                };
            }
        };
        constexpr std::uint32_t kLfQuery = 'SRLQ';
        SKSE::GetMessagingInterface()->Dispatch(kLfQuery, &query, sizeof(query), "Lazy Followers NG");
        if (query.answered) {
            g_lfAsksForLooks = query.asksForLooks;
            return lf;
        }
        static bool warned = false;
        if (!warned) {
            warned = true;
            logger::info("RealMenu: Lazy Followers NG did not answer (older than 1.3.4 / not loaded) - its keep file is used "
                         "(only followers with Keep in New Game)");
        }
        if (std::ifstream in("Data/SKSE/Plugins/LazyFollowers/LazyFollowersNGKeep.json"); in) {
            const auto root = nlohmann::json::parse(in, nullptr, false);
            auto       handler = RE::TESDataHandler::GetSingleton();
            if (root.is_object() && handler) {
                for (const auto& [key, slot] : root.items()) {
                    if (!slot.is_object() || !slot.contains("Actor") || !slot["Actor"].is_string()) {
                        continue;
                    }
                    const auto actor = slot["Actor"].get<std::string>();
                    const auto a = actor.find('|');
                    const auto b = actor.rfind('|');
                    if (a == std::string::npos || b <= a) {
                        continue;
                    }
                    const auto local = static_cast<RE::FormID>(std::strtoul(actor.c_str() + b + 1, nullptr, 16));
                    const auto id = handler->LookupFormID(local, actor.substr(a + 1, b - a - 1));
                    auto       field = [&](const char* a_name) {
                        return slot.contains(a_name) && slot[a_name].is_string() ? slot[a_name].get<std::string>() : std::string();
                    };
                    if (id) {
                        lf[id] = { field("Preset"), field("ErinPreset") };
                    }
                }
            }
        }
        return lf;
    }

    // Her Lazy Followers "Preset" (RaceMenu preset in CharGen\Exported) or "ErinPreset" (file in ErinRace/Preset),
    // matched by her ref or base ID. Empty = none.
    std::string LfField(RE::Actor* a_npc, const char* a_field)
    {
        const auto lf = LfFollowers();
        auto       it = lf.find(a_npc->GetFormID());
        if (auto base = a_npc->GetActorBase(); it == lf.end() && base) {
            it = lf.find(base->GetFormID());
        }
        if (it == lf.end()) {
            return {};
        }
        return std::string_view(a_field) == "ErinPreset" ? it->second.second : it->second.first;
    }

    // The Erin preset Lazy Followers NG applies to her.
    std::string LfErinPreset(RE::Actor* a_npc) { return LfField(a_npc, "ErinPreset"); }

    // At session open, a Lazy Follower this mod has not saved
    // over yet (no .srmnpc.bak of her preset) gets her race written to RaceBackup - the one her preset was made for
    // if it is known and differs (an earlier race switch + Done left her on another race), else the one she has.
    void KeepLfRace(RE::Actor* a_npc, const std::string& a_preset)
    {
        auto jslotBackup = PresetJslot(a_preset);
        jslotBackup = SideFile(jslotBackup, "bak");
        const auto file = RaceBackup(a_preset);
        if (a_preset.empty() || std::filesystem::exists(file) || std::filesystem::exists(jslotBackup)) {
            return;
        }
        auto race = LookFiles::g_apart ? a_npc->GetRace() : PresetRaceOf(a_preset);  // apart: it is Lazy Followers NG's own
        if (!race) {
            race = a_npc->GetRace();
        }
        const auto key = FormKey(race);
        if (key.empty()) {
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream out(file, std::ios::trunc);
        out << key;
        logger::info("RealMenu: its race before any edit kept for Reset Lazy Follower: {} ({}) in {}", race->GetFormEditorID(), key,
            PathText(file));
    }

    std::unordered_map<RE::FormID, LfLook> g_lfLooks;  // follower ref -> its preset file as last read

    // The look of a_actor's Lazy Followers preset, read again when the file or the preset changed; null = nothing of this
    // mod in it. What the earlier one brought goes off its record then (a_done: right after a Done - the session put the new
    // look's on already).
    const LfLook* LfLookOf(RE::Actor* a_actor, bool a_done = false)
    {
        const auto id = a_actor->GetFormID();
        const auto name = LfField(a_actor, "Preset");
        auto       it = g_lfLooks.find(id);
        const auto off = [a_actor]() {
            SetPresetMeshes(a_actor->GetActorBase(), {}, "its Lazy Followers preset changed");
            RaceSwitch::SetPresetSkin(a_actor->GetActorBase(), a_actor->GetRace(), {}, "its Lazy Followers preset changed");
            RaceSwitch::SetPresetHeight(a_actor, std::nullopt, "its Lazy Followers preset changed");
        };
        if (name.empty()) {
            if (it != g_lfLooks.end()) {
                if (it->second.has) {
                    off();
                }
                g_lfLooks.erase(it);
            }
            return nullptr;
        }
        const auto      path = PresetJslot(name);
        std::error_code ec;
        const auto      time = std::filesystem::last_write_time(path, ec);
        if (it != g_lfLooks.end() && it->second.preset == name && !ec && it->second.time == time) {
            SkinHorns::Hide(a_actor->GetActorBase(), it->second.hornsOff);  // a game load showed them
            if (!g_active || SessionNpc().get() != a_actor) {  // in RaceMenu now: as picked there
                PartColours::Put(a_actor->GetActorBase(), it->second.colours);
            }
            return it->second.has ? &it->second : nullptr;
        }
        LfLook look;
        look.preset = name;
        look.time = time;
        try {
            std::ifstream in(path);
            const auto    root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            look.hornsOff = root.is_object() && root.contains(kHornsOff);
            look.colours = PartColoursOf(root);
            if (root.is_object() && root.contains(kLfLook) && root[kLfLook].is_object()) {
                const auto race = FormOfKey<RE::TESRace>(root[kLfLook].value("race", std::string()));
                look.has = race != nullptr;
                look.race = race ? race->GetFormID() : 0;
                look.female = root[kLfLook].value("female", false);
                look.skin = SkinFrom(root);
                look.meshes = MeshesFrom(root);
                if (root.contains(kNpcHeight) && root[kNpcHeight].is_number()) {
                    look.height = root[kNpcHeight].get<float>();
                }
                if (root.contains("srmnpcBodyColor") && root["srmnpcBodyColor"].is_string()) {
                    look.body = static_cast<std::uint32_t>(std::stoul(root["srmnpcBodyColor"].get<std::string>(), nullptr, 16));
                }
            }
        } catch (const std::exception& e) {
            look.has = false;
            logger::warn("RealMenu: {} not read - {}", PathText(path), e.what());
        }
        if (it != g_lfLooks.end() && it->second.has && !a_done) {
            off();
        }
        g_bakedTexLooks.erase(name);  // its textures are read again too
        auto& kept = g_lfLooks[id] = std::move(look);
        SkinHorns::Hide(a_actor->GetActorBase(), kept.hornsOff);
        if (!g_active || SessionNpc().get() != a_actor) {
            PartColours::Put(a_actor->GetActorBase(), kept.colours);
        }
        return kept.has ? &kept : nullptr;
    }

    // The look file a_npc's baked textures / eye placement come from: its Lazy Followers preset (LfLook), else its own look.
    std::string ExtraLookName(RE::Actor* a_npc)
    {
        const auto it = a_npc ? g_lfLooks.find(a_npc->GetFormID()) : g_lfLooks.end();
        return it != g_lfLooks.end() && it->second.has ? it->second.preset : OwnPresetName(a_npc);
    }

    // Main thread: a loaded Lazy Follower's body skin, height and body colour as its look has them (Lazy Followers sets its
    // own on a real NPC, RaceMenu the Skin Tone's colour). True if it has such a look.
    bool LfLookFollow(RE::Actor* a_npc)
    {
        auto base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        auto race = a_npc ? a_npc->GetRace() : nullptr;
        if (!base || !race || (g_active && SessionNpc().get() == a_npc)) {
            return false;
        }
        const auto before = base->skin;
        const auto look = LfLookOf(a_npc);
        if (!look) {
            return false;
        }
        if (race->GetFormID() != look->race || base->IsFemale() != look->female) {
            return true;  // another race / sex now: waits until it is back
        }
        if (RaceSwitch::PresetSkin(base).Empty()) {
            RaceSwitch::SetPresetSkin(base, race, look->skin, "its Lazy Followers preset");
        } else {
            RaceSwitch::FitSkinToRace(a_npc, "its Lazy Followers preset");
        }
        RaceSwitch::SetPresetHeight(a_npc, look->height, "its Lazy Followers preset");
        const bool head = SetPresetMeshes(base, look->meshes, "its Lazy Followers preset");
        if ((base->skin != before || head) && a_npc->Is3DLoaded()) {
            logger::info("RealMenu: {} - rebuilt with the body of its look", a_npc->GetDisplayFullName());
            a_npc->DoReset3D(false);
        }
        const auto& c = base->bodyTintColor;
        if (look->body && *look->body != (static_cast<std::uint32_t>(c.red) << 16 | static_cast<std::uint32_t>(c.green) << 8 | c.blue)) {
            BodyColorFromLook(a_npc, look->preset);
            ReapplyPaintsLater(a_npc);  // the skin colour update recolours the paints too
        }
        return true;
    }

    // Done on a Lazy Follower whose look has what a preset brought: the face shape into its preset file, then the file
    // loaded like Lazy Followers does it (the face shape shows only through that).
    void LfLookAfterDone(RE::Actor* a_npc)
    {
        if (!g_ownPreset.empty() || g_lfPreset.empty() || !g_setExtras) {
            return;
        }
        if (g_shape && g_shape->base == a_npc->GetActorBase() && g_shape->computed && ShapeFitsNow(a_npc)) {
            WriteShape(g_lfPreset);
        }
        g_shape.reset();
        LfLookOf(a_npc, true);
        ShapeLater(600, [handle = a_npc->GetHandle(), name = g_lfPreset]() {
            auto npc = handle.get();
            if (!npc || g_active || !npc->Is3DLoaded()) {
                return;  // its next 3D load: Lazy Followers loads the file
            }
            OwnFaceData(npc->GetActorBase());
            const bool ok = Papyrus::CallStatic("CharGen", "LoadCharacterEx", [handle, name](const Papyrus::Variable& a_v) {
                logger::info("RealMenu: Lazy Followers preset {} put on again after Done - CharGen.LoadCharacterEx returned {}", name,
                    a_v.IsBool() ? (a_v.GetBool() ? "true" : "false") : "?");
                SKSE::GetTaskInterface()->AddTask([handle]() {
                    if (auto actor = handle.get(); actor && !g_active) {
                        LfLookFollow(actor.get());
                        ReapplyPaintsLater(actor.get());
                        PartTexturesLater(handle, 1000);
                    }
                });
            }, npc.get(), npc->GetRace(), RE::BSFixedString(LookFiles::SkeeName(name)), std::int32_t(1 | 8));
            if (!ok) {
                logger::warn("RealMenu: Lazy Followers preset {} not put on again after Done - its face shape shows at its next load", name);
            }
        });
    }

    void NoteErinPreset(const std::string& a_name)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        if (!npc || !LfErinPreset(npc.get()).empty()) {
            return;  // a Lazy Follower's Erin preset is picked in Lazy Followers
        }
        std::string text;
        if (!ReadFile(PresetPath(a_name), text)) {
            logger::warn("Erin extra preset {}: file not readable, so it can't be kept for {}", a_name, npc->GetDisplayFullName());
            return;
        }
        g_erinText = std::move(text);
        g_erinSkin = -1;  // the preset's skin replaces one picked before
    }

    std::string SessionErinPreset()
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        return npc ? ErinTextNow(npc.get()) : std::string();
    }

    std::string LfErinPresetOf(RE::Actor* a_actor)
    {
        return a_actor ? LfErinPreset(a_actor) : std::string();
    }

    // a head part as it can be saved in a preset. ErinRace makes a runtime copy of each part it morphs,
    // editor ID "ErinMorphs<n>_<original editor ID>*<n>" (ErinRace.log: ErinMorphs1_aaErin2SGBrows09_Highpoly*21),
    // in its own ID range (BFFxxx, not stable between game runs): that copy gives the original part, found by its
    // editor ID (null if it can't be found). Any other part is returned as it is.
    RE::BGSHeadPart* ErinRealPart(RE::BGSHeadPart* a_part)
    {
        const std::string_view id = a_part ? a_part->GetFormEditorID() : "";
        const auto             star = id.rfind('*');
        const auto             under = id.find('_');
        if (!id.starts_with("ErinMorphs") || star == std::string_view::npos || under == std::string_view::npos || under + 1 >= star) {
            return a_part;
        }
        const std::string original(id.substr(under + 1, star - under - 1));
        auto              real = RE::TESForm::LookupByEditorID<RE::BGSHeadPart>(original);
        logger::info("RealMenu: Erin runtime head part {} [{:08X}] -> {} {}", id, a_part->GetFormID(), original,
            real ? std::format("[{:08X}] kept for the preset", real->GetFormID()) : std::string("not found - not kept"));
        return real;
    }

    RE::BGSHeadPart* ErinRealPartOf(RE::BGSHeadPart* a_part)
    {
        return ErinRealPart(a_part);
    }

    int DedupeErinParts(RE::Actor* a_actor, std::string_view a_why, bool a_rebuild)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base || !base->headParts || base->numHeadParts <= 0) {
            return 0;
        }
        // ErinRace names its copies "ErinMorphs<n>_<part>*<serial>[*<serial>]" - the last serial grows with each copy
        auto serial = [](RE::BGSHeadPart* a_part) {
            const std::string_view id = a_part && a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "";
            const auto             star = id.rfind('*');
            return star == std::string_view::npos ? -1 : std::atoi(std::string(id.substr(star + 1)).c_str());
        };
        auto isCopy = [](RE::BGSHeadPart* a_part) {
            const std::string_view id = a_part && a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "";
            return id.starts_with("ErinMorphs");
        };
        std::map<std::uint32_t, RE::BGSHeadPart*> newest;  // type -> newest copy (types other than "misc" 0)
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            auto part = base->headParts[i];
            const auto type = part ? static_cast<std::uint32_t>(part->type.get()) : 0u;
            if (!part || type == 0 || !isCopy(part)) {
                continue;
            }
            if (auto& best = newest[type]; !best || serial(part) > serial(best)) {
                best = part;
            }
        }
        std::set<RE::BGSHeadPart*> drop;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            auto part = base->headParts[i];
            const auto type = part ? static_cast<std::uint32_t>(part->type.get()) : 0u;
            if (part && type != 0 && isCopy(part) && newest[type] != part) {
                drop.insert(part);
                for (auto extra : part->extraParts) {
                    drop.insert(extra);
                }
            }
        }
        for (const auto& [type, keep] : newest) {  // an extra part the kept copy uses itself stays
            for (auto extra : keep->extraParts) {
                drop.erase(extra);
            }
        }
        if (drop.empty()) {
            return 0;
        }
        std::vector<RE::BGSHeadPart*> keep;
        std::string                   gone;
        for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
            auto part = base->headParts[i];
            if (drop.contains(part)) {
                if (part && part->type.get() != RE::BGSHeadPart::HeadPartType::kMisc) {
                    gone += std::format(" {}", part->GetFormEditorID() ? part->GetFormEditorID() : "?");
                }
                continue;
            }
            keep.push_back(part);
        }
        auto parts = RE::calloc<RE::BGSHeadPart*>(std::max<std::size_t>(1, keep.size()));  // the old array is left alone
        std::copy(keep.begin(), keep.end(), parts);
        const int removed = base->numHeadParts - static_cast<int>(keep.size());
        base->headParts = parts;
        base->numHeadParts = static_cast<std::int8_t>(keep.size());
        logger::info("RealMenu: {} [{:08X}] - {} old ErinRace head part copies taken off ({}):{}", a_actor->GetDisplayFullName(),
            a_actor->GetFormID(), removed, a_why, gone);
        if (a_rebuild && a_actor->Is3DLoaded()) {
            a_actor->DoReset3D(false);  // her head rebuilt with one of each
        }
        return removed;
    }

    // 0.5.97 (user video 2026-12-11 10-00-27, Lazy Follower Ciel: Erin > Breton > Done, then back to Erin in the next session =
    // Erin race defaults): a Lazy Follower on the race its preset was made for (<preset>.race.bak) and its record's sex gets
    // its look from before this mod's first save over its preset (SRMNPC_<preset>.jslot.bak = what Reset Lazy Follower puts
    // back; no backup = the preset was never saved over, it is the original). a_dds = its face colours backup (may not exist).
    bool LfOriginalLook(RE::Actor* a_npc, nlohmann::ordered_json& a_out, std::filesystem::path& a_dds)
    {
        auto       base = a_npc && !a_npc->IsPlayerRef() ? a_npc->GetActorBase() : nullptr;
        const auto preset = base ? LfField(a_npc, "Preset") : std::string();
        if (preset.empty()) {
            return false;
        }
        std::string key;
        {
            std::ifstream in(RaceBackup(preset));
            std::getline(in, key);
        }
        key.erase(key.find_last_not_of(" \t\r\n") + 1);
        auto race = key.empty() ? nullptr : FormOfKey<RE::TESRace>(key);
        if (!race || a_npc->GetRace() != race) {
            return false;
        }
        if (const auto own = OwnLookOf(base); own && own->female != base->IsFemale()) {
            return false;  // not on its record's sex
        }
        auto jslot = SideFile(PresetJslot(preset), "bak");
        auto dds = SideFile(PresetDds(preset), "bak");
        std::error_code ec;
        if (!std::filesystem::exists(jslot, ec)) {
            jslot = PresetJslot(preset);  // never saved over by this mod: the preset itself
            dds = PresetDds(preset);
        }
        try {
            std::ifstream in(jslot);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            if (!root.is_object() || !root.contains("headParts")) {
                return false;
            }
            a_out = std::move(root);
            a_dds = dds;
            logger::info("RealMenu: {} - back on its Lazy Followers race {}: its original look from {}", a_npc->GetDisplayFullName(),
                race->GetFormEditorID(), PathText(jslot));
            return true;
        } catch (...) {
            return false;
        }
    }

    // Lazy Followers NG's question about one follower; same layout in its LFAppearance.cpp.
    struct EditedLookQuery
    {
        std::uint32_t version = 1;
        RE::FormID    ref = 0;
        const char*   preset = nullptr;
        const char*   erinPreset = nullptr;
        RE::FormID    slotRace = 0;
        bool          apply = false;
        bool          mine = false;  // answers from here on
        RE::FormID    race = 0;
        RE::FormID    originalRace = 0;
        char          look[260]{};
        char          erin[260]{};
    };

    std::set<RE::FormID> g_followerBodyOn;  // main thread: followers whose edited body is on in this loaded game

    // a_actor stands on its race's skeleton of the other sex (game load: the save has the sex from before the edit).
    bool WrongSkeleton(RE::Actor* a_actor)
    {
        const auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        const auto race = base ? a_actor->GetRace() : nullptr;
        const auto body = race && a_actor->Is3DLoaded() ? a_actor->Get3D(false) : nullptr;
        if (!body || !body->name.c_str()) {
            return false;
        }
        const auto file = [race](bool a_female) {
            const char* model = race->skeletonModels[a_female ? RE::SEXES::kFemale : RE::SEXES::kMale].GetModel();
            const auto  path = Lower(model ? model : "");
            return path.substr(path.find_last_of("\\/") + 1);
        };
        const auto wrong = file(!base->IsFemale());
        return wrong != file(base->IsFemale()) && Lower(body->name.c_str()) == wrong;
    }

    // Any thread: some seconds after a preset pass, a skeleton still of the wrong sex is made anew. Not at once: the pass changes the race
    // too, which builds the actor again, and two of these at the same time crash the game in the actor's movement. A race change
    // brings the right skeleton by itself, nothing is left to do then.
    void MendSkeletonLater(RE::ActorHandle a_actor)
    {
        static std::mutex                                                 lock;
        static std::map<std::uint32_t, std::chrono::steady_clock::time_point> asked;  // one check at a time for an actor
        {
            std::lock_guard guard(lock);
            const auto      now = std::chrono::steady_clock::now();
            if (const auto it = asked.find(a_actor.native_handle()); it != asked.end() && now - it->second < std::chrono::seconds(20)) {
                return;
            }
            asked[a_actor.native_handle()] = now;
        }
        std::thread([a_actor]() {
            std::this_thread::sleep_for(std::chrono::seconds(6));
            SKSE::GetTaskInterface()->AddTask([a_actor]() {
                if (auto actor = a_actor.get(); actor && !g_active && !g_gameLoading && WrongSkeleton(actor.get())) {
                    NewSkeletonForSex(actor.get(), "its edited look");
                }
            });
        }).detach();
    }

    // Lazy Followers NG has just put its own setting for the sex on a_actor's record (every preset pass): the edit's again, before anything
    // is built with it. Not for the save. a_rebuild: a skeleton of the other sex that is up already is made anew, once the pass is through.
    void PutFollowerSex(RE::Actor* a_actor, const nlohmann::ordered_json& a_look, bool a_rebuild)
    {
        auto       base = a_actor->GetActorBase();
        const auto own = OwnRaceSex(base);
        const bool now = base->IsFemale();
        bool       female = now;
        if (a_look.contains(kLfSex) && a_look[kLfSex].is_object()) {
            female = GlobalLooks::SexFor(now, a_look[kLfSex].value("female", now), a_look[kLfSex].value("from", now));
        } else if (own && a_look.contains(kLfLook) && a_look[kLfLook].is_object()) {  // edited before the sex was kept by itself
            female = GlobalLooks::SexFor(now, a_look[kLfLook].value("female", now), own->second);
        }
        if (female != now) {
            if (female) {
                base->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
            } else {
                base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
            }
            static std::set<RE::FormID> logged;
            if (logged.insert(a_actor->GetFormID()).second) {
                logger::info("RealMenu: {} [{:08X}] - {} again as in its edited look, Lazy Followers NG has it as {} (logged once)", a_actor->GetDisplayFullName(),
                    a_actor->GetFormID(), female ? "female" : "male", now ? "female" : "male");
            }
        }
        if (a_rebuild && WrongSkeleton(a_actor)) {
            MendSkeletonLater(a_actor->GetHandle());
        }
    }

    void AnswerLazyFollowers(EditedLookQuery& a_q)
    {
        const std::string preset = a_q.preset ? a_q.preset : "";
        auto              actor = RE::TESForm::LookupByID<RE::Actor>(a_q.ref);
        if (!LookFiles::g_apart || !actor || !actor->GetActorBase()) {
            return;
        }
        const auto put = [](char (&a_to)[260], const std::string& a_text) {
            if (a_text.size() < sizeof(a_to)) {
                std::memcpy(a_to, a_text.c_str(), a_text.size() + 1);
            }
        };
        // Safe Mode: no edit is offered, so the follower gets its original preset. Not while its own session is closing.
        if (LookGuard::SafeMode() && !(g_active && SessionNpc().get() == actor)) {
            if (LookFiles::IsFollower(preset)) {
                logger::info("LookGuard: the edited look of {} (Lazy Follower) not put on - Safe Mode is on", actor->GetDisplayFullName());
            }
            return;
        }
        if (a_q.erinPreset && *a_q.erinPreset) {
            const auto file = PathText(PresetPath(a_q.erinPreset).filename());
            if (const auto path = LookFiles::ErinPreset(file); PathText(path.parent_path().filename()) == LookFiles::kFollowers) {
                put(a_q.erin, "CharGen\\ShowRaceMenuNPC\\Followers\\" + file);
            }
        }
        if (g_active && SessionNpc().get() == actor) {
            a_q.mine = true;  // its session is not closed yet: the race is written with its look
            return;
        }
        if (preset.empty() || !LookFiles::IsFollower(preset)) {
            return;
        }
        const auto edit = FollowerEditOf(preset);
        if (!edit.root.is_object()) {
            logger::warn("{}: the edited look of {} can't be read - its original preset is used", preset, actor->GetDisplayFullName());
            return;
        }
        const auto race = GlobalLooks::RaceFor(a_q.slotRace, edit.race ? edit.race->GetFormID() : 0, edit.original ? edit.original->GetFormID() : 0);
        a_q.mine = true;
        a_q.race = race.race;
        a_q.originalRace = race.original;
        put(a_q.look, LookFiles::SkeeName(preset));
        PutFollowerSex(actor, edit.root, a_q.apply);
        if (!a_q.apply) {
            return;
        }
        const bool foreign = edit.race && edit.original && edit.race != edit.original;
        if (race.race && actor->GetRace() && actor->GetRace()->GetFormID() != race.race) {
            RaceSwitch::TakeOffBoneKeys(actor);
        }
        if (g_followerBodyOn.insert(actor->GetFormID()).second) {
            RaceSwitch::PutLookBody(actor, edit.root, false);  // the save has the original's
        }
        std::ifstream in(SideFile(PresetJslot(preset), "bak"));  // the original
        RaceSwitch::NoteFollowerBody(actor, edit.root, in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json(), foreign);
    }

    void ListenToLazyFollowers()
    {
        if (!GetModuleHandleW(L"LazyFollowersNG.dll")) {
            return;  // not installed
        }
        SKSE::GetMessagingInterface()->RegisterListener("Lazy Followers NG", [](SKSE::MessagingInterface::Message* a_message) {
            if (a_message && a_message->type == 'LFLK' && a_message->data && a_message->dataLen >= sizeof(EditedLookQuery)) {
                try {
                    AnswerLazyFollowers(*static_cast<EditedLookQuery*>(a_message->data));
                } catch (const std::exception& e) {
                    logger::error("RealMenu: Lazy Followers NG's question not answered - {}", e.what());
                }
            }
        });
    }

    void ForgetFollowerBodies() { g_followerBodyOn.clear(); }

    RE::TESNPC* LookNpc(const std::string& a_owner)
    {
        if (auto npc = NpcOfOwner(a_owner)) {
            return npc;
        }
        // The file named is the record's first one, but the ID can belong to an earlier plugin (as in ModifiedForms)
        const auto [plugin, id] = GlobalLooks::FormOfOwner(a_owner);
        auto       data = RE::TESDataHandler::GetSingleton();
        if (!data || plugin.empty() || !data->LookupModByName(plugin)) {
            return nullptr;
        }
        for (auto file : data->files) {
            auto npc = file ? data->LookupForm<RE::TESNPC>(id, file->GetFilename()) : nullptr;
            auto first = npc ? npc->GetFile(0) : nullptr;
            if (first && _stricmp(first->GetFilename().data(), plugin.c_str()) == 0) {
                return npc;
            }
        }
        return nullptr;
    }

    bool IsFollowersNpc(RE::TESNPC* a_npc)
    {
        for (const auto& [id, names] : LfFollowers()) {
            auto form = RE::TESForm::LookupByID(id);
            auto actor = form ? form->As<RE::Actor>() : nullptr;
            if (form == a_npc || (actor && actor->GetActorBase() == a_npc)) {
                return true;
            }
        }
        return false;
    }
}
