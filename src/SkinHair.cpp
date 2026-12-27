// SkinHair - see SkinHair.h. The game puts each piece of the skin on the actor as a 3D node of its own; only that node is hidden,
// so a save, Reset NPC or this mod being off has nothing to undo. Every rebuild of the actor makes a new, visible node: the NPCs
// with such a skin are looked at ten times a second.

#include "SkinHair.h"

#include "Upkeep.h"

#include <set>

namespace SkinHair
{
    namespace
    {
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        using Hairs = std::vector<RE::BGSHeadPart*>;  // sorted

        constexpr auto kHairSlots = static_cast<std::uint32_t>(Slot::kHair) | static_cast<std::uint32_t>(Slot::kLongHair);

        // A piece on the hair slots and on nothing else.
        constexpr bool OnlyHair(std::uint32_t a_slots) { return a_slots != 0 && (a_slots & ~kHairSlots) == 0; }
        static_assert(OnlyHair(0x2) && OnlyHair(0x802) && !OnlyHair(0) && !OnlyHair(0x4) && !OnlyHair(0x6));

        // All main thread.
        std::unordered_map<RE::FormID, std::set<Hairs>>             g_owners;  // skin with hair -> the hair of the NPCs it is made for
        std::unordered_map<RE::FormID, std::unordered_set<const void*>> g_hidden;  // actor -> its nodes hidden here (compared only, never used)
        std::vector<RE::ActorHandle>                                g_near;    // loaded NPCs with such a skin
        std::unordered_map<RE::FormID, std::vector<std::uint32_t>>  g_ownColours;  // skin with hair -> hair colours its NPCs have by themselves

        // A hair mesh coloured here.
        struct Painted
        {
            const RE::BSShaderMaterial* material = nullptr;  // the one made here (compared only: else it is another mesh by now)
            RE::NiColor                 before;               // the mesh's own tint
            bool                        tinted = false;       // the mesh used its tint
        };
        std::unordered_map<const RE::BSGeometry*, Painted> g_painted;  // compared only, never used

        // A hair colour record as a hair mesh shows it: twice as bright.
        std::uint32_t Shown(const RE::Color& a_c)
        {
            const auto twice = [](std::uint8_t v) { return (std::min)(255u, v * 2u); };
            return twice(a_c.red) << 16 | twice(a_c.green) << 8 | twice(a_c.blue);
        }

        bool Alike(std::uint32_t a_l, std::uint32_t a_r)
        {
            for (int shift = 0; shift < 24; shift += 8) {
                if (std::abs(static_cast<int>((a_l >> shift) & 0xFF) - static_cast<int>((a_r >> shift) & 0xFF)) > 3) {
                    return false;
                }
            }
            return true;
        }

        // The skin a_actor wears: its record's, else its race's.
        RE::TESObjectARMO* SkinOf(RE::Actor* a_actor)
        {
            auto base = a_actor->GetActorBase();
            auto race = a_actor->GetRace();
            return base && base->skin ? base->skin : race ? race->skin : nullptr;
        }

        // a_addon is a hair piece of a_skin.
        bool IsHairPiece(RE::TESObjectARMO* a_skin, RE::TESObjectARMA* a_addon)
        {
            return a_skin && a_addon && OnlyHair(static_cast<std::uint32_t>(a_addon->GetSlotMask())) &&
                   std::find(a_skin->armorAddons.begin(), a_skin->armorAddons.end(), a_addon) != a_skin->armorAddons.end();
        }

        // The hair a_npc has: its record's, else its race's default. Pieces another part brings (hairlines) don't count.
        Hairs HairOf(RE::TESNPC* a_npc)
        {
            Hairs out;
            auto  add = [&out](RE::BGSHeadPart* a_part) {
                if (a_part && a_part->type.get() == RE::BGSHeadPart::HeadPartType::kHair && !a_part->IsExtraPart()) {
                    out.push_back(a_part);
                }
            };
            for (std::int8_t i = 0; a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                add(a_npc->headParts[i]);
            }
            auto face = out.empty() && a_npc->race ? a_npc->race->faceRelatedData[a_npc->IsFemale() ? RE::SEX::kFemale : RE::SEX::kMale] : nullptr;
            if (face && face->headParts) {
                for (auto part : *face->headParts) {
                    add(part);
                }
            }
            std::ranges::sort(out);
            out.erase(std::unique(out.begin(), out.end()), out.end());
            return out;
        }

        // The hair of a_npc's skin, if it has any: the NPCs it is made for. A copy of a skin (RaceSwitch) has the skin's form ID.
        const std::set<Hairs>* OwnersOf(RE::TESNPC* a_npc)
        {
            const auto it = a_npc && a_npc->skin ? g_owners.find(a_npc->skin->GetFormID()) : g_owners.end();
            return it != g_owners.end() ? &it->second : nullptr;
        }

        // a_actor's skin brings hair, its own skin or its race's (a follower's own race).
        bool HasSkinHair(RE::Actor* a_actor)
        {
            const auto skin = SkinOf(a_actor);
            return skin && g_owners.contains(skin->GetFormID());
        }

        // The hair of a_actor's skin in the hair colour picked for it. Its own colour: the mesh's own tint, as its mod made it.
        void Colour(RE::Actor* a_actor)
        {
            auto       base = a_actor && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
            const auto skin = base ? SkinOf(a_actor) : nullptr;
            if (!skin || !g_owners.contains(skin->GetFormID())) {
                return;
            }
            const auto& biped = a_actor->GetBiped2();
            if (!biped) {
                return;
            }
            const auto form = base->headRelatedData ? base->headRelatedData->hairColor : nullptr;
            const auto want = form ? Shown(form->color) : 0u;
            const auto own = g_ownColours.find(skin->GetFormID());
            const bool picked = form && (own == g_ownColours.end() || std::ranges::none_of(own->second, [want](auto a_c) { return Alike(a_c, want); }));
            const RE::NiColor colour(((want >> 16) & 0xFF) / 255.0f, ((want >> 8) & 0xFF) / 255.0f, (want & 0xFF) / 255.0f);
            int fresh = 0;
            for (std::size_t i = 0; i < RE::BIPED_OBJECTS::kEditorTotal; ++i) {
                const auto& piece = biped->objects[i];
                auto        node = piece.partClone.get();
                if (!node || !IsHairPiece(skin, piece.addon)) {
                    continue;
                }
                RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                    using Hair = RE::BSLightingShaderMaterialHairTint;
                    auto prop = a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get();
                    auto shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
                    auto mat = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                    if (!mat || mat->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto it = g_painted.find(a_geo);
                    using Flag8 = RE::BSShaderProperty::EShaderPropertyFlag8;
                    if (it != g_painted.end() && it->second.material == mat) {
                        static_cast<Hair*>(mat)->tintColor = picked ? colour : it->second.before;
                        shader->SetFlags(Flag8::kHairTint, picked || it->second.tinted);
                    } else if (picked) {
                        // every actor with this mesh shares its material: this one gets its own
                        auto temp = RE::BSLightingShaderMaterialBase::CreateMaterial<Hair>();
                        if (!temp) {
                            return RE::BSVisit::BSVisitControl::kContinue;
                        }
                        const auto before = static_cast<Hair*>(mat)->tintColor;
                        // A head part's hair gets this flag from the game; without it the renderer does not use the tint
                        const bool tinted = shader->flags.all(RE::BSShaderProperty::EShaderPropertyFlag::kHairTint);
                        shader->SetFlags(Flag8::kHairTint, true);
                        temp->CopyMembers(mat);
                        temp->tintColor = colour;
                        shader->SetMaterial(temp, true);  // the shader keeps its own copy
                        temp->~Hair();
                        RE::free(temp);
                        shader->SetupGeometry(a_geo);
                        shader->FinishSetupGeometry(a_geo);
                        if (g_painted.size() > 500) {
                            g_painted.clear();  // meshes long gone; one still shown is taken up again with the colour it has
                        }
                        g_painted[a_geo] = { shader->material, before, tinted };
                        ++fresh;
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            if (fresh > 0) {
                logger::info("SkinHair: {} [{:08X}] - the hair in its body skin {:08X} gets the picked hair colour {:06X} ({} mesh(es))", a_actor->GetDisplayFullName(),
                    a_actor->GetFormID(), skin->GetFormID(), want, fresh);
            }
        }

        // Every loaded NPC near the player with such a skin.
        void FindNear()
        {
            g_near.clear();
            auto lists = RE::ProcessLists::GetSingleton();
            if (!lists || g_owners.empty()) {
                return;
            }
            std::unordered_set<RE::FormID> seen;
            for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
                for (auto& handle : *handles) {
                    auto actor = handle.get();
                    if (actor && !actor->IsPlayerRef() && !actor->IsDeleted() && actor->Is3DLoaded() && HasSkinHair(actor.get())) {
                        g_near.push_back(handle);
                        seen.insert(actor->GetFormID());
                    }
                }
            }
            std::erase_if(g_hidden, [&seen](const auto& a_item) { return !seen.contains(a_item.first); });
        }
    }

    void NoteOwner(RE::TESNPC* a_npc)
    {
        auto skin = a_npc ? a_npc->skin : nullptr;
        if (skin && std::any_of(skin->armorAddons.begin(), skin->armorAddons.end(), [skin](auto* a_addon) { return IsHairPiece(skin, a_addon); })) {
            g_owners[skin->GetFormID()].insert(HairOf(a_npc));
            if (const auto form = a_npc->headRelatedData ? a_npc->headRelatedData->hairColor : nullptr) {
                NoteColour(a_npc, Shown(form->color));
            }
        }
    }

    void NoteColour(RE::TESNPC* a_npc, std::uint32_t a_shown)
    {
        auto skin = a_npc ? a_npc->skin : nullptr;
        if (!skin || !g_owners.contains(skin->GetFormID())) {
            return;
        }
        auto& own = g_ownColours[skin->GetFormID()];
        if (std::ranges::none_of(own, [a_shown](auto a_c) { return Alike(a_c, a_shown); })) {
            own.push_back(a_shown);
        }
    }

    void Follow(RE::Actor* a_actor)
    {
        if (a_actor) {
            Colour(a_actor);
        }
        auto       base = a_actor && !a_actor->IsPlayerRef() && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
        const auto owners = OwnersOf(base);
        if (!owners) {
            return;
        }
        const auto& biped = a_actor->GetBiped2();
        if (!biped) {
            return;
        }
        const bool                      hide = !owners->contains(HairOf(base));
        std::unordered_set<const void*> hidden;
        bool                            changed = false;
        const auto                      before = g_hidden.find(a_actor->GetFormID());
        for (std::size_t i = 0; i < RE::BIPED_OBJECTS::kEditorTotal; ++i) {
            const auto& piece = biped->objects[i];
            auto        node = piece.partClone.get();
            if (!node || !IsHairPiece(base->skin, piece.addon)) {
                continue;
            }
            const bool ours = before != g_hidden.end() && before->second.contains(node);
            if (hide) {
                if (!node->GetAppCulled()) {
                    node->SetAppCulled(true);
                    hidden.insert(node);
                    changed = true;
                } else if (ours) {
                    hidden.insert(node);
                }
            } else if (ours) {  // one hidden by the game or another mod stays hidden
                node->SetAppCulled(false);
                changed = true;
            }
        }
        const bool was = before != g_hidden.end();
        if (hidden.empty()) {
            g_hidden.erase(a_actor->GetFormID());
        } else {
            g_hidden[a_actor->GetFormID()] = std::move(hidden);
        }
        if (changed && was != hide) {  // not again for every rebuild
            logger::info("SkinHair: {} [{:08X}] - the hair in its body skin {:08X} is {}", a_actor->GetDisplayFullName(), a_actor->GetFormID(),
                base->skin->GetFormID(), hide ? "hidden: it has another hair" : "shown again: it has its own hair");
        }
    }

    void Start()
    {
        logger::info("SkinHair: {} body skin(s) with hair of their own", g_owners.size());
        std::thread([]() {
            auto waiting = std::make_shared<std::atomic<bool>>(false);
            for (unsigned tick = 0;; ++tick) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (!waiting->exchange(true)) {  // never more than one in the queue
                    SKSE::GetTaskInterface()->AddTask([waiting, find = tick % 5 == 0]() {
                        *waiting = false;
                        const Upkeep::Run run;
                        if (find) {
                            FindNear();
                        }
                        for (const auto& handle : g_near) {
                            Follow(handle.get().get());
                        }
                        Follow(RE::PlayerCharacter::GetSingleton());  // with such an NPC's preset
                    });
                }
            }
        }).detach();
    }
}
