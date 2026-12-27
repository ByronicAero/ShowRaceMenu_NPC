// PresetRace - which race and sex a preset was made for (PresetNeedsSwitch).

#include "Internal.h"

namespace RealMenu
{
    // Her Lazy Followers RaceMenu preset (.jslot) path.
    std::filesystem::path PresetJslot(const std::string& a_name)
    {
        return LookFiles::Jslot(a_name);
    }

    // The file keeping a Lazy Follower's race from before this mod's first edit ("<plugin>|<hex local id>").
    std::filesystem::path RaceBackup(const std::string& a_name)
    {
        return LookFiles::Backup(std::filesystem::path(LookFiles::kOldLooks) / PathOf(a_name + ".race"));
    }

    // The race a preset was made for, like Lazy Followers NG's PresetRace: every head part votes for the
    // races of its valid-race list (face part 3, others 1); most votes wins, ties go to a playable, then a
    // non-vampire race; a tie between races of the same kind (UBE parts fit all UBE races) = null (unknown).
    RE::TESRace* PresetRaceOf(const std::string& a_name)
    {
        std::ifstream in(PresetJslot(a_name));
        const auto    root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
        if (!root.is_object() || !root.contains("headParts") || !root["headParts"].is_array()) {
            return nullptr;
        }
        std::unordered_map<RE::TESRace*, int> votes;
        for (const auto& entry : root["headParts"]) {
            auto part = PresetPart(entry);
            if (!part || !part->validRaces) {
                continue;
            }
            const int weight = part->type == RE::BGSHeadPart::HeadPartType::kFace ? 3 : 1;
            for (auto form : part->validRaces->forms) {
                if (auto race = form ? form->As<RE::TESRace>() : nullptr) {
                    votes[race] += weight;
                }
            }
        }
        auto kind = [](RE::TESRace* a_r) {
            return std::pair{ a_r->data.flags.all(RE::RACE_DATA::Flag::kPlayable), !a_r->HasKeywordString("Vampire") };
        };
        auto rank = [&](RE::TESRace* a_r, int a_votes) {
            const auto [playable, notVampire] = kind(a_r);
            return std::tuple{ a_votes, playable, notVampire, -static_cast<std::int64_t>(a_r->GetFormID()) };
        };
        RE::TESRace* best = nullptr;
        int          bestVotes = 0;
        for (auto& [race, n] : votes) {
            if (!best || rank(race, n) > rank(best, bestVotes)) {
                best = race;
                bestVotes = n;
            }
        }
        for (auto& [race, n] : votes) {
            if (best && race != best && n == bestVotes && kind(race) == kind(best)) {
                return nullptr;
            }
        }
        return best;
    }

    // A race's editor ID without its vampire ending (NordRaceVampire -> NordRace): the same race for a preset.
    std::string RaceStem(RE::TESRace* a_race)
    {
        std::string id = Lower(a_race && a_race->GetFormEditorID() ? a_race->GetFormEditorID() : "");
        if (const auto at = id.find("vampire"); at != std::string::npos) {
            id.erase(at, 7);
        }
        return id;
    }

    // The layer textures a race names itself (as TintKey), added to a_out.
    void AddRaceLayers(RE::TESRace* a_race, bool a_female, std::set<std::string>& a_out)
    {
        auto face = a_race ? a_race->faceRelatedData[a_female ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
        if (!face || !face->tintMasks) {
            return;
        }
        for (auto asset : *face->tintMasks) {
            if (const char* path = asset ? asset->texture.file.textureName.c_str() : nullptr; path && *path) {
                a_out.insert(TintKey(path));
            }
        }
    }

    // How well a preset's colour layers match a race's own (0 .. 1): the layer textures are named per race (FemaleHead
    // HighElf_Lips ...). a_layers: the preset's textures as TintKey.
    float LayerMatch(RE::TESRace* a_race, bool a_female, const std::set<std::string>& a_layers)
    {
        std::set<std::string> own;
        if (!a_layers.empty()) {
            AddRaceLayers(a_race, a_female, own);
        }
        std::size_t same = 0;
        for (const auto& layer : a_layers) {
            same += own.contains(layer) ? 1 : 0;
        }
        return own.empty() ? 0.0f : 2.0f * static_cast<float>(same) / static_cast<float>(own.size() + a_layers.size());
    }

    // The race + sex preset a_path was made for against the actor's (session NPC or player): true = it has to be switched to a_race /
    // a_female. A preset saved in an NPC session says it (srmnpcLook). Else: the sex its head parts are for, and of the
    // races its face part fits the one whose colour layers it has; the NPC's own race when that is as good, and also when
    // the preset does not show one race.
    bool PresetNeedsSwitch(const std::string& a_path, RE::TESRace*& a_race, bool& a_female)
    {
        auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
        auto base = npc ? npc->GetActorBase() : nullptr;
        auto race = npc ? npc->GetRace() : nullptr;
        if (!base || !race) {
            return false;
        }
        const auto             file = PresetFileName(a_path);
        const bool             wasFemale = base->IsFemale();
        nlohmann::ordered_json root;
        for (const auto& path : { std::filesystem::path("Data") / PathOf(a_path), PathOf(a_path) }) {
            if (std::ifstream in(path); in) {
                root = nlohmann::ordered_json::parse(in, nullptr, false);
                break;
            }
        }
        if (!root.is_object()) {
            return false;
        }
        RE::TESRace* want = nullptr;
        bool         female = wasFemale;
        std::string  how;
        try {
            if (root.contains("srmnpcLook") && root["srmnpcLook"].is_object()) {
                want = RE::TESForm::LookupByEditorID<RE::TESRace>(root["srmnpcLook"].value("race", std::string()));
                female = root["srmnpcLook"].value("female", wasFemale);
                how = "saved in it";
            }
            if (!want && root.contains("srmnpcRace") && root["srmnpcRace"].is_object()) {  // RaceIntoPreset
                want = RE::TESForm::LookupByEditorID<RE::TESRace>(root["srmnpcRace"].value("race", std::string()));
                female = root["srmnpcRace"].value("female", wasFemale);
                how = "its saved race";
            }
            if (!want && root.contains("headParts") && root["headParts"].is_array()) {
                using Flag = RE::BGSHeadPart::Flag;
                RE::BGSHeadPart* face = nullptr;
                int              sexVotes = 0;  // > 0 female
                for (const auto& entry : root["headParts"]) {
                    auto part = PresetPart(entry);
                    if (!part) {
                        continue;
                    }
                    const bool isFace = part->type.get() == RE::BGSHeadPart::HeadPartType::kFace;
                    const bool f = part->flags.all(Flag::kFemale), m = part->flags.all(Flag::kMale);
                    if (f != m) {
                        sexVotes += (f ? 1 : -1) * (isFace ? 5 : 1);
                    }
                    if (isFace && !face) {
                        face = part;
                    }
                }
                if (sexVotes != 0) {
                    female = sexVotes > 0;
                }
                std::set<std::string> layers;
                if (root.contains("tintInfo") && root["tintInfo"].is_array()) {
                    for (const auto& tint : root["tintInfo"]) {
                        for (const char* key : { "srmnpcBase", "texture" }) {  // srmnpcBase: the layer under a picked texture
                            if (tint.is_object() && tint.contains(key) && tint[key].is_string()) {
                                layers.insert(TintKey(tint[key].get<std::string>().c_str()));
                                break;
                            }
                        }
                    }
                }
                // the playable, not vampire races its face part is made for
                std::vector<std::pair<RE::TESRace*, float>> fits;
                if (face && face->validRaces) {
                    for (auto form : face->validRaces->forms) {
                        auto r = form ? form->As<RE::TESRace>() : nullptr;
                        if (r && r->data.flags.all(RE::RACE_DATA::Flag::kPlayable) && RaceStem(r) == Lower(r->GetFormEditorID()) &&
                            std::ranges::none_of(fits, [r](const auto& a_f) { return a_f.first == r; })) {
                            fits.emplace_back(r, LayerMatch(r, female, layers));
                        }
                    }
                }
                float best = 0.0f;
                for (const auto& [r, match] : fits) {
                    best = std::max(best, match);
                }
                // more than one fits (UBE parts fit all UBE races): the one its file is named after ("Xina_Nord_UBE"), also when
                // the colour layers in it are another race's
                const bool several = fits.size() > 1;
                RE::TESRace* named = nullptr;
                int          names = 0;
                for (const auto& [r, match] : fits) {
                    auto       word = RaceStem(r);  // "00ube_nordrace" -> "nord"
                    if (const auto at = word.find_last_of('_'); at != std::string::npos) {
                        word.erase(0, at + 1);
                    }
                    if (word.ends_with("race")) {
                        word.erase(word.size() - 4);
                    }
                    if (util::NamesWord(file, word)) {
                        named = r;
                        ++names;
                    }
                }
                std::erase_if(fits, [best](const auto& a_f) { return a_f.second < best - 0.02f; });
                const auto own = std::ranges::find_if(fits, [&](const auto& a_f) { return RaceStem(a_f.first) == RaceStem(race); });
                if (names == 1 && several) {
                    want = named;
                    how = "its file name";
                } else if (own != fits.end()) {
                    want = own->first;
                    how = "its head parts fit the NPC's race";
                } else if (fits.size() == 1) {
                    want = fits.front().first;
                    how = std::format("its head parts / colour layers, match {:.2f}", best);
                } else {
                    // the same people in another race mod: NordRace <-> 00UBE_NordRace
                    for (const auto& [r, match] : fits) {
                        const auto a = RaceStem(r), b = RaceStem(race);
                        if (!b.empty() && !a.empty() && (a.ends_with(b) || b.ends_with(a))) {
                            want = r;
                            how = "the NPC's race in the preset's race mod";
                            break;
                        }
                    }
                }
            }
        } catch (const std::exception& e) {
            logger::warn("RealMenu: preset {} - its race / sex not read ({})", file, e.what());
            return false;
        }
        if (!want) {
            logger::info("RealMenu: preset {} doesn't show which race it is for - {} keeps its race", file, npc->GetDisplayFullName());
            want = race;
        } else if (RaceStem(want) == RaceStem(race)) {
            want = race;  // also a vampire of that race
        }
        if (want == race && female == wasFemale) {
            return false;
        }
        logger::info("RealMenu: preset {} is for {} {} ({}) - {} is {} {}: switched first", file, female ? "female" : "male", want->GetFormEditorID(),
            how.empty() ? "sex from its head parts" : how, npc->GetDisplayFullName(), wasFemale ? "female" : "male", race->GetFormEditorID());
        a_race = want;
        a_female = female;
        return true;
    }

    // "<plugin>|<hex local id>" of a form (empty if it has no file).
    std::string FormKey(const RE::TESForm* a_form)
    {
        auto file = a_form ? a_form->GetFile(0) : nullptr;
        if (!file) {
            return {};
        }
        const auto id = a_form->GetFormID();
        const auto local = file->IsLight() ? id & 0xFFF : id & 0xFFFFFF;
        return std::format("{}|{:X}", file->GetFilename(), local);
    }
}
