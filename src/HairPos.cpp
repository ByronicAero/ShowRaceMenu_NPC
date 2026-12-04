// HairPos - Hair Positioner 2.5 (another author's mod, Nexus 190944) on an NPC edited with the real RaceMenu (0.4.4).
// HairPositioner.dll keeps one set of values and applies it to RE::PlayerCharacter::GetSingleton(), which it reads
// through one function of its own (+0x465A0, 21 callers; Ghidra: they only use Actor data / virtuals, nothing of
// PlayerCharacter's own). That function is hooked (MinHook, in memory): it returns the actor the patched
// RaceMenuHairPositioner script names (ModEvent SRMNPC_HPUse, form ID in hex, "" = the player), else the player.
// The script keeps every actor's values in that actor's RaceMenu store (body morph key "HairPositioner"), switches
// the plugin to the NPC for a session / a re-apply and back to the player with the player's values. This file also
// sends the script its events: session start / end (from RealMenu), an edited NPC's 3D loaded.
// 0.4.118: also hooks HP's mesh write so face sliders keep moving its Facial Hair part (UBE lashes), see CommitThunk.

#include "HairPos.h"

#include "RealMenu.h"

#include <MinHook.h>
#include <Windows.h>

namespace HairPos
{
    namespace
    {
        constexpr std::uintptr_t kGetPlayer = 0x465A0;  // HairPositioner.dll 2.5: PlayerCharacter::GetSingleton()
        constexpr const char*    kGetPlayerBytes = "4883ec380f1005c5f80500488d4c2420";
        constexpr std::uintptr_t kPlayerId = 0xA5E70;   // its RelocationID(517014, 403521)

        using Getter = void* (*)();
        Getter                   g_original = nullptr;
        std::mutex               g_lock;
        RE::NiPointer<RE::Actor> g_actor;   // null = the real player
        std::set<RE::FormID>     g_edited;  // NPCs with values (the script tells us)

        // Hooked HairPositioner.dll player lookup.
        void* GetPlayerThunk()
        {
            {
                std::lock_guard lock(g_lock);
                if (g_actor) {
                    return g_actor.get();
                }
            }
            return g_original();
        }

        // Hex string -> bytes.
        std::vector<std::uint8_t> Hex(std::string_view a_text)
        {
            std::vector<std::uint8_t> out;
            for (std::size_t i = 0; i + 1 < a_text.size(); i += 2) {
                out.push_back(static_cast<std::uint8_t>(std::stoul(std::string(a_text.substr(i, 2)), nullptr, 16)));
            }
            return out;
        }

        // Form ID from the script's hex text (0 for "" / not a number).
        RE::FormID ParseId(const RE::BSFixedString& a_text)
        {
            const char* s = a_text.c_str();
            if (!s || !*s) {
                return 0;
            }
            try {
                return static_cast<RE::FormID>(std::stoul(s, nullptr, 16));
            } catch (...) {
                return 0;
            }
        }

        // An edited NPC with 3D, no session running: the script puts her values on her mesh (SRMNPC_HPApply).
        void RequestApply(RE::FormID a_id)
        {
            SKSE::GetTaskInterface()->AddTask([a_id]() {
                auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
                if (!actor || actor->IsPlayerRef() || !actor->Is3DLoaded() || RealMenu::Active() || !Papyrus::GameReady()) {
                    return;
                }
                logger::info("HairPos: {} [{:08X}] loaded - its Hair Positioner values are re-applied", actor->GetDisplayFullName(), a_id);
                SendFormEvent("SRMNPC_HPApply", actor);
            });
        }

        // The script's messages: SRMNPC_HPUse (whom HairPositioner.dll edits), SRMNPC_HPEdited (an NPC with values;
        // numArg 1 = sent after a load: apply now if she is loaded).
        class ModSink : public RE::BSTEventSink<SKSE::ModCallbackEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
            {
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event->eventName == "SRMNPC_HPUse") {
                    const auto               id = ParseId(a_event->strArg);
                    RE::NiPointer<RE::Actor> actor;
                    if (id) {
                        auto form = RE::TESForm::LookupByID<RE::Actor>(id);
                        if (form && !form->IsPlayerRef()) {
                            actor.reset(form);
                        }
                    }
                    std::lock_guard lock(g_lock);
                    if (g_actor != actor) {
                        logger::info("HairPos: Hair Positioner now edits {}", actor ? std::format("{:08X}", id) : std::string("the player"));
                    }
                    g_actor = actor;
                } else if (a_event->eventName == "SRMNPC_HPEdited") {
                    const auto id = ParseId(a_event->strArg);
                    if (id) {
                        {
                            std::lock_guard lock(g_lock);
                            g_edited.insert(id);
                        }
                        if (a_event->numArg >= 0.5f) {
                            RequestApply(id);
                        }
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // An edited NPC's 3D loaded (cell change, she walked in, ...).
        class LoadSink : public RE::BSTEventSink<RE::TESObjectLoadedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                if (a_event && a_event->loaded) {
                    bool edited = false;
                    {
                        std::lock_guard lock(g_lock);
                        edited = g_edited.contains(a_event->formID);
                    }
                    if (edited) {
                        RequestApply(a_event->formID);
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // 0.4.118: face sliders vs Hair Positioner's "beard" part (Facial Hair slot = UBE lashes). Its CommitDynamic
        // (+0x35470, Ghidra) writes rest position + offset into the part's FaceGen base ("FOD") every 33 ms in RaceMenu
        // and after a head rebuild (rest positions carried over) - so a face slider's morph on that part (Eye Height ->
        // lashes) was undone at once and stayed undone until a game load. Before each of its writes, what the game
        // changed in the FOD since its last write (a face slider morph / a rebuild with the new face) is added to its
        // rest positions; its own offset still goes on top. Only when its rest positions are the ones it used last
        // time (same record or carried over). 0.4.205: a fresh capture on a new mesh does NOT hold the current shape
        // (a baked FaceGen head's beard differs) - its rest positions are set to the mesh's FOD first.
        constexpr std::uintptr_t kCommitDynamic = 0x35470;
        constexpr const char*    kCommitDynamicBytes = "4c894c24204889542410555356574154415541564157488d";

        using Commit = std::uint64_t (*)(std::byte*, RE::BSGeometry*, RE::BSDynamicTriShape*, const float*);
        Commit g_commit = nullptr;

        // Last write of Hair Positioner per actor + mesh: its rest positions then and what it wrote into the FOD.
        struct LastCommit
        {
            std::vector<float> rest;
            std::vector<float> written;
            RE::BSGeometry*    geom = nullptr;     // 0.4.205: the mesh of that write (compared only, never used)
            bool               logged = false;
            bool               freshLogged = false;  // 0.4.205
        };
        std::mutex                                        g_commitLock;
        std::unordered_map<std::string, LastCommit>       g_commits;

        // The FaceGen base vertices of a geometry (FOD extra data: vertices +0x18, count +0x24 - the fields HP checks).
        float* FodVertices(RE::BSGeometry* a_geom, std::uint32_t& a_count)
        {
            a_count = 0;
            auto fod = a_geom ? a_geom->GetExtraData("FOD") : nullptr;
            if (!fod) {
                return nullptr;
            }
            const auto bytes = reinterpret_cast<std::byte*>(fod);
            a_count = *reinterpret_cast<std::uint32_t*>(bytes + 0x24);
            return *reinterpret_cast<float**>(bytes + 0x18);
        }

        // "<actor form ID>|<mesh name>" (the actor = user data of the mesh's root), "" if not on an actor.
        std::string CommitKey(RE::BSGeometry* a_geom)
        {
            RE::NiAVObject* node = a_geom;
            for (int i = 0; node && i < 64; ++i, node = node->parent) {
                if (auto ref = node->GetUserData()) {
                    return std::format("{:08X}|{}", ref->GetFormID(), a_geom->name.c_str());
                }
            }
            return {};
        }

        // Hooked HP CommitDynamic(record, geometry, dynamic shape, offset). Record +0x24 = FaceGen base path,
        // +0x28 / +0x30 = rest positions (NiPoint3 vector).
        std::uint64_t CommitThunk(std::byte* a_rec, RE::BSGeometry* a_geom, RE::BSDynamicTriShape* a_dyn, const float* a_offset)
        {
            float*        rest = nullptr;
            std::size_t   n = 0;
            float*        fod = nullptr;
            std::string   key;
            if (a_rec && a_geom && *reinterpret_cast<std::uint8_t*>(a_rec + 0x24) != 0) {
                rest = *reinterpret_cast<float**>(a_rec + 0x28);
                const auto end = *reinterpret_cast<float**>(a_rec + 0x30);
                n = rest && end > rest ? static_cast<std::size_t>(end - rest) : 0;  // floats (3 per vertex)
                std::uint32_t count = 0;
                fod = FodVertices(a_geom, count);
                if (!fod || n == 0 || n % 3 != 0 || count != n / 3) {
                    fod = nullptr;
                } else {
                    key = CommitKey(a_geom);
                }
            }
            if (fod && !key.empty()) {
                std::lock_guard lock(g_commitLock);
                auto it = g_commits.find(key);
                const bool known = it != g_commits.end() && it->second.rest.size() == n && it->second.written.size() == n &&
                                   std::equal(rest, rest + n, it->second.rest.begin());
                if (!known && (it == g_commits.end() || it->second.geom != a_geom)) {
                    // 0.4.205 (user 2026-11-27: Tuthul's full beard thin in RaceMenu; Frida: HP's fresh record on a new
                    // beard mesh had rest sum 1426.36, the mesh's FOD 1385.68 = his baked FaceGen head's beard - HP wrote
                    // its own shape over it): a fresh capture on a new mesh starts from the FOD as the game built it.
                    std::size_t moved = 0;
                    for (std::size_t i = 0; i < n; ++i) {
                        const float d = fod[i] - rest[i];
                        if (d > 1e-5f || d < -1e-5f) {
                            ++moved;
                        }
                    }
                    if (moved) {
                        std::copy(fod, fod + n, rest);
                        auto& entry = g_commits[key];
                        if (!entry.freshLogged) {
                            entry.freshLogged = true;
                            logger::info("HairPos: {} - Hair Positioner's new rest shape set to the mesh's own ({} values differed; logged once per part)", key, moved);
                        }
                    }
                } else if (known) {
                    std::size_t moved = 0;
                    for (std::size_t i = 0; i < n; ++i) {
                        const float d = fod[i] - it->second.written[i];
                        if (d > 1e-5f || d < -1e-5f) {
                            rest[i] += d;
                            ++moved;
                        }
                    }
                    if (moved && !it->second.logged) {
                        it->second.logged = true;
                        logger::info("HairPos: {} - a face change on a Hair Positioner part kept ({} values; logged once per part)", key, moved);
                    }
                }
            }
            const auto result = g_commit(a_rec, a_geom, a_dyn, a_offset);
            if (fod && !key.empty()) {
                std::lock_guard lock(g_commitLock);
                auto& last = g_commits[key];
                last.rest.assign(rest, rest + n);
                last.written.assign(fod, fod + n);
                last.geom = a_geom;
            }
            return result;
        }

        // Hooks HP's CommitDynamic (bytes checked); without it face sliders don't move a Facial Hair part live.
        void HookCommit(std::uintptr_t a_module)
        {
            const auto want = Hex(kCommitDynamicBytes);
            auto       target = reinterpret_cast<void*>(a_module + kCommitDynamic);
            if (std::memcmp(target, want.data(), want.size()) != 0) {
                logger::warn("HairPos: Hair Positioner's mesh write not found - face sliders may not move lashes (Facial Hair) live");
                return;
            }
            if (MH_CreateHook(target, reinterpret_cast<void*>(&CommitThunk), reinterpret_cast<void**>(&g_commit)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::error("HairPos: could not hook Hair Positioner's mesh write");
                return;
            }
            logger::info("HairPos: Hair Positioner's mesh write hooked - face sliders keep moving its Facial Hair part (lashes)");
        }

        // Hooks HairPositioner.dll's player lookup if it is version 2.5's (bytes + its address IDs checked).
        bool HookGetter()
        {
            const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"HairPositioner.dll"));
            if (!module) {
                logger::info("HairPos: HairPositioner.dll not loaded - nothing to do");
                return false;
            }
            const auto          want = Hex(kGetPlayerBytes);
            const std::uint64_t ids[2] = { 517014, 403521 };
            if (std::memcmp(reinterpret_cast<const void*>(module + kGetPlayer), want.data(), want.size()) != 0 ||
                std::memcmp(reinterpret_cast<const void*>(module + kPlayerId), ids, sizeof(ids)) != 0) {
                logger::warn("HairPos: HairPositioner.dll is not version 2.5 (code differs) - its sliders stay player-only");
                return false;
            }
            const auto init = MH_Initialize();  // already done by Probe -> MH_ERROR_ALREADY_INITIALIZED
            if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
                logger::error("HairPos: MinHook did not start");
                return false;
            }
            auto target = reinterpret_cast<void*>(module + kGetPlayer);
            if (MH_CreateHook(target, reinterpret_cast<void*>(&GetPlayerThunk), reinterpret_cast<void**>(&g_original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::error("HairPos: could not hook HairPositioner.dll's player lookup");
                return false;
            }
            HookCommit(module);  // 0.4.118
            return true;
        }
    }

    void Install()
    {
        if (!HookGetter()) {
            return;
        }
        static ModSink  modSink;
        static LoadSink loadSink;
        SKSE::GetModCallbackEventSource()->AddEventSink(&modSink);
        RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESObjectLoadedEvent>(&loadSink);
        logger::info("HairPos: HairPositioner.dll 2.5 player lookup hooked (NPC support needs the patched RaceMenuHairPositioner script)");
    }

    void Reset()
    {
        {
            std::lock_guard lock(g_lock);
            g_actor.reset();
            g_edited.clear();
        }
        std::lock_guard lock(g_commitLock);  // 0.4.118: a loaded game's meshes are new
        g_commits.clear();
    }

    void AddFormEventSteps(Papyrus::Chain& a_chain, const char* a_event, RE::TESForm* a_form)
    {
        auto              handle = std::make_shared<std::int32_t>(0);
        RE::BSFixedString name(a_event);
        a_chain.Then([handle, name](Papyrus::Done a_done) {
            return Papyrus::CallStatic("ModEvent", "Create", [handle, a_done](const Papyrus::Variable& a_v) {
                *handle = a_v.IsInt() ? a_v.GetSInt() : 0;
                a_done(a_v);
            }, name);
        });
        a_chain.Then([handle, a_form](Papyrus::Done a_done) {
            return *handle != 0 && Papyrus::CallStatic("ModEvent", "PushForm", a_done, *handle, a_form);
        });
        a_chain.Then([handle](Papyrus::Done a_done) {
            return *handle != 0 && Papyrus::CallStatic("ModEvent", "Send", a_done, *handle);
        });
    }

    void SendFormEvent(const char* a_event, RE::TESForm* a_form)
    {
        auto chain = Papyrus::Chain::Make();
        AddFormEventSteps(*chain, a_event, a_form);
        chain->Run();
    }
}
