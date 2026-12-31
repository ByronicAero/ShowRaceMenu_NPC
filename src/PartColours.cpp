// PartColours - see PartColours.h.

#include "PartColours.h"

#include "PlainHair.h"
#include "RealMenu.h"
#include "RealMenu/Internal.h"
#include "TextUtil.h"
#include "Upkeep.h"

#include <map>
#include <mutex>
#include <thread>

namespace PartColours
{
    namespace
    {
        std::mutex                              g_lock;
        std::unordered_map<RE::FormID, Colours> g_colours;  // NPC record -> its own colours

        // A mesh coloured here. Main thread.
        struct Painted
        {
            const RE::BSShaderMaterial*  material = nullptr;  // the one made here (compared only: else it is another mesh by now)
            RE::NiColor                  before;              // the tint it had
            std::optional<std::uint32_t> hair;                // the hair colour then
            RE::NiPointer<RE::NiSourceTexture> texture;       // its own texture
            RE::NiPointer<RE::NiSourceTexture> bright;        // the bright copy put on instead
        };
        std::unordered_map<const RE::BSGeometry*, Painted> g_painted;  // compared only, never used
        std::unordered_set<RE::FormID>                     g_touched;  // actors with such meshes
        std::atomic<DWORD>                                 g_mainThread{ 0 };  // the one SKSE runs tasks on, noted by them (not the one that tells of the loaded data)
        thread_local bool                                  g_inBuild = false;  // OnlyReadyTextures
        std::recursive_mutex                               g_working;          // guards g_painted, g_touched and PlainHair's own

        // The hair colour on a_npc's record.
        std::optional<std::uint32_t> HairOf(RE::TESNPC* a_npc)
        {
            const auto form = a_npc->headRelatedData ? a_npc->headRelatedData->hairColor : nullptr;
            return form ? std::optional(static_cast<std::uint32_t>(form->color.red) << 16 | static_cast<std::uint32_t>(form->color.green) << 8 | form->color.blue) :
                          std::nullopt;
        }

        // A colour as a hair mesh shows it: twice as bright.
        RE::NiColor Tint(std::uint32_t a_rgb)
        {
            const auto part = [a_rgb](int a_shift) { return static_cast<float>((a_rgb >> a_shift) & 0xFF) / 255.0f * 2.0f; };
            return { part(16), part(8), part(0) };
        }

        bool Same(const RE::NiColor& a_l, const RE::NiColor& a_r)
        {
            return std::abs(a_l.red - a_r.red) < 0.002f && std::abs(a_l.green - a_r.green) < 0.002f && std::abs(a_l.blue - a_r.blue) < 0.002f;
        }

        // The names of a_npc's beard and eyebrow meshes (= editor IDs of the parts, what they bring included) with their colour.
        std::map<std::string, Colour> Meshes(RE::TESNPC* a_npc, const Colours& a_colours)
        {
            using Type = RE::BGSHeadPart::HeadPartType;
            std::map<std::string, Colour> out;
            for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                const auto part = a_npc->headParts[i];
                if (!part || part->IsExtraPart()) {
                    continue;
                }
                const bool brows = part->type.get() == Type::kEyebrows;
                if (!brows && !IsFacialHair(part)) {
                    continue;
                }
                const auto add = [&](RE::BGSHeadPart* a_part) {
                    if (a_part && !a_part->formEditorID.empty()) {
                        out[a_part->formEditorID.c_str()] = brows ? a_colours.brows : a_colours.beard;
                    }
                };
                add(part);
                for (auto extra : part->extraParts) {
                    add(extra);
                }
            }
            return out;
        }

        // The meshes that belong to a_npc's hair: what its hair parts bring.
        std::set<std::string> HairMeshes(RE::TESNPC* a_npc)
        {
            std::set<std::string> out;
            for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                const auto part = a_npc->headParts[i];
                if (!part || part->type.get() != RE::BGSHeadPart::HeadPartType::kHair) {
                    continue;
                }
                for (const auto extra : part->extraParts) {
                    if (extra && !extra->formEditorID.empty()) {
                        out.emplace(extra->formEditorID.c_str());
                    }
                }
            }
            return out;
        }

        // Main thread: is a mesh of that name a facial hair (false) or eyebrow (true) part? None: neither. For meshes on the head whose part is
        // not on the record: with a ruff of the bird races, which brings a second facial hair part, RaceMenu leaves only that one on it.
        std::optional<bool> KindByName(const char* a_name)
        {
            static const auto kinds = []() {
                std::unordered_map<std::string, bool> out;
                for (const auto part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                    const bool brows = part && part->type.get() == RE::BGSHeadPart::HeadPartType::kEyebrows;
                    if (part && !part->formEditorID.empty() && (brows || IsFacialHair(part))) {
                        out.emplace(part->formEditorID.c_str(), brows);
                    }
                }
                return out;
            }();
            const auto it = kinds.find(a_name);
            return it != kinds.end() ? std::optional(it->second) : std::nullopt;
        }

        // The names of a_npc's eyebrow meshes.
        std::set<std::string> BrowMeshes(RE::TESNPC* a_npc)
        {
            std::set<std::string> out;
            for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                const auto part = a_npc->headParts[i];
                if (part && !part->IsExtraPart() && part->type.get() == RE::BGSHeadPart::HeadPartType::kEyebrows && !part->formEditorID.empty()) {
                    out.emplace(part->formEditorID.c_str());
                }
            }
            return out;
        }
    }

    bool IsFacialHair(RE::BGSHeadPart* a_part)
    {
        if (!a_part || a_part->type.get() != RE::BGSHeadPart::HeadPartType::kFacialHair) {
            return false;
        }
        const std::string id = a_part->formEditorID.c_str() ? a_part->formEditorID.c_str() : "";
        const std::string mesh = a_part->GetModel() ? a_part->GetModel() : "";
        return std::ranges::none_of(std::array{ "ear", "ears" }, [&](const char* a_word) { return util::NamesWord(id, a_word) || util::NamesWord(mesh, a_word); });
    }

    Colours Of(RE::TESNPC* a_npc)
    {
        std::lock_guard lock(g_lock);
        const auto      it = a_npc ? g_colours.find(a_npc->GetFormID()) : g_colours.end();
        return it != g_colours.end() ? it->second : Colours{};
    }

    void Put(RE::TESNPC* a_npc, const Colours& a_colours)
    {
        if (!a_npc || Of(a_npc) == a_colours) {
            return;
        }
        std::lock_guard lock(g_lock);
        if (a_colours.any()) {
            g_colours[a_npc->GetFormID()] = a_colours;
        } else {
            g_colours.erase(a_npc->GetFormID());
        }
    }

    void Forget()
    {
        std::lock_guard lock(g_lock);
        g_colours.clear();
    }

    bool OnlyReadyTextures() { return g_inBuild; }

    std::recursive_mutex& Working() { return g_working; }

    bool Paints(RE::BSGeometry* a_geo)
    {
        const std::lock_guard lock(g_working);
        const auto it = g_painted.find(a_geo);
        const auto prop = it != g_painted.end() ? a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
        const auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        return shader && shader->material == it->second.material;
    }

    void Follow(RE::Actor* a_actor)
    {
        const std::unique_lock working(g_working, std::try_to_lock);
        if (!working) {
            return;
        }
        const auto base = a_actor && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
        const auto colours = Of(base);
        // An NPC's eyebrows are to follow a picked hair colour, also those whose texture is too dark to show one by itself
        const bool browsFollow = base && !a_actor->IsPlayerRef() && !colours.brows && RealMenu::HairColourPicked(base);
        if (!base || (!colours.any() && !browsFollow && !g_touched.contains(a_actor->GetFormID()))) {
            return;
        }
        const auto node = a_actor->GetFaceNode();
        if (!node) {
            return;
        }
        using Hair = RE::BSLightingShaderMaterialHairTint;
        const auto hair = HairOf(base);
        auto       meshes = Meshes(base, colours);
        const auto ofHair = HairMeshes(base);
        const auto brows = browsFollow ? BrowMeshes(base) : std::set<std::string>{};
        bool       painted = false;
        RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
            auto mesh = a_geo->name.c_str() ? meshes.find(a_geo->name.c_str()) : meshes.end();
            if (mesh == meshes.end() && a_geo->name.c_str() && !ofHair.contains(a_geo->name.c_str())) {
                if (const auto isBrows = KindByName(a_geo->name.c_str())) {
                    mesh = meshes.emplace(a_geo->name.c_str(), *isBrows ? colours.brows : colours.beard).first;
                }
            }
            const auto it = g_painted.find(a_geo);
            if (mesh == meshes.end() && it == g_painted.end()) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
            auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
            auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!mat || mat->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint || PlainHair::Paints(a_geo)) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const bool ours = it != g_painted.end() && it->second.material == mat;
            // A look puts the NPC's own texture on after the colour: the one on it now is its own unless it is the bright copy
            if (ours && mat->diffuseTexture != it->second.bright) {
                it->second.texture = mat->diffuseTexture;
                it->second.bright = nullptr;
            }
            auto own = mesh != meshes.end() ? mesh->second : Colour{};
            if (!own && hair && brows.contains(a_geo->name.c_str()) && RealMenu::TintableTexture(ours ? it->second.texture.get() : mat->diffuseTexture.get())) {
                own = hair;
                static std::unordered_set<RE::FormID> told;
                if (told.insert(a_actor->GetFormID()).second) {
                    logger::info("PartColours: {} [{:08X}] - its eyebrows' texture is too dark to follow the picked hair colour, a bright copy does (logged once)",
                        a_actor->GetDisplayFullName(), a_actor->GetFormID());
                }
            }
            if (!own) {
                if (ours) {  // the hair's colour again
                    // A picked hair colour, not the tint from before: a part just changed had the colour of the hair before then
                    const bool picked = hair && (hair != it->second.hair || a_actor->IsPlayerRef() || RealMenu::HairColourPicked(base));
                    static_cast<Hair*>(mat)->tintColor = picked ? Tint(*hair) : it->second.before;
                    mat->diffuseTexture = it->second.texture;
                    g_painted.erase(it);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            painted = true;
            const auto want = Tint(*own);
            if (ours) {
                if (!Same(static_cast<Hair*>(mat)->tintColor, want)) {
                    static_cast<Hair*>(mat)->tintColor = want;
                }
                if (!it->second.bright) {  // black lashes: once their bright copy is there
                    if (auto bright = RealMenu::TintableTexture(it->second.texture.get())) {
                        mat->diffuseTexture = bright;
                        it->second.bright = bright;
                    }
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            // another actor with this mesh and hair colour can share its material: this one gets its own
            auto temp = RE::BSLightingShaderMaterialBase::CreateMaterial<Hair>();
            if (!temp) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto before = static_cast<Hair*>(mat)->tintColor;
            temp->CopyMembers(mat);
            temp->tintColor = want;
            shader->SetMaterial(temp, true);  // the shader keeps its own copy
            temp->~Hair();
            RE::free(temp);
            shader->SetFlags(RE::BSShaderProperty::EShaderPropertyFlag8::kHairTint, true);
            shader->SetupGeometry(a_geo);
            shader->FinishSetupGeometry(a_geo);
            if (g_painted.size() > 500) {
                g_painted.clear();  // meshes long gone; one still shown is taken up again
            }
            const auto made = static_cast<RE::BSLightingShaderMaterialBase*>(shader->material);
            auto&      entry = g_painted[a_geo] = { made, before, hair, made->diffuseTexture, nullptr };
            if (auto bright = RealMenu::TintableTexture(entry.texture.get())) {  // made already for the head before
                made->diffuseTexture = bright;
                entry.bright = bright;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (painted) {
            g_touched.insert(a_actor->GetFormID());
            static std::unordered_map<RE::FormID, std::pair<bool, bool>> logged;  // not for each step of a slider
            const std::pair own(colours.beard.has_value(), colours.brows.has_value());
            if (auto& last = logged[a_actor->GetFormID()]; last != own) {
                last = own;
                logger::info("PartColours: {} [{:08X}] - beard {}, eyebrows {} (- = the hair's colour)", a_actor->GetDisplayFullName(), a_actor->GetFormID(),
                    Text(colours.beard), Text(colours.brows));
            }
        } else {
            g_touched.erase(a_actor->GetFormID());
        }
    }

    void Now(RE::Actor* a_actor)
    {
        if (!a_actor || !g_mainThread) {
            return;
        }
        // hair, lashes and eyebrows without a hair's shader too: a new head showed them as their mod made them for a frame or two
        const auto both = [](RE::Actor* a_of) {
            Follow(a_of);
            PlainHair::Now(a_of);
        };
        if (a_actor->IsPlayerRef() || GetCurrentThreadId() == g_mainThread) {  // an NPC needs the kept looks, which only the main thread may read
            g_inBuild = true;
            both(a_actor);
            g_inBuild = false;
        }
        SKSE::GetTaskInterface()->AddTask([handle = a_actor->GetHandle(), both]() { both(handle.get().get()); });  // with new bright copies
    }

    void Start()
    {
        std::thread([told = GetCurrentThreadId()]() {
            auto waiting = std::make_shared<std::atomic<bool>>(false);
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (!waiting->exchange(true)) {  // never more than one in the queue
                    SKSE::GetTaskInterface()->AddTask([waiting, told]() {
                        *waiting = false;
                        if (const auto thread = GetCurrentThreadId(); g_mainThread.exchange(thread) == 0) {
                            logger::info("PartColours: tasks run on thread {}, the loaded data was told on {}", thread, told);
                        }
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
