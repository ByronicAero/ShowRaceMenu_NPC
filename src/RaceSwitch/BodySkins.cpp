// BodySkins - which body skin and height an NPC has on its race: its own, one from a preset, or the race's.

#include "Internal.h"

namespace RaceSwitch
{
    namespace
    {
        // Base NPC -> its own skin (WNAM), set aside for this game run while it is on another race.
        std::mutex                                        g_skinLock;
        std::unordered_map<RE::FormID, RE::TESObjectARMO*> g_skinKept;

        // The body skin / extra skin pieces a base NPC got from a loaded preset, and what is on its record for them.
        struct CarriedSkin
        {
            BodySkin           from;
            bool               on = false;
            RE::TESObjectARMO* under = nullptr;  // its record skin without them (null: the race's skin)
            RE::TESObjectARMO* worn = nullptr;   // its record skin with them
        };
        std::unordered_map<RE::FormID, CarriedSkin> g_carried;  // under g_skinLock

        // a_npc wears what a preset gave it: that skin itself, or the copy of it The New Gentleman made (all its pieces, a genital
        // piece added, put on the record in its place while the body is built). The caller holds g_skinLock.
        bool WearsCarried(RE::TESNPC* a_npc, const CarriedSkin& a_carried)
        {
            const auto now = a_npc->skin;
            if (!a_carried.on || now == a_carried.worn) {
                return a_carried.on;
            }
            if (!now || now == a_carried.under || !(static_cast<std::uint32_t>(now->GetSlotMask()) & (1u << 22))) {
                return false;
            }
            return !a_carried.worn || std::ranges::all_of(a_carried.worn->armorAddons, [&](const auto* a_piece) {
                return std::ranges::find(now->armorAddons, a_piece) != now->armorAddons.end();
            });
        }

        // Its record skin, never the one of a preset (the caller holds g_skinLock).
        RE::TESObjectARMO* RecordSkin(RE::TESNPC* a_npc)
        {
            const auto it = g_carried.find(a_npc->GetFormID());
            return it != g_carried.end() && WearsCarried(a_npc, it->second) ? it->second.under : a_npc->skin;
        }

        // The slots of a skin's pieces that show on a_race.
        std::uint32_t SlotsOn(RE::TESObjectARMO* a_skin, RE::TESRace* a_race)
        {
            std::uint32_t slots = 0;
            if (a_skin) {
                for (auto addon : a_skin->armorAddons) {
                    if (addon && addon->IsValidRace(a_race)) {
                        slots |= static_cast<std::uint32_t>(addon->GetSlotMask());
                    }
                }
            }
            return slots;
        }

        // a_skin with a_pieces added, for one NPC (the race's skin itself is shared by everyone of that race). A plain copy
        // with the same form ID: the game does not know it as a form of its own, so no save holds it and no game load
        // deletes it. Made once per skin + pieces, never freed (3D of an actor may still point at it).
        RE::TESObjectARMO* SkinCopy(RE::TESObjectARMO* a_skin, const std::vector<RE::TESObjectARMA*>& a_pieces)
        {
            std::vector<RE::TESObjectARMA*> addons(a_skin->armorAddons.begin(), a_skin->armorAddons.end());
            addons.insert(addons.end(), a_pieces.begin(), a_pieces.end());
            static std::map<std::pair<RE::TESObjectARMO*, std::vector<RE::TESObjectARMA*>>, RE::TESObjectARMO*> made;
            auto& copy = made[{ a_skin, addons }];
            if (!copy) {
                auto memory = ::operator new(sizeof(RE::TESObjectARMO));
                std::memcpy(memory, static_cast<const void*>(a_skin), sizeof(RE::TESObjectARMO));
                copy = static_cast<RE::TESObjectARMO*>(memory);
                ::new (static_cast<void*>(&copy->armorAddons)) RE::BSTArray<RE::TESObjectARMA*>();  // its own list
                for (auto addon : addons) {
                    copy->armorAddons.push_back(addon);
                }
                for (auto piece : a_pieces) {
                    copy->AddSlotToMask(piece->GetSlotMask());
                }
            }
            return copy;
        }

        // What it got from a preset off its record (the caller holds g_skinLock).
        void CarriedOff(RE::TESNPC* a_npc)
        {
            if (const auto it = g_carried.find(a_npc->GetFormID()); it != g_carried.end()) {
                if (WearsCarried(a_npc, it->second)) {
                    a_npc->skin = it->second.under;
                }
                it->second.on = false;
                it->second.under = it->second.worn = nullptr;
            }
        }

        // a_skin has a body piece (armor addon) for a_race.
        bool SkinFits(RE::TESObjectARMO* a_skin, RE::TESRace* a_race)
        {
            if (!a_skin || !a_race) {
                return false;
            }
            for (auto addon : a_skin->armorAddons) {
                if (addon && addon->IsValidRace(a_race)) {
                    return true;
                }
            }
            return false;
        }

        // What it got from a preset on (the caller holds g_skinLock): the preset's body skin on the race it was loaded on,
        // else the skin it has now; on top the extra pieces with a model for a_race whose slots that skin leaves free.
        void CarriedOn(RE::TESNPC* a_npc, RE::TESRace* a_race)
        {
            const auto it = g_carried.find(a_npc->GetFormID());
            if (it == g_carried.end() || !a_race) {
                return;
            }
            auto&      carried = it->second;
            const bool here = carried.from.race == a_race->GetFormID();
            auto       skin = a_npc->skin;  // null: the race's
            if (here && carried.from.raceSkin) {
                skin = nullptr;
            } else if (here && SkinFits(carried.from.skin, a_race)) {
                skin = carried.from.skin;
            }
            const auto shown = skin ? skin : a_race->skin;
            if (!shown) {
                return;
            }
            auto                            taken = SlotsOn(shown, a_race);
            std::vector<RE::TESObjectARMA*> fit;
            for (auto piece : carried.from.pieces) {
                const auto slots = static_cast<std::uint32_t>(piece->GetSlotMask());
                if (piece->IsValidRace(a_race) && !(slots & taken)) {
                    fit.push_back(piece);
                    taken |= slots;
                }
            }
            if (!fit.empty()) {
                skin = SkinCopy(shown, fit);
            }
            if (skin != a_npc->skin) {
                carried.under = a_npc->skin;
                carried.worn = skin;
                carried.on = true;
                a_npc->skin = skin;
            }
        }

        // Its plugin race (its own look, else its record race).
        RE::TESRace* PluginRace(RE::TESNPC* a_npc)
        {
            if (const auto own = a_npc ? RealMenu::OwnRaceSex(a_npc) : std::nullopt) {
                if (auto race = RE::TESForm::LookupByID<RE::TESRace>(own->first)) {
                    return race;
                }
            }
            return a_npc ? a_npc->race : nullptr;
        }

        std::string LowName(RE::TESRace* a_race)
        {
            std::string name = a_race && a_race->GetFullName() ? a_race->GetFullName() : "";
            std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return name;
        }

        // The sibling rule with its own skin given (the caller holds g_skinLock or passes the skin it read).
        bool SiblingWithSkin(RE::TESRace* a_plugin, RE::TESRace* a_race, RE::TESObjectARMO* a_skin)
        {
            if (!a_plugin || !a_race || a_race == a_plugin || !SkinFits(a_skin, a_race)) {
                return false;
            }
            const auto plugin = LowName(a_plugin);
            const auto race = LowName(a_race);
            // the same name too: vanilla vampire races share it ("Nord" for NordRace and NordRaceVampire)
            return !plugin.empty() && (race == plugin || (race.size() > plugin.size() + 1 && race.starts_with(plugin + " ")));
        }
    }

    bool IsSiblingRace(RE::TESNPC* a_npc, RE::TESRace* a_race)
    {
        if (!a_npc) {
            return false;
        }
        RE::TESObjectARMO* skin = nullptr;
        {
            std::lock_guard guard(g_skinLock);
            const auto      it = g_skinKept.find(a_npc->GetFormID());
            skin = it != g_skinKept.end() ? it->second : RecordSkin(a_npc);
        }
        return SiblingWithSkin(PluginRace(a_npc), a_race, skin);
    }

    namespace
    {
        // Its own skin off on a race it has no body for. 0.5.50 (user video 2026-12-10 09-54-43: Delphine's
        // Redguarddiaspora skin WNAM FE1A5E7A stayed on Breton DZ / Dark Elf DZ / Erin): its own skin is kept only on its plugin
        // race and a sibling race (IsSiblingRace); on any other race the race's own body.
        // The caller holds g_skinLock, a preset's skin is off (FitSkinToRace).
        bool FitOwnSkin(RE::Actor* a_actor, RE::TESNPC* base, RE::TESRace* race, RE::TESRace* plugin, std::string_view a_why)
        {
            const auto      kept = g_skinKept.find(base->GetFormID());
            auto            own = kept != g_skinKept.end() ? kept->second : base->skin;
            if (!own) {
                return false;
            }
            const bool fits = SkinFits(own, race);
            // A skin of a plugin whose looks are made for one NPC each (Redguarddiaspora): on "Breton DZ" that NPC gets the race's own
            // face, and the skin does not match it. Kept only on its own race and its vampires (the same name).
            const auto file = own->GetFile(0);
            const bool fitted = file && _stricmp(std::string(file->GetFilename()).c_str(), "RedguarddiasporaRefinedSeries.esp") == 0;
            const bool sibling = SiblingWithSkin(plugin, race, own) && (!fitted || LowName(plugin) == LowName(race));
            const bool want = fits && (race == plugin || sibling || !plugin);
            if (want && kept != g_skinKept.end() && !base->skin) {
                base->skin = own;
                logger::info("RaceSwitch: {} [{:08X}] - its own skin {:08X} put back ({} is {}; {})", a_actor->GetDisplayFullName(),
                    a_actor->GetFormID(), own->GetFormID(), race->GetFormEditorID(), sibling ? "a sibling of its own race" : "its own race", a_why);
                g_skinKept.erase(kept);
                return true;
            }
            if (!want && base->skin) {
                logger::info("RaceSwitch: {} [{:08X}] - its own skin {:08X} set aside, {}'s own body is used ({}; {})", a_actor->GetDisplayFullName(),
                    a_actor->GetFormID(), base->skin->GetFormID(), race->GetFormEditorID(),
                    fits ? std::format("not its own race {} or a sibling of it", plugin ? plugin->GetFormEditorID() : "?") : std::string("no body piece for it"),
                    a_why);
                g_skinKept[base->GetFormID()] = base->skin;
                base->skin = nullptr;
                return true;
            }
            return false;
        }
    }

    bool FitSkinToRace(RE::Actor* a_actor, std::string_view a_why)
    {
        auto base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
        auto race = a_actor ? a_actor->GetRace() : nullptr;
        if (!base || !race) {
            return false;
        }
        auto            plugin = PluginRace(base);
        std::lock_guard guard(g_skinLock);
        const auto      before = base->skin;
        CarriedOff(base);
        FitOwnSkin(a_actor, base, race, plugin, a_why);
        CarriedOn(base, race);
        return base->skin != before;
    }

    BodySkin ShownSkin(RE::Actor* a_actor)
    {
        BodySkin out;
        auto     base = a_actor && !a_actor->IsPlayerRef() ? a_actor->GetActorBase() : nullptr;
        auto     race = a_actor ? a_actor->GetRace() : nullptr;
        if (!base || !race) {
            return out;
        }
        // the body itself (head, hair, body, hands, forearms, feet, calves, genitals) is never an extra piece
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        constexpr auto kBody = static_cast<std::uint32_t>(Slot::kHead) | static_cast<std::uint32_t>(Slot::kHair) | static_cast<std::uint32_t>(Slot::kBody) |
                               static_cast<std::uint32_t>(Slot::kHands) | static_cast<std::uint32_t>(Slot::kForearms) |
                               static_cast<std::uint32_t>(Slot::kFeet) | static_cast<std::uint32_t>(Slot::kCalves) | (1u << 22);
        std::lock_guard guard(g_skinLock);
        const auto      it = g_carried.find(base->GetFormID());
        if (it != g_carried.end() && it->second.from.race == race->GetFormID() && (it->second.from.raceSkin || SkinFits(it->second.from.skin, race))) {
            out.skin = it->second.from.raceSkin ? nullptr : it->second.from.skin;  // from a preset itself
        } else {
            out.skin = RecordSkin(base);
        }
        out.raceSkin = !out.skin;
        if (!base->skin) {
            return out;  // the race's own skin: nothing extra
        }
        const auto taken = SlotsOn(race->skin, race) | kBody;
        const auto      sex = base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale;
        for (auto addon : base->skin->armorAddons) {
            const auto slots = addon ? static_cast<std::uint32_t>(addon->GetSlotMask()) : 0;
            const char* model = addon ? addon->bipedModels[sex].GetModel() : nullptr;
            if (slots && !(slots & taken) && addon->IsValidRace(race) && model && *model) {
                out.pieces.push_back(addon);
            }
        }
        return out;
    }

    BodySkin PresetSkin(RE::TESNPC* a_npc)
    {
        std::lock_guard guard(g_skinLock);
        const auto      it = a_npc ? g_carried.find(a_npc->GetFormID()) : g_carried.end();
        return it != g_carried.end() ? it->second.from : BodySkin{};
    }

    bool SetPresetSkin(RE::TESNPC* a_npc, RE::TESRace* a_race, const BodySkin& a_skin, std::string_view a_why)
    {
        if (!a_npc || !a_race) {
            return false;
        }
        std::lock_guard guard(g_skinLock);
        const auto      before = a_npc->skin;
        CarriedOff(a_npc);
        const bool had = g_carried.erase(a_npc->GetFormID()) > 0;
        if (!a_skin.Empty()) {
            auto& carried = g_carried[a_npc->GetFormID()];
            carried.from = a_skin;
            if (!carried.from.race) {
                carried.from.race = a_race->GetFormID();
            }
            CarriedOn(a_npc, a_race);
        }
        if (had || !a_skin.Empty()) {
            std::string pieces;
            for (auto piece : a_skin.pieces) {
                pieces += std::format(" {:08X}", piece->GetFormID());
            }
            const auto shown = a_npc->skin ? a_npc->skin : a_race->skin;
            logger::info("RaceSwitch: {} [{:08X}] - body skin of a preset: {}, extra pieces:{} -> skin {:08X} with {} addon(s) on {} ({}{})",
                a_npc->GetName() ? a_npc->GetName() : "?", a_npc->GetFormID(),
                a_skin.skin ? std::format("{:08X}", a_skin.skin->GetFormID()) : a_skin.raceSkin ? "the race's" : "none", pieces.empty() ? " none" : pieces,
                shown ? shown->GetFormID() : 0, shown ? shown->armorAddons.size() : 0, a_race->GetFormEditorID(), a_why,
                a_skin.skin && !SkinFits(a_skin.skin, a_race) ? "; the preset's skin has no body for this race: its own is kept" : "");
        }
        return a_npc->skin != before;
    }

    namespace
    {
        // Base NPCs with a height from a preset: the record height they had before, and the one they got.
        struct CarriedHeight
        {
            float own = 1.0f;
            float now = 1.0f;
        };
        std::mutex                                    g_heightLock;
        std::unordered_map<RE::FormID, CarriedHeight> g_heights;

        // Its 3D resized to its record's height: the game's SetScale with the scale the actor has already works out the size
        // from race height x NPC height again (nothing changes in the save). Papyrus busy (loading screen): every 2 s, 15 tries.
        void ResizeNow(RE::ActorHandle a_actor, int a_try = 0)
        {
            auto actor = a_actor.get();
            if (!actor || (Papyrus::GameReady() && Papyrus::CallMethod(actor.get(), "ObjectReference", "SetScale", {},
                                                       static_cast<float>(actor->GetReferenceRuntimeData().refScale) / 100.0f))) {
                return;
            }
            if (a_try >= 15) {
                logger::warn("RaceSwitch: {} - its size could not be updated (its next 3D load has the right one)", actor->GetDisplayFullName());
                return;
            }
            std::thread([a_actor, a_try]() {
                std::this_thread::sleep_for(std::chrono::seconds(2));
                SKSE::GetTaskInterface()->AddTask([a_actor, a_try]() { ResizeNow(a_actor, a_try + 1); });
            }).detach();
        }
    }

    std::optional<float> PresetHeight(RE::TESNPC* a_npc)
    {
        std::lock_guard guard(g_heightLock);
        const auto      it = a_npc ? g_heights.find(a_npc->GetFormID()) : g_heights.end();
        return it != g_heights.end() ? std::optional(it->second.now) : std::nullopt;
    }

    void SetPresetHeight(RE::Actor* a_actor, std::optional<float> a_height, std::string_view a_why)
    {
        auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        const float before = base->height;
        {
            std::lock_guard guard(g_heightLock);
            const auto      it = g_heights.find(base->GetFormID());
            if (a_height) {
                const float height = std::clamp(*a_height, 0.2f, 5.0f);
                g_heights[base->GetFormID()] = { it != g_heights.end() ? it->second.own : base->height, height };
                base->height = height;
            } else if (it != g_heights.end()) {
                base->height = it->second.own;
                g_heights.erase(it);
            }
        }
        if (std::fabs(base->height - before) < 0.0005f) {
            return;
        }
        logger::info("RaceSwitch: {} [{:08X}] - NPC height {:.3f} -> {:.3f}, size with its race {:.3f} ({})", a_actor->GetDisplayFullName(),
            a_actor->GetFormID(), before, base->height, a_actor->GetBaseHeight(), a_why);
        if (a_actor->Is3DLoaded()) {
            ResizeNow(a_actor->GetHandle());
        }
    }

    void ForgetHeights()
    {
        std::lock_guard guard(g_heightLock);
        for (const auto& [id, height] : g_heights) {
            if (auto npc = RE::TESForm::LookupByID<RE::TESNPC>(id)) {
                npc->height = height.own;
            }
        }
        g_heights.clear();
    }

    void ForgetPresetSkins()
    {
        std::lock_guard guard(g_skinLock);
        for (const auto& [id, carried] : g_carried) {
            if (auto npc = RE::TESForm::LookupByID<RE::TESNPC>(id); npc && WearsCarried(npc, carried)) {
                npc->skin = carried.under;
            }
        }
        g_carried.clear();
    }
}
