// RaceList - see RaceList.h. The race is marked playable (with a name that tells it apart) only for the moment the game makes the list.

#include "RaceList.h"

#include "RealMenu.h"

#include <Windows.h>

namespace RaceList
{
    namespace
    {
        constexpr std::uintptr_t kRacesOffset = 0x140;  // RaceSexMenu: BSTArray<Row>[2] (men, women), 0x18 each
        constexpr RE::FormID     kNordRace = 0x13746;

        // One race of the menu's list (re-notes "RaceSexMenu").
        struct Row
        {
            RE::TESRace*                race;      // 00
            std::array<std::byte, 0x20> rest{};    // 08 its sliders (an empty array), made at a race change
        };
        static_assert(sizeof(Row) == 0x28);

        // a_race's plugin without its ending, "" for a race made in the game.
        std::string PluginOf(RE::TESRace* a_race)
        {
            const auto  file = a_race->GetFile(0);
            std::string name = file ? std::string(file->GetFilename()) : std::string();
            return name.substr(0, name.rfind('.'));
        }

        // The name in the Race tab: its own, with what sets it apart when a playable race has the same one ("Nord (GORE)").
        std::string NameOf(RE::TESRace* a_race)
        {
            const char* own = a_race->GetFullName();
            if (!own || !*own) {
                own = a_race->GetFormEditorID();
            }
            std::string name = own && *own ? own : PluginOf(a_race);
            for (auto other : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRace>()) {
                const char* its = other && other != a_race && other->data.flags.all(RE::RACE_DATA::Flag::kPlayable) ? other->GetFullName() : nullptr;
                if (its && _stricmp(its, name.c_str()) == 0) {
                    const char* id = a_race->GetFormEditorID();
                    return std::format("{} ({})", name,
                        a_race->HasKeywordString("Vampire") ? std::string("Vampire") :
                        Custom(a_race) || !id || !*id       ? PluginOf(a_race) :
                                                              std::string(id));
                }
            }
            return name;
        }

        // The hidden races of the actor RaceMenu opens on: the one it has now and its record's (Done keeps that one).
        std::vector<RE::TESRace*> RacesToList()
        {
            std::vector<RE::TESRace*> races;
            const auto actor = RealMenu::Active() ? RealMenu::SessionActor() : RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton());
            const auto base = actor ? actor->GetActorBase() : nullptr;
            for (auto race : { actor ? actor->GetRace() : nullptr, base ? base->race : nullptr }) {
                if (Hidden(race) && std::ranges::find(races, race) == races.end()) {
                    races.push_back(race);
                }
            }
            return races;
        }

        // RaceSexMenu::PostCreate: makes the race list and sends it to the panel.
        struct PostCreate
        {
            static void Thunk(RE::RaceSexMenu* a_menu)
            {
                struct Kept
                {
                    RE::TESRace*      race;
                    RE::BSFixedString name;
                };
                std::vector<Kept> kept;
                for (auto race : RacesToList()) {
                    const auto name = NameOf(race);
                    kept.push_back({ race, race->fullName });
                    race->fullName = name.c_str();
                    logger::info("RaceList: {} is listed in the Race tab as '{}'", race->GetFormEditorID() ? race->GetFormEditorID() : "?", name);
                }
                for (const auto& k : kept) {
                    k.race->data.flags.set(RE::RACE_DATA::Flag::kPlayable);
                }
                Original(a_menu);
                for (const auto& k : kept) {
                    k.race->data.flags.reset(RE::RACE_DATA::Flag::kPlayable);
                    k.race->fullName = k.name;
                }
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // a_vtable is RaceSexMenu's: its class name is read from the game's own type info.
        bool IsMenuTable(std::uintptr_t a_vtable)
        {
            const auto image = REL::Module::get().base();
            const auto header = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
            const auto size = header->OptionalHeader.SizeOfImage;
            const auto inside = [&](std::uintptr_t a_at) { return a_at >= image + 8 && a_at < image + size - 0x40; };
            const auto locator = inside(a_vtable) ? *reinterpret_cast<const std::uintptr_t*>(a_vtable - 8) : 0;
            if (!inside(locator)) {
                return false;
            }
            const auto type = image + *reinterpret_cast<const std::uint32_t*>(locator + 0xC);
            return inside(type) && std::string_view(reinterpret_cast<const char*>(type + 0x10), 17) == ".?AVRaceSexMenu@@";
        }
    }

    bool Hidden(RE::TESRace* a_race)
    {
        return a_race && !a_race->data.flags.any(RE::RACE_DATA::Flag::kPlayable, RE::RACE_DATA::Flag::kChild) &&
               a_race->data.flags.all(RE::RACE_DATA::Flag::kFaceGenHead);
    }

    bool Custom(RE::TESRace* a_race)
    {
        if (!Hidden(a_race)) {
            return false;
        }
        const auto file = a_race->GetFile(0);
        return file && !file->GetFilename().empty() && !OfTheGame(file);
    }

    bool OfTheGame(const RE::TESFile* a_file)
    {
        const auto name = a_file ? a_file->GetFilename() : std::string_view();
        return std::ranges::any_of(std::array{ "Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm" },
                                    [&](const char* a_n) { return name.size() == std::strlen(a_n) && _strnicmp(name.data(), a_n, name.size()) == 0; });
    }

    bool HumanHead(RE::TESRace* a_race, bool a_female)
    {
        if (!Custom(a_race)) {
            return false;
        }
        const auto face = a_race->faceRelatedData[a_female ? RE::SEX::kFemale : RE::SEX::kMale];
        if (!face || !face->headParts) {
            return false;
        }
        return std::ranges::any_of(*face->headParts, [a_female](RE::BGSHeadPart* a_part) {
            const char* tri = a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kEyes ?
                                  a_part->morphs[RE::BGSHeadPart::MorphIndices::kChargenMorph].GetModel() :
                                  nullptr;
            return tri && _stricmp(tri, a_female ? "Actors\\Character\\Character Assets\\EyesFemaleChargen.tri" :
                                                   "Actors\\Character\\Character Assets\\EyesMaleCharGen.tri") == 0;
        });
    }

    bool NordPartFor(RE::BGSHeadPart* a_part, RE::TESRace* a_race)
    {
        using T = RE::BGSHeadPart::HeadPartType;
        using Flag = RE::BGSHeadPart::Flag;
        const auto type = a_part ? a_part->type.get() : T::kMisc;
        if ((type != T::kEyes && type != T::kEyebrows && type != T::kFacialHair && type != T::kScar) || a_part->IsExtraPart() || !a_part->flags.all(Flag::kPlayable) ||
            !a_part->validRaces) {
            return false;
        }
        const bool male = a_part->flags.all(Flag::kMale), female = a_part->flags.all(Flag::kFemale);  // neither (Skyrim's 'no gash'): for both
        const bool fits = ((male || !female) && HumanHead(a_race, false)) || ((female || !male) && HumanHead(a_race, true));
        const auto nord = fits ? RE::TESForm::LookupByID<RE::TESRace>(kNordRace) : nullptr;
        return nord && a_part->validRaces->HasForm(nord);
    }

    bool StrayPart(RE::BGSHeadPart* a_part, RE::TESRace* a_race)
    {
        using T = RE::BGSHeadPart::HeadPartType;
        const auto file = a_part ? a_part->GetFile(0) : nullptr;
        if (!file || !a_race || a_part->type.get() == T::kHair || file == a_race->GetFile(0) || OfTheGame(file)) {
            return false;
        }
        const auto defaults = [](RE::TESRace* a_r, const auto& a_do) {
            for (const auto sex : { RE::SEX::kMale, RE::SEX::kFemale }) {
                const auto face = a_r->faceRelatedData[sex];
                for (std::uint32_t i = 0; face && face->headParts && i < face->headParts->size(); ++i) {
                    if (const auto part = (*face->headParts)[i]) {
                        a_do(part);
                    }
                }
            }
        };
        // Default parts of a race of their own mod whose list leaves that race out
        static const auto astray = [&]() {
            std::set<RE::BGSHeadPart*> out;
            for (auto race : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRace>()) {
                if (race && !OfTheGame(race->GetFile(0))) {
                    defaults(race, [&](RE::BGSHeadPart* a_p) {
                        if (a_p->GetFile(0) == race->GetFile(0) && a_p->validRaces && !a_p->validRaces->HasForm(race)) {
                            out.insert(a_p);
                        }
                    });
                }
            }
            return out;
        }();
        const char* mesh = a_part->GetModel();
        const bool  theirs = std::ranges::any_of(astray, [&](RE::BGSHeadPart* a_own) {
            const char* ownMesh = a_own->GetModel();
            return a_own == a_part || (a_own->GetFile(0) == file && a_own->type == a_part->type && mesh && *mesh && ownMesh && _stricmp(mesh, ownMesh) == 0);
        });
        bool own = false;  // a_race has it by itself
        if (theirs) {
            defaults(a_race, [&](RE::BGSHeadPart* a_p) { own = own || a_p == a_part; });
        }
        return theirs && !own;
    }

    bool OneHead(RE::TESRace* a_race)
    {
        if (!a_race || OfTheGame(a_race->GetFile(0))) {
            return false;
        }
        const auto head = [a_race](RE::SEX a_sex) -> RE::BGSHeadPart* {
            const auto face = a_race->faceRelatedData[a_sex];
            for (std::uint32_t i = 0; face && face->headParts && i < face->headParts->size(); ++i) {
                if (const auto part = (*face->headParts)[i]; part && part->type.get() == RE::BGSHeadPart::HeadPartType::kFace) {
                    return part;
                }
            }
            return nullptr;
        };
        const auto men = head(RE::SEX::kMale);
        return men && men == head(RE::SEX::kFemale);
    }

    bool NoHairsFor(RE::TESRace* a_race)
    {
        constexpr int kFew = 20;
        if (!a_race || OfTheGame(a_race->GetFile(0))) {
            return false;
        }
        static std::unordered_map<RE::TESRace*, bool> known;
        const auto [it, fresh] = known.try_emplace(a_race, false);
        if (fresh) {
            int count = 0;
            for (auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                if (part && part->type.get() == RE::BGSHeadPart::HeadPartType::kHair && !part->IsExtraPart() && part->flags.all(RE::BGSHeadPart::Flag::kPlayable) &&
                    (!part->validRaces || part->validRaces->HasForm(a_race))) {
                    ++count;
                }
            }
            it->second = count < kFew;
            if (it->second) {
                logger::info("RaceList: only {} hair(s) are made for {} - the Hair slider lists all hairs for the player too", count, a_race->GetFormEditorID());
            }
        }
        return it->second;
    }

    bool ForgottenPartOf(RE::BGSHeadPart* a_part, RE::TESRace* a_race)
    {
        using T = RE::BGSHeadPart::HeadPartType;
        const auto leftOut = [a_race](RE::BGSHeadPart* a_p) { return a_p->validRaces && !a_p->validRaces->HasForm(a_race); };
        if (!a_part || !a_race || a_part->IsExtraPart() || !a_part->flags.all(RE::BGSHeadPart::Flag::kPlayable) || !leftOut(a_part) ||
            OfTheGame(a_race->GetFile(0))) {
            return false;
        }
        // The race's default parts that leave it out: parts of the same mod with the same mesh (the other eye colours) belong to it too
        static std::unordered_map<RE::TESRace*, std::vector<RE::BGSHeadPart*>> known;
        const auto [it, fresh] = known.try_emplace(a_race);
        if (fresh) {
            for (const auto sex : { RE::SEX::kMale, RE::SEX::kFemale }) {
                const auto face = a_race->faceRelatedData[sex];
                for (std::uint32_t i = 0; face && face->headParts && i < face->headParts->size(); ++i) {
                    if (const auto part = (*face->headParts)[i]; part && leftOut(part)) {
                        it->second.push_back(part);
                    }
                }
            }
            if (!it->second.empty()) {
                logger::info("RaceList: {} is left out of the race list of {} of its own head part(s) ({}...) - they and their like count as made for it",
                    a_race->GetFormEditorID(), it->second.size(), it->second.front()->GetFormEditorID());
            }
        }
        const char* mesh = a_part->GetModel();
        return std::ranges::any_of(it->second, [&](RE::BGSHeadPart* a_own) {
            if (a_own == a_part) {
                return true;
            }
            if (a_own->GetFile(0) != a_part->GetFile(0)) {
                return false;
            }
            const char* ownMesh = a_own->GetModel();
            return a_part->type.get() == T::kHair ? a_part->GetFile(0) == a_race->GetFile(0) :
                                                    a_own->type == a_part->type && mesh && *mesh && ownMesh && _stricmp(mesh, ownMesh) == 0;
        });
    }

    bool Add(RE::TESRace* a_race)
    {
        auto ui = RE::UI::GetSingleton();
        auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        auto movie = menu ? menu->uiMovie.get() : nullptr;
        if (!movie || !Hidden(a_race)) {
            return false;
        }
        const auto races = reinterpret_cast<RE::BSTArray<Row>*>(reinterpret_cast<std::uintptr_t>(menu.get()) + kRacesOffset);
        for (int sex = 0; sex < 2; ++sex) {
            if (std::ranges::none_of(races[sex], [a_race](const Row& a_r) { return a_r.race == a_race; })) {
                races[sex].push_back(Row{ a_race });
            }
        }
        // The panel drops its race entries and takes the whole list again: name, description, marked
        std::vector<std::string> texts;
        for (const auto& row : races[0]) {
            RE::BSString about;
            if (row.race) {
                row.race->GetDescription(about, row.race);
            }
            const char* name = row.race ? row.race->GetFullName() : nullptr;
            texts.push_back(Hidden(row.race) ? NameOf(row.race) : name ? name : "");
            texts.push_back(about.c_str() ? about.c_str() : "");
        }
        std::vector<RE::GFxValue> args;
        args.emplace_back("SetRaceList");
        for (std::size_t i = 0; i + 1 < texts.size(); i += 2) {
            args.emplace_back(texts[i].c_str());
            args.emplace_back(texts[i + 1].c_str());
            args.emplace_back(0.0);
        }
        const bool sent = movie->Invoke("call", nullptr, args.data(), static_cast<std::uint32_t>(args.size()));
        logger::info("RaceList: {} added to the Race tab ({} races){}", a_race->GetFormEditorID() ? a_race->GetFormEditorID() : "?", races[0].size(),
            sent ? "" : " - the panel did not take the list");
        return true;
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> table{ RE::VTABLE_RaceSexMenu[0] };
        if (!IsMenuTable(table.address())) {
            logger::warn("RaceList: RaceMenu's menu not found in this game version - hidden races stay out of the Race tab");
            return;
        }
        PostCreate::Original = table.write_vfunc(2, PostCreate::Thunk);
        logger::info("RaceList: hidden races are listed in the Race tab while RaceMenu is open on one");
    }
}
