// TheNewGentleman - The New Gentleman's choices of an actor (its addon and size), kept with each race + sex look and set again after
// a change. See Internal.h.

#include "Internal.h"

namespace RaceSwitch
{
    namespace
    {
        constexpr const char* kTngFile = "TheNewGentleman.esp";
        constexpr const char* kTngField = "srmnpcTng";

        // A TNG keyword (null: TNG not installed).
        RE::BGSKeyword* TngKeyword(RE::FormID a_local)
        {
            auto data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm<RE::BGSKeyword>(a_local, kTngFile) : nullptr;
        }

        // Her TNG choices now (null: TNG not installed / no base).
        std::optional<TngLook> ReadTng(RE::Actor* a_actor)
        {
            auto npc = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!npc || !TngKeyword(0xFE1)) {
                return std::nullopt;
            }
            TngLook tng;
            for (int i = 0; i < 5; ++i) {
                if (auto kw = TngKeyword(0xFE1 + i); kw && npc->HasKeyword(kw)) {
                    tng.size = i;
                }
            }
            if (auto none = TngKeyword(0xFF4); none && npc->HasKeyword(none)) {
                tng.addon = -1;
                return tng;
            }
            npc->ForEachKeyword([&](RE::BGSKeyword& a_kw) {
                const char* id = a_kw.GetFormEditorID();
                if (id && std::string_view(id).starts_with("TNG_ActorAddnUser:")) {
                    try {
                        tng.addon = std::stoi(std::string(id + 18));
                    } catch (...) {
                    }
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return tng;
        }
    }

    // Her TNG choices into a look file (CharGen\Exported\<a_name>.jslot) as "srmnpcTng" {size, addon}.
    std::function<void(nlohmann::ordered_json&)> TngIntoLook(RE::Actor* a_actor)
    {
        return [tng = ReadTng(a_actor)](nlohmann::ordered_json& a_look) {
            if (tng) {
                a_look[kTngField] = { { "size", tng->size }, { "addon", tng->addon } };
            }
        };
    }

    void WriteTng(RE::Actor* a_actor, const std::string& a_name)
    {
        const auto tng = ReadTng(a_actor);
        if (!tng) {
            return;
        }
        try {
            const auto    path = std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot");
            std::ifstream in(path);
            auto          root = in ? nlohmann::ordered_json::parse(in, nullptr, false) : nlohmann::ordered_json();
            in.close();
            if (!root.is_object()) {
                return;
            }
            root[kTngField] = { { "size", tng->size }, { "addon", tng->addon } };
            std::ofstream out(path, std::ios::trunc);
            out << root.dump();
        } catch (const std::exception& e) {
            logger::warn("RaceSwitch: TNG choices not written into {} ({})", a_name, e.what());
        }
    }

    // A look file's TNG choices (null: none in it - saved before 0.4.202 / TNG not installed then).
    std::optional<TngLook> TngOfFile(const std::string& a_name)
    {
        try {
            std::ifstream in(std::filesystem::path("Data/SKSE/Plugins/CharGen/Exported") / PathOf(a_name + ".jslot"));
            const auto    root = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
            if (!root.is_object() || !root.contains(kTngField) || !root[kTngField].is_object()) {
                return std::nullopt;
            }
            return TngLook{ root[kTngField].value("size", -2), root[kTngField].value("addon", -2) };
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }

    namespace
    {
        // An addon name from TNG's lists without its " (d)" / " (s)" end (GetActorAddons marks dedicated / supported).
        std::string TngName(std::string_view a_name)
        {
            if (a_name.ends_with(" (d)") || a_name.ends_with(" (s)")) {
                a_name.remove_suffix(4);
            }
            return std::string(a_name);
        }

        // A Papyrus string array as strings.
        std::vector<std::string> Strings(const Papyrus::Variable& a_value)
        {
            std::vector<std::string> out;
            if (!a_value.IsArray()) {
                return out;
            }
            auto array = a_value.GetArray();
            for (std::uint32_t i = 0; array && i < array->size(); ++i) {
                out.emplace_back((*array)[i].IsString() ? std::string((*array)[i].GetString()) : std::string());
            }
            return out;
        }

        // Main thread: her TNG size + addon set to a_tng through TNG's Papyrus calls (nothing if they are that already).
        // A user addon is found in her race + sex's list by its name (TNG's master list -> GetActorAddons). a_why: log.
        void ApplyTng(RE::Actor* a_actor, const TngLook& a_tng, std::string a_why)
        {
            const auto now = ReadTng(a_actor);
            if (!now || (now->size == a_tng.size && now->addon == a_tng.addon) || !Papyrus::HasFunction("TNG_PapyrusUtil", "SetActorAddon")) {
                return;
            }
            const auto handle = a_actor->GetHandle();
            const auto name = std::string(a_actor->GetDisplayFullName());
            // Her 3D updated like TNG's menu does (Actor.QueueNiNodeUpdate;
            // 0.4.202 called it on ObjectReference, which has no such function - nothing was redrawn)
            auto redraw = [handle]() {
                if (auto actor = handle.get()) {
                    Papyrus::CallMethod(actor.get(), "Actor", "QueueNiNodeUpdate", [](const Papyrus::Variable&) {});
                }
            };
            const bool addonToo = now->addon != a_tng.addon;
            if (now->size != a_tng.size) {
                Papyrus::CallStatic(
                    "TNG_PapyrusUtil", "SetActorSize",
                    [name, a_tng, a_why, addonToo, redraw](const Papyrus::Variable& a_v) {
                        logger::info("RaceSwitch: TNG size of {} -> {} ({}): TNG answered {}", name, a_tng.size, a_why, a_v.IsInt() ? a_v.GetSInt() : -99);
                        if (!addonToo) {
                            redraw();  // else after the addon
                        }
                    },
                    a_actor, static_cast<std::int32_t>(a_tng.size));
            }
            if (!addonToo) {
                return;
            }
            // the addon set, then her 3D updated (as TNG's own menu does)
            auto setAddon = [handle, name, a_why, redraw](std::int32_t a_choice, std::string a_what) {
                auto actor = handle.get();
                if (!actor) {
                    return;
                }
                Papyrus::CallStatic(
                    "TNG_PapyrusUtil", "SetActorAddon",
                    [name, a_why, a_what, redraw](const Papyrus::Variable& a_v) {
                        const int res = a_v.IsInt() ? a_v.GetSInt() : -99;
                        logger::info("RaceSwitch: TNG addon of {} -> {} ({}): TNG answered {}", name, a_what, a_why, res);
                        redraw();  // also when TNG refused: a size change before it still needs it
                    },
                    actor.get(), a_choice);
            };
            if (a_tng.addon < 0) {
                setAddon(a_tng.addon, a_tng.addon == -1 ? "none" : "TNG's default");
                return;
            }
            const bool female = a_actor->GetActorBase()->GetSex() == RE::SEX::kFemale;
            const int  master = a_tng.addon;
            Papyrus::CallStatic(
                "TNG_PapyrusUtil", "GetAllPossibleAddons",
                [handle, master, setAddon](const Papyrus::Variable& a_all) {
                    const auto all = Strings(a_all);
                    auto       actor = handle.get();
                    if (!actor || master >= static_cast<int>(all.size())) {
                        setAddon(-2, "TNG's default (her saved addon is not in TNG's list now)");
                        return;
                    }
                    const auto want = all[master];
                    Papyrus::CallStatic(
                        "TNG_PapyrusUtil", "GetActorAddons",
                        [want, setAddon](const Papyrus::Variable& a_list) {
                            const auto list = Strings(a_list);
                            for (std::size_t i = 2; i < list.size(); ++i) {  // [0] reset, [1] none (TNG's menu entries)
                                if (TngName(list[i]) == want) {
                                    setAddon(static_cast<std::int32_t>(i - 2), want);
                                    return;
                                }
                            }
                            setAddon(-2, "TNG's default (" + want + " not offered for this race / sex)");
                        },
                        actor.get());
                },
                female);
        }

        // TNG
        // hides them under clothes with its own cover item, decided only on its events (3D load, equip, race switch
        // complete) - a sex / race change in the menu sends none for an NPC. TNG_PapyrusUtil.WhyProblem(actor, 3 =
        // iidCanSeeRep, TNG 4.2.6 source) runs TNG's own full update on the actor (cover item on / off for its sex now).
        // Any thread: a_ms later on the main thread; nothing without TNG / that function.
        // Why: TNG covered the NPC only after Done (TNG answered $TNG_PD2 in the menu, $TNG_PD1 after close).
        // TNG adds its cover item and asks for a QUEUED equip - an NPC's queued equip waits for its AI, frozen while
        // RaceMenu is open. Its cover item in the inventory but not worn -> put on at once (same call as the trade window's
        // Ctrl + click, which works in a paused menu). TNG removes the item when the actor needs no cover.
        void TngCoverNow(RE::Actor* a_actor, std::string_view a_why)
        {
            auto data = RE::TESDataHandler::GetSingleton();
            auto cover = data ? data->LookupForm<RE::TESObjectARMO>(0xAFF, kTngFile) : nullptr;  // TNG Util.h coverID
            auto eq = RE::ActorEquipManager::GetSingleton();
            if (!a_actor || !cover || !eq) {
                return;
            }
            const auto inv = a_actor->GetInventory([cover](RE::TESBoundObject& a_obj) { return &a_obj == cover; });
            const auto it = inv.find(cover);
            if (it == inv.end() || it->second.first <= 0 || (it->second.second && it->second.second->IsWorn())) {
                return;  // no cover needed, or already worn
            }
            eq->EquipObject(a_actor, cover, nullptr, 1, nullptr, false, false, false, true);
            logger::info("RaceSwitch: TNG's cover item put on {} at once ({}; TNG's own equip waits for the AI)", a_actor->GetDisplayFullName(), a_why);
        }
    }

    // BEFORE
    // a race / sex change of a dressed NPC TNG's cover item goes on at once when it wears clothes TNG counts as covering
    // a man (keyword Covering 0xFFD, or RevealingF 0xFFB = reveals women only; TNG Util::IsCovering) - the new body is
    // built with it on. TNG's re-check after the change takes it off again where it is not needed (a woman).
    void TngPreCover(RE::Actor* a_actor)
    {
        auto data = RE::TESDataHandler::GetSingleton();
        auto cover = data ? data->LookupForm<RE::TESObjectARMO>(0xAFF, kTngFile) : nullptr;
        auto covering = TngKeyword(0xFFD);
        auto revealsWomen = TngKeyword(0xFFB);
        auto eq = RE::ActorEquipManager::GetSingleton();
        if (!a_actor || !cover || !covering || !eq) {
            return;
        }
        bool       dressed = false;
        bool       worn = false;
        const auto inv = a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.IsArmor(); });
        for (const auto& [obj, item] : inv) {
            if (!item.second || !item.second->IsWorn()) {
                continue;
            }
            if (obj == cover) {
                worn = true;
            } else if (auto armo = obj->As<RE::TESObjectARMO>();
                       armo && (armo->HasKeyword(covering) || (revealsWomen && armo->HasKeyword(revealsWomen)))) {
                dressed = true;
            }
        }
        if (!dressed || worn) {
            return;
        }
        if (!inv.contains(cover)) {
            a_actor->AddObjectToContainer(cover, nullptr, 1, nullptr);
        }
        eq->EquipObject(a_actor, cover, nullptr, 1, nullptr, false, false, false, true);
        logger::info("RaceSwitch: TNG's cover item put on {} before the change (it wears covering clothes)", a_actor->GetDisplayFullName());
    }

    void TngRecheckLater(RE::ActorHandle a_actor, int a_ms, std::string a_why)
    {
        std::thread([a_actor, a_ms, why = std::move(a_why)]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
            SKSE::GetTaskInterface()->AddTask([a_actor, why]() {
                auto actor = a_actor.get();
                if (!actor || actor->IsPlayerRef() || !TngKeyword(0xFE1) || !Papyrus::HasFunction("TNG_PapyrusUtil", "WhyProblem")) {
                    return;
                }
                const auto name = std::string(actor->GetDisplayFullName());
                Papyrus::CallStatic(
                    "TNG_PapyrusUtil", "WhyProblem",
                    [a_actor, name, why](const Papyrus::Variable& a_v) {
                        logger::info("RaceSwitch: TNG re-check of {} ({}): TNG answered '{}'", name, why,
                            a_v.IsString() ? std::string(a_v.GetString()) : std::string("?"));
                        SKSE::GetTaskInterface()->AddTask([a_actor, why]() {
                            if (auto actor = a_actor.get()) {
                                TngCoverNow(actor.get(), why);
                            }
                        });
                    },
                    actor.get(), static_cast<std::int32_t>(3));
            });
        }).detach();
    }

    // Main thread, 1 s after a look load: a_tng on her if she is still on a_key and nothing changed since (a_ticket).
    // After TNG's own update on the race change (TESSwitchRaceCompleteEvent, player 0.5 s later).
    void ApplyTngIfCurrent(const Key& a_key, int a_ticket, const std::optional<TngLook>& a_tng, std::string a_why)
    {
        auto       actor = Target();
        const auto now = KeyOf(actor.get());
        if (!a_tng || a_ticket != g_ticket.load() || !now || *now != a_key) {
            return;
        }
        ApplyTng(actor.get(), *a_tng, std::move(a_why));
    }

    void ResetTng(RE::Actor* a_actor)
    {
        if (a_actor) {
            ApplyTng(a_actor, TngLook{}, "Reset NPC: TNG's defaults");
        }
    }

    void TngRecheck(RE::Actor* a_actor, int a_ms, std::string_view a_why)
    {
        if (a_actor) {
            TngRecheckLater(a_actor->GetHandle(), a_ms, std::string(a_why));
        }
    }
}
