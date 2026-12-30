// PlainHair - see PlainHair.h.

#include "PlainHair.h"

#include "PartColours.h"
#include "RealMenu/Internal.h"
#include "Upkeep.h"

namespace PlainHair
{
    namespace
    {
        // A mesh changed here.
        struct Changed
        {
            const RE::BSShaderMaterial* material = nullptr;  // the one made for it
            bool                        brows = false;
        };
        std::unordered_map<const RE::BSGeometry*, Changed> g_changed;  // main thread; compared only, never used
        std::unordered_set<RE::FormID>                     g_touched;  // actors with such a mesh

        // The names of a_npc's hair or eyebrow meshes (= editor IDs): its record's, else its race's. Not what they bring (ribbons, earrings).
        std::vector<std::string> Names(RE::TESNPC* a_npc, RE::BGSHeadPart::HeadPartType a_type)
        {
            std::vector<std::string> out;
            const auto               add = [&out, a_type](RE::BGSHeadPart* a_part) {
                if (a_part && a_part->type.get() == a_type && !a_part->IsExtraPart() && !a_part->formEditorID.empty()) {
                    out.emplace_back(a_part->formEditorID.c_str());
                }
            };
            for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                add(a_npc->headParts[i]);
            }
            const auto face = out.empty() && a_npc->race ? a_npc->race->faceRelatedData[a_npc->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
            if (face && face->headParts) {
                for (auto part : *face->headParts) {
                    add(part);
                }
            }
            return out;
        }

        std::map<std::string, std::uint32_t> g_given;  // main thread: race + sex -> the hair colour it gave the player

        // The hair colour the player got with its race and sex, not picked: the first one seen on it. The game gives the race's own one or that
        // of one of the race's presets; any other one came with a look put on, so it is a picked one.
        std::uint32_t GivenColour(RE::Actor* a_player, RE::TESNPC* a_base, std::uint32_t a_now)
        {
            const auto race = a_player->GetRace();
            const auto [it, fresh] = g_given.try_emplace(std::format("{}\t{}", RealMenu::FormKey(race), a_base->IsFemale() ? 1 : 0), a_now);
            if (fresh) {
                const auto own = RealMenu::RaceHairColor(a_player).value_or(a_now);
                const auto face = race ? race->faceRelatedData[a_base->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
                bool       given = own == a_now;
                if (face && face->presetNPCs) {
                    for (const auto preset : *face->presetNPCs) {
                        const auto colour = preset && preset != a_base && preset->headRelatedData ? preset->headRelatedData->hairColor : nullptr;
                        given |= colour && (static_cast<std::uint32_t>(colour->color.red) << 16 | static_cast<std::uint32_t>(colour->color.green) << 8 | colour->color.blue) == a_now;
                    }
                }
                it->second = given ? a_now : own;
                logger::info("PlainHair: your character - hair colour {:06X} came with {}{}", it->second, race && race->GetFormEditorID() ? race->GetFormEditorID() : "?",
                    given ? "" : std::format(", {:06X} is a picked one", a_now));
            }
            return it->second;
        }

        // Main thread: a_actor's plain hair and eyebrows in the colour picked for them, or as its mod made it.
        void Follow(RE::Actor* a_actor)
        {
            const auto base = a_actor && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
            const auto form = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
            if (!form) {
                return;
            }
            const auto now = static_cast<std::uint32_t>(form->color.red) << 16 | static_cast<std::uint32_t>(form->color.green) << 8 | form->color.blue;
            const bool hairPicked = a_actor->IsPlayerRef() ? GivenColour(a_actor, base, now) != now : RealMenu::HairColourPicked(base);
            const auto ownBrows = PartColours::Of(base).brows;
            if (!hairPicked && !ownBrows && !g_touched.contains(a_actor->GetFormID())) {
                return;
            }
            const auto node = a_actor->GetFaceNode();
            const auto hairs = node ? Names(base, RE::BGSHeadPart::HeadPartType::kHair) : std::vector<std::string>{};
            const auto brows = node ? Names(base, RE::BGSHeadPart::HeadPartType::kEyebrows) : std::vector<std::string>{};
            if (hairs.empty() && brows.empty()) {
                return;
            }
            using Hair = RE::BSLightingShaderMaterialHairTint;
            using Feature = RE::BSShaderMaterial::Feature;
            using Flag8 = RE::BSShaderProperty::EShaderPropertyFlag8;
            // a hair mesh shows a hair colour twice as bright
            const auto twice = [](std::uint32_t a_rgb) {
                return RE::NiColor(((a_rgb >> 16) & 0xFF) / 127.5f, ((a_rgb >> 8) & 0xFF) / 127.5f, (a_rgb & 0xFF) / 127.5f);
            };
            const auto hairColour = static_cast<std::uint32_t>(form->color.red) << 16 | static_cast<std::uint32_t>(form->color.green) << 8 | form->color.blue;
            // Eyebrows go with the hair's colour only where the hair is such a one too (one set, as Frieren's). Erin's are plain on purpose
            bool hairPlain = false;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                if (std::ranges::find(hairs, std::string_view(a_geo->name.c_str() ? a_geo->name.c_str() : "")) != hairs.end()) {
                    auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                    auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                    hairPlain |= Paints(a_geo) || (shader && shader->material && shader->material->GetFeature() == Feature::kDefault);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                const std::string_view name = a_geo->name.c_str() ? a_geo->name.c_str() : "";
                const bool             isBrows = std::ranges::find(brows, name) != brows.end();
                if (!isBrows && std::ranges::find(hairs, name) == hairs.end()) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const bool picked = isBrows ? ownBrows.has_value() || (hairPicked && hairPlain) : hairPicked;
                const auto colour = isBrows && ownBrows ? *ownBrows : hairColour;
                const auto want = twice(colour);
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                if (!mat) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (const auto it = g_changed.find(a_geo); it != g_changed.end() && it->second.material == mat) {
                    static_cast<Hair*>(mat)->tintColor = want;
                    shader->SetFlags(Flag8::kHairTint, picked);  // without it the tint is not drawn
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (!picked || mat->GetFeature() != Feature::kDefault) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto temp = RE::BSLightingShaderMaterialBase::CreateMaterial<Hair>();
                if (!temp) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                // The plain material's own copy function (entry 2): the one of a hair would read a tint the plain one does not have
                using Copy = void(RE::BSShaderMaterial*, RE::BSShaderMaterial*);
                (*reinterpret_cast<Copy***>(mat))[2](temp, mat);
                temp->tintColor = want;
                shader->SetMaterial(temp, true);  // the shader keeps its own copy
                temp->~Hair();
                RE::free(temp);
                shader->SetFlags(Flag8::kHairTint, true);
                shader->SetupGeometry(a_geo);
                shader->FinishSetupGeometry(a_geo);
                if (g_changed.size() > 500) {
                    g_changed.clear();  // meshes long gone
                }
                g_changed[a_geo] = { shader->material, isBrows };
                g_touched.insert(a_actor->GetFormID());
                static std::set<std::pair<RE::FormID, std::string>> logged;  // once per actor and mesh
                if (logged.emplace(a_actor->GetFormID(), name).second) {
                    logger::info("PlainHair: {} [{:08X}] - '{}' takes no hair colour by itself, it shows the picked {:06X} now",
                        a_actor->GetDisplayFullName(), a_actor->GetFormID(), name, colour);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }
    }

    bool Paints(RE::BSGeometry* a_geo)
    {
        const auto it = g_changed.find(a_geo);
        const auto prop = it != g_changed.end() ? a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
        const auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        return shader && shader->material == it->second.material;
    }

    bool PaintsBrows(RE::BSGeometry* a_geo) { return Paints(a_geo) && g_changed.at(a_geo).brows; }

    std::string ForSave()
    {
        std::string out;
        for (const auto& [key, colour] : g_given) {
            out += std::format("{}\t{:06X}\n", key, colour);
        }
        return out;
    }

    void FromSave(const std::string& a_text)
    {
        g_given.clear();
        std::istringstream in(a_text);
        for (std::string line; std::getline(in, line);) {
            const auto    tab = line.rfind('\t');
            std::uint32_t colour = 0;
            if (tab != std::string::npos && std::from_chars(line.data() + tab + 1, line.data() + line.size(), colour, 16).ec == std::errc()) {
                g_given[line.substr(0, tab)] = colour;
            }
        }
    }

    void Start()
    {
        std::thread([]() {
            auto waiting = std::make_shared<std::atomic<bool>>(false);
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (!waiting->exchange(true)) {  // never more than one in the queue
                    SKSE::GetTaskInterface()->AddTask([waiting]() {
                        *waiting = false;
                        const Upkeep::Run run;
                        Follow(RE::PlayerCharacter::GetSingleton());
                        if (const auto lists = RE::ProcessLists::GetSingleton()) {
                            for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
                                for (auto& handle : *handles) {
                                    Follow(handle.get().get());
                                }
                            }
                        }
                    });
                }
            }
        }).detach();
    }
}
