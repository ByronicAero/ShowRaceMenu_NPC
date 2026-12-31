// PlainHair - see PlainHair.h.

#include "PlainHair.h"

#include "PartColours.h"
#include "RealMenu/Internal.h"
#include "TextUtil.h"
#include "Upkeep.h"

namespace PlainHair
{
    namespace
    {
        using Material = RE::BSLightingShaderMaterialBase;

        // A material made here, let go like the game's own.
        struct LetGo
        {
            void operator()(Material* a_material) const
            {
                a_material->~Material();
                RE::free(a_material);
            }
        };

        // A mesh changed here.
        struct Changed
        {
            const RE::BSShaderMaterial*        material = nullptr;  // the one made for it
            bool                               brows = false;
            bool                               special = false;  // it had the skin's shader or a shiny one
            std::unique_ptr<Material, LetGo>   before;           // a copy of the one it had
            decltype(RE::BSShaderProperty::flags) flags;         // and its flags
            RE::NiPointer<RE::NiSourceTexture> bright;           // facial hair: the bright copy of a dark texture, once it is there
        };
        std::unordered_map<const RE::BSGeometry*, Changed> g_changed;  // guarded by PartColours::Working; compared only, never used
        std::unordered_set<RE::FormID>                     g_touched;  // actors with such a mesh

        // The names of a_npc's hair or eyebrow meshes (= editor IDs): its record's, else its race's. Not what they bring (ribbons, earrings).
        std::vector<std::string> Names(RE::TESNPC* a_npc, RE::BGSHeadPart::HeadPartType a_type)
        {
            std::vector<std::string> out;
            const auto               add = [&out, a_type](RE::BGSHeadPart* a_part) {
                const auto id = a_part ? a_part->formEditorID.c_str() : nullptr;
                const auto mesh = a_part ? a_part->GetModel() : nullptr;
                // an Argonian's horns are in the slot of the hair, or of the facial hair: they stay as they are made
                const bool none = a_type != RE::BGSHeadPart::HeadPartType::kEyebrows && (util::NamesNoHair(id ? id : "") || util::NamesNoHair(mesh ? mesh : ""));
                if (a_part && a_part->type.get() == a_type && !a_part->IsExtraPart() && !a_part->formEditorID.empty() && !none) {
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

        // Main thread: a mesh of that name are Erin's eyebrows. Hers are plain on purpose, drawn in the colour they should have.
        bool ErinsBrows(std::string_view a_name)
        {
            static const auto names = []() {
                std::set<std::string, std::less<>> out;
                for (const auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                    const auto id = part ? part->formEditorID.c_str() : nullptr;
                    const auto mesh = part ? part->GetModel() : nullptr;
                    if (id && *id && part->type.get() == RE::BGSHeadPart::HeadPartType::kEyebrows && (util::NamesErin(id) || util::NamesErin(mesh ? mesh : ""))) {
                        out.emplace(id);
                    }
                }
                return out;
            }();
            return util::NamesErin(a_name) || names.contains(a_name);
        }

        RE::BSLightingShaderMaterialBase* MaterialOf(RE::BSGeometry* a_geo)
        {
            const auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
            const auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            return shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
        }

        // a_geo has the skin's shader (Loona's hair) or a shiny one (Mal0's), or had it before it was changed here. Its mod wanted that look: it
        // takes a colour only once the user has picked one for it.
        bool Special(RE::BSGeometry* a_geo)
        {
            using Feature = RE::BSShaderMaterial::Feature;
            const auto mat = MaterialOf(a_geo);
            const auto it = g_changed.find(a_geo);
            if (!mat || (it != g_changed.end() && it->second.material == mat)) {
                return mat && it->second.special;
            }
            return mat->GetFeature() == Feature::kFaceGenRGBTint || mat->GetFeature() == Feature::kEnvironmentMap;
        }

        // The meshes a_npc's hair part brings that are made like it: such a shader and the same texture (a hairline). Not its ribbons or fur.
        std::vector<std::string> SpecialPieces(RE::TESNPC* a_npc, RE::NiAVObject* a_node, const std::vector<std::string>& a_hairs)
        {
            std::vector<std::string>        out;
            const RE::NiSourceTexture*      texture = nullptr;
            std::map<std::string, const RE::NiSourceTexture*> skins;
            RE::BSVisit::TraverseScenegraphGeometries(a_node, [&](RE::BSGeometry* a_geo) {
                if (a_geo->name.c_str() && Special(a_geo)) {
                    const auto own = MaterialOf(a_geo)->diffuseTexture.get();
                    skins[a_geo->name.c_str()] = own;
                    if (std::ranges::find(a_hairs, std::string_view(a_geo->name.c_str())) != a_hairs.end()) {
                        texture = own;
                    }
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            for (std::int8_t i = 0; texture && a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                const auto part = a_npc->headParts[i];
                if (!part || part->type.get() != RE::BGSHeadPart::HeadPartType::kHair) {
                    continue;
                }
                for (const auto piece : part->extraParts) {
                    const auto it = piece && piece->formEditorID.c_str() ? skins.find(piece->formEditorID.c_str()) : skins.end();
                    if (it != skins.end() && it->second && (it->second == texture || _stricmp(it->second->name.c_str() ? it->second->name.c_str() : "", texture->name.c_str() ? texture->name.c_str() : "?") == 0)) {
                        out.push_back(it->first);
                    }
                }
            }
            return out;
        }

        // The colour of a_actor's skin, as its body meshes show it.
        RE::NiColor SkinColour(RE::Actor* a_actor)
        {
            std::optional<RE::NiColor> out;
            if (const auto root = a_actor->Get3D(false)) {
                RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geo) {
                    const auto mat = MaterialOf(a_geo);
                    if (!mat || mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    out = static_cast<RE::BSLightingShaderMaterialFacegenTint*>(mat)->tintColor;
                    return RE::BSVisit::BSVisitControl::kStop;
                });
            }
            return out.value_or(RE::NiColor(0.5f, 0.5f, 0.5f));
        }

        // Copies a_from into a_to with a_like's own copy function (entry 2).
        void Copy(Material* a_like, Material* a_to, Material* a_from)
        {
            using Function = void(RE::BSShaderMaterial*, RE::BSShaderMaterial*);
            (*reinterpret_cast<Function***>(a_like))[2](a_to, a_from);
        }

        void Use(RE::BSGeometry* a_geo, RE::BSLightingShaderProperty* a_shader, Material* a_material, decltype(RE::BSShaderProperty::flags) a_flags)
        {
            a_shader->SetMaterial(a_material, true);  // the shader keeps its own copy
            a_shader->flags = a_flags;
            a_shader->SetupGeometry(a_geo);
            a_shader->FinishSetupGeometry(a_geo);
        }

        // a_geo gets the material of a hair in a_colour, everything else as it was. None: it could not be made.
        std::optional<Changed> MakeHair(RE::BSGeometry* a_geo, RE::BSLightingShaderProperty* a_shader, const RE::NiColor& a_colour)
        {
            using Hair = RE::BSLightingShaderMaterialHairTint;
            using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
            const auto                             old = static_cast<Material*>(a_shader->material);
            const std::unique_ptr<Material, LetGo> hair(Material::CreateMaterial(RE::BSShaderMaterial::Feature::kHairTint));
            const std::unique_ptr<Material, LetGo> plain(Material::CreateMaterial(RE::BSShaderMaterial::Feature::kDefault));
            Changed                                out;
            out.before.reset(Material::CreateMaterial(old->GetFeature()));
            if (!hair || !plain || !out.before || out.before->GetFeature() != old->GetFeature()) {
                return std::nullopt;
            }
            Copy(old, out.before.get(), old);
            // Only what every material has: a shiny one's own values are longer than a hair's, and a hair's tint is not in a plain one
            Copy(plain.get(), hair.get(), old);
            static_cast<Hair*>(hair.get())->tintColor = a_colour;
            out.flags = a_shader->flags;
            auto flags = a_shader->flags;
            flags.reset(Flag::kFaceGenRGBTint, Flag::kEnvMap);
            flags.set(Flag::kHairTint);
            Use(a_geo, a_shader, hair.get(), flags);
            out.material = a_shader->material;
            return a_shader->material != old ? std::optional(std::move(out)) : std::nullopt;
        }

        // a_geo as its mod made it again, in the skin's colour of now if it had the skin's shader.
        void PutBack(RE::Actor* a_actor, RE::BSGeometry* a_geo, RE::BSLightingShaderProperty* a_shader, Changed& a_changed)
        {
            if (a_changed.before->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                static_cast<RE::BSLightingShaderMaterialFacegenTint*>(a_changed.before.get())->tintColor = SkinColour(a_actor);
            }
            Use(a_geo, a_shader, a_changed.before.get(), a_changed.flags);
        }

        std::map<std::string, std::uint32_t> g_given;  // guarded by PartColours::Working: race + sex -> the hair colour it gave the player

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

        // Main thread, the player's also where the game builds its head: a_actor's plain hair and eyebrows in the colour picked for them, or as its mod made it.
        void Follow(RE::Actor* a_actor)
        {
            const std::unique_lock working(PartColours::Working(), std::try_to_lock);
            if (!working) {
                return;
            }
            const auto base = a_actor && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
            const auto form = base && base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
            if (!form) {
                return;
            }
            const auto now = static_cast<std::uint32_t>(form->color.red) << 16 | static_cast<std::uint32_t>(form->color.green) << 8 | form->color.blue;
            const bool hairPicked = a_actor->IsPlayerRef() ? GivenColour(a_actor, base, now) != now : RealMenu::HairColourPicked(base);
            const auto ownBrows = PartColours::Of(base).brows;
            const bool skinHair = PartColours::Of(base).skinHair;
            const auto ownBeard = PartColours::Of(base).beard;
            if (!hairPicked && !ownBrows && !ownBeard && !skinHair && !g_touched.contains(a_actor->GetFormID())) {
                return;
            }
            const auto node = a_actor->GetFaceNode();
            const auto hairs = node ? Names(base, RE::BGSHeadPart::HeadPartType::kHair) : std::vector<std::string>{};
            const auto brows = node ? Names(base, RE::BGSHeadPart::HeadPartType::kEyebrows) : std::vector<std::string>{};
            const auto beards = node ? Names(base, RE::BGSHeadPart::HeadPartType::kFacialHair) : std::vector<std::string>{};
            const auto pieces = node && !hairs.empty() ? SpecialPieces(base, node, hairs) : std::vector<std::string>{};
            if (hairs.empty() && brows.empty() && beards.empty()) {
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
            // Eyebrows go with a picked hair colour, Erin's only where the hair is such a one too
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
                const bool isBeard = std::ranges::find(beards, name) != beards.end();
                if (!isBrows && !isBeard && std::ranges::find(hairs, name) == hairs.end() && std::ranges::find(pieces, name) == pieces.end()) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const bool special = Special(a_geo);
                const bool picked = isBeard ? ownBeard.has_value() :
                                    special ? (isBrows ? ownBrows.has_value() : skinHair) :
                                    isBrows ? ownBrows.has_value() || (hairPicked && (hairPlain || !ErinsBrows(name))) :
                                              hairPicked;
                const auto colour = isBeard && ownBeard ? *ownBeard : isBrows && ownBrows ? *ownBrows : hairColour;
                const auto want = twice(colour);
                auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                auto mat = shader ? static_cast<Material*>(shader->material) : nullptr;
                if (!mat) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                // Lashes are black mostly: a colour shows on a bright copy of the texture only, which is made in the background
                const auto brighten = [&](Changed& a_changed) {
                    if (isBeard && !a_changed.bright) {
                        if (auto bright = RealMenu::TintableTexture(a_changed.before->diffuseTexture.get())) {
                            static_cast<Material*>(shader->material)->diffuseTexture = bright;
                            a_changed.bright = bright;
                        }
                    }
                };
                if (const auto it = g_changed.find(a_geo); it != g_changed.end() && it->second.material == mat) {
                    if ((special || isBeard) && !picked) {
                        PutBack(a_actor, a_geo, shader, it->second);
                        g_changed.erase(it);
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    static_cast<Hair*>(mat)->tintColor = want;
                    shader->SetFlags(Flag8::kHairTint, picked);  // without it the tint is not drawn
                    brighten(it->second);
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                // facial hair: plain parts only
                if (!picked || (mat->GetFeature() != Feature::kDefault && (!special || isBeard))) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto changed = MakeHair(a_geo, shader, want);
                if (!changed) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                changed->brows = isBrows;
                changed->special = special;
                brighten(*changed);
                if (g_changed.size() > 500) {
                    g_changed.clear();  // meshes long gone
                }
                g_changed[a_geo] = std::move(*changed);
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
        const std::lock_guard lock(PartColours::Working());
        const auto it = g_changed.find(a_geo);
        const auto prop = it != g_changed.end() ? a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
        const auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        return shader && shader->material == it->second.material;
    }

    void Now(RE::Actor* a_actor) { Follow(a_actor); }

    bool SkinHairOn(RE::Actor* a_actor)
    {
        const std::lock_guard lock(PartColours::Working());
        const auto base = a_actor && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
        const auto node = base ? a_actor->GetFaceNode() : nullptr;
        const auto hairs = node ? Names(base, RE::BGSHeadPart::HeadPartType::kHair) : std::vector<std::string>{};
        bool       on = false;
        if (!hairs.empty()) {
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                on = a_geo->name.c_str() && std::ranges::find(hairs, std::string_view(a_geo->name.c_str())) != hairs.end() && Special(a_geo);
                return on ? RE::BSVisit::BSVisitControl::kStop : RE::BSVisit::BSVisitControl::kContinue;
            });
        }
        return on;
    }

    bool PaintsBrows(RE::BSGeometry* a_geo)
    {
        const std::lock_guard lock(PartColours::Working());
        return Paints(a_geo) && g_changed.at(a_geo).brows;
    }

    std::string ForSave()
    {
        const std::lock_guard lock(PartColours::Working());
        std::string           out;
        for (const auto& [key, colour] : g_given) {
            out += std::format("{}\t{:06X}\n", key, colour);
        }
        return out;
    }

    void FromSave(const std::string& a_text)
    {
        const std::lock_guard lock(PartColours::Working());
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
