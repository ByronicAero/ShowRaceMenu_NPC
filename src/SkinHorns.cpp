// SkinHorns - see SkinHorns.h. Like SkinHair: the game puts each piece of the skin on the actor as a 3D node of its own, only that
// node is hidden. Every rebuild of the actor makes a new, visible node, so the actors concerned are looked at ten times a second.

#include "SkinHorns.h"

#include "Upkeep.h"

namespace SkinHorns
{
    namespace
    {
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;

        // A piece on one of these is the body itself, whatever its file is called.
        constexpr auto kBodySlots = static_cast<std::uint32_t>(Slot::kBody) | static_cast<std::uint32_t>(Slot::kHands) | static_cast<std::uint32_t>(Slot::kFeet);

        std::mutex                     g_lock;    // guards g_hide
        std::unordered_set<RE::FormID> g_hide;    // NPC records whose horns are to be hidden
        std::unordered_map<RE::FormID, std::unordered_set<const void*>> g_hidden;  // main thread: actor -> its nodes hidden here (compared only)

        // "horn" anywhere in a_text, but not as a part of "thorn".
        bool NamesHorn(const char* a_text)
        {
            std::string text = a_text ? a_text : "";
            std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            for (auto at = text.find("horn"); at != std::string::npos; at = text.find("horn", at + 1)) {
                if (at == 0 || text[at - 1] != 't') {
                    return true;
                }
            }
            return false;
        }

        // a_addon is a horn piece of a_skin: told by its mesh file.
        bool IsHornPiece(RE::TESObjectARMO* a_skin, RE::TESObjectARMA* a_addon)
        {
            return a_skin && a_addon && (static_cast<std::uint32_t>(a_addon->GetSlotMask()) & kBodySlots) == 0 &&
                   (NamesHorn(a_addon->bipedModels[RE::SEXES::kFemale].GetModel()) || NamesHorn(a_addon->bipedModels[RE::SEXES::kMale].GetModel())) &&
                   std::find(a_skin->armorAddons.begin(), a_skin->armorAddons.end(), a_addon) != a_skin->armorAddons.end();
        }
    }

    bool Has(RE::TESNPC* a_npc)
    {
        const auto skin = a_npc ? a_npc->skin : nullptr;
        return skin && std::any_of(skin->armorAddons.begin(), skin->armorAddons.end(), [skin](auto* a_addon) { return IsHornPiece(skin, a_addon); });
    }

    bool Hidden(RE::TESNPC* a_npc)
    {
        std::lock_guard lock(g_lock);
        return a_npc && g_hide.contains(a_npc->GetFormID());
    }

    void Hide(RE::TESNPC* a_npc, bool a_hide)
    {
        if (!a_npc) {
            return;
        }
        bool changed = false;
        {
            std::lock_guard lock(g_lock);
            changed = a_hide ? g_hide.insert(a_npc->GetFormID()).second : g_hide.erase(a_npc->GetFormID()) > 0;
        }
        if (changed) {
            logger::info("SkinHorns: {} [{:08X}] - the horns of its body skin are {}", a_npc->GetName(), a_npc->GetFormID(), a_hide ? "hidden" : "shown again");
        }
    }

    void ShowAll()
    {
        std::lock_guard lock(g_lock);
        g_hide.clear();
    }

    void Follow(RE::Actor* a_actor)
    {
        const auto base = a_actor && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        const bool hide = Hidden(base);
        const auto before = g_hidden.find(a_actor->GetFormID());
        if (!hide && before == g_hidden.end()) {
            return;
        }
        std::unordered_set<const void*> hidden;
        if (const auto& biped = a_actor->GetBiped2(); biped) {
            for (std::size_t i = 0; i < RE::BIPED_OBJECTS::kEditorTotal; ++i) {
                const auto& piece = biped->objects[i];
                auto        node = piece.partClone.get();
                if (!node) {
                    continue;
                }
                const bool ours = before != g_hidden.end() && before->second.contains(node);
                if (hide && IsHornPiece(base->skin, piece.addon)) {
                    if (!node->GetAppCulled()) {
                        node->SetAppCulled(true);
                        hidden.insert(node);
                    } else if (ours) {
                        hidden.insert(node);
                    }
                } else if (ours && NamesHorn(piece.addon ? piece.addon->bipedModels[base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale].GetModel() : nullptr)) {
                    node->SetAppCulled(false);
                }
            }
        }
        if (hidden.empty()) {
            g_hidden.erase(a_actor->GetFormID());
        } else {
            g_hidden[a_actor->GetFormID()] = std::move(hidden);
        }
    }

    void Start()
    {
        std::thread([]() {
            auto waiting = std::make_shared<std::atomic<bool>>(false);
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                {
                    std::lock_guard lock(g_lock);
                    if (g_hide.empty()) {  // the last one shown again is seen to where it is changed
                        continue;
                    }
                }
                if (!waiting->exchange(true)) {  // never more than one in the queue
                    SKSE::GetTaskInterface()->AddTask([waiting]() {
                        *waiting = false;
                        const Upkeep::Run run;
                        Follow(RE::PlayerCharacter::GetSingleton());
                        if (auto lists = RE::ProcessLists::GetSingleton()) {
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
