// HairPos - Hair Positioner 2.5 / 2.6 (another author's mod, Nexus 190944) on an NPC edited with the real RaceMenu (0.4.4).
// HairPositioner.dll keeps one set of values and applies it to RE::PlayerCharacter::GetSingleton(), which it reads
// through one function of its own (kVersions, 21 callers; Ghidra: they only use Actor data / virtuals, nothing of
// PlayerCharacter's own). That function is hooked (MinHook, in memory): it returns the actor the patched
// RaceMenuHairPositioner script names (ModEvent SRMNPC_HPUse, form ID in hex, "" = the player), else the player.
// The script keeps every actor's values in that actor's RaceMenu store (body morph key "HairPositioner"), switches
// the plugin to the NPC for a session / a re-apply and back to the player with the player's values. This file also
// sends the script its events: session start / end (from RealMenu), an edited NPC's 3D loaded.

#include "HairPos.h"

#include "RaceSwitch.h"
#include "RealMenu.h"
#include "TextUtil.h"

#include <MinHook.h>
#include <deque>
#include <Windows.h>

namespace HairPos
{
    namespace
    {
        // One HairPositioner.dll version: its functions (RVA + first bytes) and where its mesh record holds what CommitThunk reads.
        struct Version
        {
            const char*    name;
            std::uintptr_t getPlayer;  // PlayerCharacter::GetSingleton()
            const char*    getPlayerBytes;
            std::uintptr_t playerId;  // where it names the player's address IDs (517014, 403521)
            const char*    playerIdBytes;
            std::uintptr_t commit;  // MeshPatch::CommitDynamic
            const char*    commitBytes;
            std::size_t    recFod;   // bool: the part is written through its FaceGen base
            std::size_t    recRest;  // vector<NiPoint3>: rest positions
            std::uintptr_t commitPart;  // MeshPatch::CommitPartition (hair that is not a dynamic mesh)
            const char*    commitPartBytes;
        };
        constexpr Version kVersions[] = {
            { "2.5", 0x465A0, "4883ec380f1005c5f80500488d4c2420", 0xA5E70, "96e30700000000004128060000000000", 0x35470,
                "4c894c24204889542410555356574154415541564157488d", 0x24, 0x28, 0x35890, "44884c24204c89442418488954241048894c2408555356574154" },
            { "2.6", 0x4E140, "40534883ec208b0d24790a0065488b042558000000ba34000000488b", 0x4E1C7, "bb96e30700eb05bb41280600", 0x38540,
                "40555356574154415541564157488d6c24e14881ecb8000000488b05", 0x44, 0x50, 0x38A60, "44884c24204c89442418488954241048894c2408555356574154" },
        };
        const Version* g_version = nullptr;  // the installed one, set once before the hooks go in

        using Getter = void* (*)();
        Getter                   g_original = nullptr;
        std::mutex               g_lock;
        RE::NiPointer<RE::Actor> g_actor;   // null = the real player
        std::set<RE::FormID>     g_edited;  // NPCs with values (the script tells us)

        // Put on another actor, Hair Positioner has the values of the one before until its script gave it the new ones (0.2 - 0.7 s): the
        // player's offset lifted the hair of each NPC RaceMenu was opened on. Until then it writes nothing.
        std::atomic<std::int64_t> g_holdUntil{ 0 };  // util::NowMs; a time and not a flag: a script that never answers holds it no longer

        bool Held() { return util::NowMs() < g_holdUntil.load(); }

        void Release() { g_holdUntil = 0; }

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

        using util::Hex;  // shared: include/Util.h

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

        // ---- 0.5.59: hook-only mode (Hair Positioner's own script) ----------------------------------------------------
        constexpr const char* kKey = "HairPositioner";  // the script's body morph key
        constexpr const char* kPresent = "HPOS_Present";  // its "values stored" flag
        constexpr const char* kScript = "RaceMenuHairPositioner";
        using Values = std::vector<std::pair<std::string, float>>;

        RE::TESQuest*    g_quest = nullptr;  // the quest its script is attached to
        bool             g_searched = false;
        bool             g_patched = false;  // the patched script (has _npcAllowed) - it does the work itself
        std::atomic<bool> g_busy{ false };   // a re-apply / session end is running
        std::deque<RE::FormID> g_queue;      // NPCs waiting for a re-apply (g_lock)
        std::atomic<bool> g_waiting{ false };  // the queue looks again once the game is ready

        // A swap that is on: the player's real store values (while the store holds an NPC's) / the DLL still on an NPC.
        struct Swap
        {
            bool       storeSwapped = false;
            bool       dllOnNpc = false;
            Values     player;  // the player's real values (only while storeSwapped)
            RE::FormID npc = 0;
        };
        Swap   g_swap;    // g_lock
        Values g_repair;  // from a save made inside a swap: put back after the load (g_lock)
        bool   g_repairPending = false;

        bool HasPresent(const Values& a_values)
        {
            return std::ranges::any_of(a_values, [](const auto& a_v) { return _stricmp(a_v.first.c_str(), kPresent) == 0 && a_v.second > 0.5f; });
        }

        // Values that move hair, beard or gear (not only the "stored" flag every NPC opened in RaceMenu once has).
        bool MovesSomething(const Values& a_values)
        {
            return HasPresent(a_values) && std::ranges::any_of(a_values, [](const auto& a_v) { return util::HairValueMoves(a_v.first, a_v.second); });
        }

        // Main thread: the quest with Hair Positioner's script, and whether it is the patched one.
        void FindScript()
        {
            if (g_searched) {
                return;
            }
            g_searched = true;
            auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy) {
                return;
            }
            for (auto quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                const auto handle = quest ? policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest) : policy->EmptyHandle();
                if (handle == policy->EmptyHandle()) {
                    continue;
                }
                RE::BSSpinLockGuard lock(vm->attachedScriptsLock);
                const auto          it = vm->attachedScripts.find(handle);
                if (it == vm->attachedScripts.end()) {
                    continue;
                }
                for (auto& script : it->second) {
                    auto type = script ? script->type.get() : nullptr;
                    if (!type || !type->GetName() || _stricmp(type->GetName(), kScript) != 0) {
                        continue;
                    }
                    g_quest = quest;
                    const auto* vars = type->GetVariableIter();
                    for (std::uint32_t i = 0; vars && i < type->GetNumVariables(); ++i) {
                        if (vars[i].name.c_str() && _stricmp(vars[i].name.c_str(), "_npcAllowed") == 0) {
                            g_patched = true;
                        }
                    }
                }
            }
            logger::info("HairPos: Hair Positioner's script {} - {}", g_quest ? std::format("on quest {:08X}", g_quest->GetFormID()) : std::string("not found"),
                !g_quest ? std::string("its sliders stay player-only") :
                g_patched ? std::string("the patched one (ShowRaceMenu NPC - Hair Positioner Patch) does the NPC work") :
                            std::string("its own one: this plugin does the NPC work (no patch needed)"));
        }

        bool HookMode()
        {
            FindScript();
            return g_original && g_quest && !g_patched;
        }

        void SetDllActor(RE::Actor* a_actor)
        {
            std::lock_guard lock(g_lock);
            RE::NiPointer<RE::Actor> actor(a_actor && !a_actor->IsPlayerRef() ? a_actor : nullptr);
            if (g_actor != actor) {
                logger::info("HairPos: Hair Positioner now edits {}", actor ? std::format("{} [{:08X}]", actor->GetDisplayFullName(), actor->GetFormID()) :
                                                                                 std::string("the player"));
                g_holdUntil = util::NowMs() + 6000;
            }
            g_actor = actor;
        }

        // Chain steps: the script's BuildTable, then a_fn (StoreAll: plugin -> store, RestoreAll: store -> plugin).
        void AddScriptSteps(Papyrus::Chain& a_chain, const char* a_fn)
        {
            a_chain.Then([](Papyrus::Done a_done) { return g_quest && Papyrus::CallMethod(g_quest, kScript, "BuildTable", a_done); });
            a_chain.Then([fn = std::string(a_fn)](Papyrus::Done a_done) { return g_quest && Papyrus::CallMethod(g_quest, kScript, fn, a_done); });
        }

        // The player's store gets a_values (an NPC's), its real values kept in g_swap. Main / VM thread.
        void SwapIn(RE::Actor* a_npc, const Values& a_values)
        {
            auto  player = RE::PlayerCharacter::GetSingleton();
            const auto mine = RaceSwitch::KeyMorphs(player, kKey);
            RaceSwitch::SetKeyMorphs(player, kKey, a_values);
            std::lock_guard lock(g_lock);
            g_swap.storeSwapped = true;
            g_swap.player = mine;
            g_swap.npc = a_npc ? a_npc->GetFormID() : 0;
        }

        // The player's store back to its real values; returns what it held (the NPC's). Main / VM thread.
        Values SwapOut()
        {
            auto   player = RE::PlayerCharacter::GetSingleton();
            Values held = RaceSwitch::KeyMorphs(player, kKey);
            Values mine;
            {
                std::lock_guard lock(g_lock);
                if (!g_swap.storeSwapped) {
                    return {};
                }
                mine = g_swap.player;
                g_swap.storeSwapped = false;
                g_swap.player.clear();
            }
            RaceSwitch::SetKeyMorphs(player, kKey, mine);
            return held;
        }

        void RunNextApply();

        // Back to the player: the DLL on the player, the player's store -> plugin; then the next queued NPC. Main thread.
        void BackToPlayer(std::string a_why)
        {
            SetDllActor(nullptr);
            auto chain = Papyrus::Chain::Make();
            AddScriptSteps(*chain, "RestoreAll");
            chain->ThenDo([a_why]() {
                {
                    std::lock_guard lock(g_lock);
                    g_swap.dllOnNpc = false;
                    g_swap.npc = 0;
                }
                Release();
                g_busy = false;
                logger::info("HairPos: the player's own Hair Positioner values are on the plugin again ({})", a_why);
                SKSE::GetTaskInterface()->AddTask([]() { RunNextApply(); });
            });
            chain->Run();
        }

        // a_ms later on the main thread.
        void Later(int a_ms, std::function<void()> a_fn)
        {
            std::thread([a_ms, a_fn = std::move(a_fn)]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddTask(a_fn);
            }).detach();
        }

        // An edited NPC's 3D loaded (no session): its values onto its mesh for 1.5 s, then back to the player. Main thread.
        void ApplyNpc(RE::FormID a_id)
        {
            auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
            if (!actor || actor->IsPlayerRef() || !actor->Is3DLoaded() || RealMenu::Active() || !Papyrus::GameReady()) {
                g_busy = false;
                RunNextApply();
                return;
            }
            const auto values = RaceSwitch::KeyMorphs(actor, kKey);
            if (!HasPresent(values)) {
                g_busy = false;
                RunNextApply();
                return;
            }
            logger::info("HairPos: {} [{:08X}] loaded - its Hair Positioner values go onto its mesh (hook mode)", actor->GetDisplayFullName(), a_id);
            SwapIn(actor, values);
            SetDllActor(actor);
            {
                std::lock_guard lock(g_lock);
                g_swap.dllOnNpc = true;
            }
            auto chain = Papyrus::Chain::Make();
            AddScriptSteps(*chain, "RestoreAll");
            chain->ThenDo([]() {
                Release();
                Later(1500, []() {  // HairPositioner.dll applies them (its own timer)
                    SwapOut();
                    if (RealMenu::Active()) {  // a session took over (it waits for g_busy, so this is a safety net)
                        g_busy = false;
                        return;
                    }
                    BackToPlayer("after an NPC's re-apply");
                });
            });
            chain->Run();
        }

        // Main thread: the next queued re-apply, one at a time.
        void RunNextApply()
        {
            if (g_busy.load() || RealMenu::Active()) {
                return;
            }
            if (!Papyrus::GameReady()) {  // still behind a loading screen: the queue is kept
                std::lock_guard lock(g_lock);
                if (!g_queue.empty() && !g_waiting.exchange(true)) {
                    Later(500, []() {
                        g_waiting = false;
                        RunNextApply();
                    });
                }
                return;
            }
            RE::FormID next = 0;
            {
                std::lock_guard lock(g_lock);
                if (g_queue.empty()) {
                    return;
                }
                next = g_queue.front();
                g_queue.pop_front();
            }
            g_busy = true;
            ApplyNpc(next);
        }

        // Main thread, hook mode: a_actor's stored values go onto its mesh when it is its turn.
        void QueueApply(RE::Actor* a_actor)
        {
            if (!a_actor || a_actor->IsPlayerRef() || !HookMode() || !MovesSomething(RaceSwitch::KeyMorphs(a_actor, kKey))) {
                return;
            }
            {
                std::lock_guard lock(g_lock);
                if (g_actor.get() == a_actor) {
                    return;  // Hair Positioner is on it now and does a rebuilt mesh by itself
                }
                if (std::ranges::find(g_queue, a_actor->GetFormID()) == g_queue.end()) {
                    g_queue.push_back(a_actor->GetFormID());
                }
            }
            RunNextApply();
        }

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
                        RequestApply(a_event->formID);  // the patched script
                    } else if (a_event->formID != 0x14) {
                        // Hook mode: any NPC with stored values (checked on the main thread). One whose own look is still to
                        // come gets them after it (LookIsOn): the look brings the values and rebuilds the head.
                        SKSE::GetTaskInterface()->AddTask([id = a_event->formID]() {
                            auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
                            if (actor && !RealMenu::OwnLookComes(actor)) {
                                QueueApply(actor);
                            }
                        });
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // Face sliders vs Hair Positioner's "beard" part (Facial Hair slot = UBE lashes). Its CommitDynamic
        // (Version::commit) writes rest position + offset into the part's FaceGen base ("FOD") every 33 ms in RaceMenu
        // and after a head rebuild (rest positions carried over) - so a face slider's morph on that part (Eye Height ->
        // lashes) was undone at once and stayed undone until a game load. Before each of its writes, what the game
        // changed in the FOD since its last write (a face slider morph / a rebuild with the new face) is added to its
        // rest positions; its own offset still goes on top. Only when its rest positions are the ones it used last
        // time (same record or carried over). 0.4.205: a fresh capture on a new mesh does NOT hold the current shape
        // (a baked FaceGen head's beard differs) - its rest positions are set to the mesh's FOD first.
        using Commit = std::uint64_t (*)(std::byte*, RE::BSGeometry*, RE::BSDynamicTriShape*, const float*);
        Commit g_commit = nullptr;

        // Last write of Hair Positioner per actor + mesh: its rest positions then and what it wrote into the FOD.
        struct LastCommit
        {
            std::vector<float> rest;
            std::vector<float> written;
            RE::BSGeometry*    geom = nullptr;     // the mesh of that write (compared only, never used)
            bool               logged = false;
            bool               freshLogged = false;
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

        // A dynamic hair as Hair Positioner wrote it last. It forgets the rest positions of the player's hair when it is put on an NPC, and
        // back on the player it took the moved hair for them: the offset went on once more with each NPC edited.
        struct LastHair
        {
            std::vector<float> rest, written;  // x, y, z each
        };
        std::unordered_map<RE::BSGeometry*, LastHair> g_hairs;  // g_commitLock; compared by content, the mesh itself is never used

        bool SamePlaces(const float* a_l, const std::vector<float>& a_r)
        {
            return std::equal(a_r.begin(), a_r.end(), a_l, [](float a_x, float a_y) { return std::abs(a_x - a_y) < 1e-3f; });
        }

        // The rest positions of a_rec (hair: not written through its FaceGen base). Empty: none.
        std::span<float> HairRest(std::byte* a_rec)
        {
            if (!a_rec || *reinterpret_cast<std::uint8_t*>(a_rec + g_version->recFod) != 0) {
                return {};
            }
            const auto begin = *reinterpret_cast<float**>(a_rec + g_version->recRest), end = *reinterpret_cast<float**>(a_rec + g_version->recRest + 8);
            return begin && end > begin && (end - begin) % 3 == 0 ? std::span<float>(begin, end) : std::span<float>{};
        }

        // Hooked HP CommitDynamic(record, geometry, dynamic shape, offset).
        std::uint64_t CommitThunk(std::byte* a_rec, RE::BSGeometry* a_geom, RE::BSDynamicTriShape* a_dyn, const float* a_offset)
        {
            if (Held()) {
                return 0;  // not done: it tries again
            }
            const auto hair = a_geom && a_dyn ? HairRest(a_rec) : std::span<float>{};
            if (!hair.empty()) {
                std::lock_guard lock(g_commitLock);
                const auto      last = g_hairs.find(a_geom);
                if (last != g_hairs.end() && last->second.written.size() == hair.size() && SamePlaces(hair.data(), last->second.written) &&
                    !SamePlaces(hair.data(), last->second.rest)) {
                    std::ranges::copy(last->second.rest, hair.begin());
                    static int logged = 0;
                    if (logged++ < 20) {
                        logger::info("HairPos: {} - Hair Positioner took its own moved hair for the start, the real one given back", a_geom->name.c_str());
                    }
                }
            }
            float*        rest = nullptr;
            std::size_t   n = 0;
            float*        fod = nullptr;
            std::string   key;
            if (a_rec && a_geom && *reinterpret_cast<std::uint8_t*>(a_rec + g_version->recFod) != 0) {
                rest = *reinterpret_cast<float**>(a_rec + g_version->recRest);
                const auto end = *reinterpret_cast<float**>(a_rec + g_version->recRest + 8);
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
            const auto data = !hair.empty() ? static_cast<const float*>(a_dyn->GetDynamicTrishapeRuntimeData().dynamicData) : nullptr;
            if (data && a_dyn->GetTrishapeRuntimeData().vertexCount == hair.size() / 3) {
                std::lock_guard lock(g_commitLock);
                if (g_hairs.size() > 200) {
                    g_hairs.clear();  // meshes long gone
                }
                auto& last = g_hairs[a_geom];
                last.rest.assign(hair.begin(), hair.end());
                last.written.resize(hair.size());
                for (std::size_t i = 0; i < hair.size() / 3; ++i) {
                    std::copy_n(data + i * 4, 3, last.written.data() + i * 3);
                }
            }
            if (fod && !key.empty()) {
                std::lock_guard lock(g_commitLock);
                auto& last = g_commits[key];
                last.rest.assign(rest, rest + n);
                last.written.assign(fod, fod + n);
                last.geom = a_geom;
            }
            return result;
        }

        // Hooked HP CommitPartition(record, geometry, offset, say why not).
        using CommitPart = std::uint64_t (*)(std::byte*, RE::BSGeometry*, const void*, bool);
        CommitPart g_commitPart = nullptr;

        std::uint64_t CommitPartThunk(std::byte* a_rec, RE::BSGeometry* a_geom, const void* a_offset, bool a_say)
        {
            return Held() ? 0 : g_commitPart(a_rec, a_geom, a_offset, a_say);  // 0 = not done: it tries again
        }

        void HookCommitPart(std::uintptr_t a_module)
        {
            const auto want = Hex(g_version->commitPartBytes);
            const auto target = reinterpret_cast<void*>(a_module + g_version->commitPart);
            if (std::memcmp(target, want.data(), want.size()) != 0 ||
                MH_CreateHook(target, reinterpret_cast<void*>(&CommitPartThunk), reinterpret_cast<void**>(&g_commitPart)) != MH_OK || MH_EnableHook(target) != MH_OK) {
                logger::warn("HairPos: Hair Positioner's other mesh write not hooked - an NPC's hair can jump for a moment when RaceMenu opens on it");
            }
        }

        // Hooks HP's CommitDynamic (bytes checked); without it face sliders don't move a Facial Hair part live.
        void HookCommit(std::uintptr_t a_module)
        {
            const auto want = Hex(g_version->commitBytes);
            auto       target = reinterpret_cast<void*>(a_module + g_version->commit);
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

        // Hooks HairPositioner.dll's player lookup if it is a known version (bytes + its address IDs checked).
        bool HookGetter()
        {
            const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"HairPositioner.dll"));
            if (!module) {
                logger::info("HairPos: HairPositioner.dll not loaded - nothing to do");
                return false;
            }
            const auto is = [module](std::uintptr_t a_rva, const char* a_bytes) {
                const auto want = Hex(a_bytes);
                return std::memcmp(reinterpret_cast<const void*>(module + a_rva), want.data(), want.size()) == 0;
            };
            const auto found = std::ranges::find_if(kVersions, [&](const Version& a_v) {
                return is(a_v.getPlayer, a_v.getPlayerBytes) && is(a_v.playerId, a_v.playerIdBytes);
            });
            if (found == std::end(kVersions)) {
                logger::warn("HairPos: HairPositioner.dll is not version 2.5 or 2.6 (code differs) - its sliders stay player-only");
                return false;
            }
            g_version = found;
            const auto init = MH_Initialize();  // already done by Probe -> MH_ERROR_ALREADY_INITIALIZED
            if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
                logger::error("HairPos: MinHook did not start");
                return false;
            }
            auto target = reinterpret_cast<void*>(module + g_version->getPlayer);
            if (MH_CreateHook(target, reinterpret_cast<void*>(&GetPlayerThunk), reinterpret_cast<void**>(&g_original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::error("HairPos: could not hook HairPositioner.dll's player lookup");
                return false;
            }
            HookCommit(module);
            HookCommitPart(module);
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
        logger::info("HairPos: HairPositioner.dll {} player lookup hooked (NPC support: this plugin, or the patched script if installed)", g_version->name);
    }

    bool KeepScriptOnPlayer(RE::BSScript::Object* a_script)
    {
        return a_script && a_script->type && a_script->type->GetName() && _stricmp(a_script->type->GetName(), kScript) == 0 && HookMode();
    }

    void AddSessionStartSteps(Papyrus::Chain& a_chain, RE::Actor* a_npc)
    {
        FindScript();
        if (!g_original || !g_quest) {
            return;
        }
        if (g_patched) {
            AddFormEventSteps(a_chain, "SRMNPC_HPTarget", a_npc);  // the patched script does it
            return;
        }
        // hook mode: a re-apply / the last session's way back still running -> wait for it (at most 4 s)
        a_chain.Then([](Papyrus::Done a_done) {
            std::thread([a_done]() {
                for (int i = 0; i < 40 && g_busy.load(); ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                SKSE::GetTaskInterface()->AddTask([a_done]() { a_done(RE::BSScript::Variable()); });
            }).detach();
            return true;
        });
        // the player's values into its store first if it has none (else they'd be lost after the session)
        auto seed = std::make_shared<bool>(false);
        a_chain.ThenDo([seed]() {
            SetDllActor(nullptr);
            *seed = !HasPresent(RaceSwitch::KeyMorphs(RE::PlayerCharacter::GetSingleton(), kKey));
        });
        a_chain.Then([seed](Papyrus::Done a_done) { return *seed && Papyrus::CallMethod(g_quest, kScript, "BuildTable", a_done); });
        a_chain.Then([seed](Papyrus::Done a_done) { return *seed && Papyrus::CallMethod(g_quest, kScript, "StoreAll", a_done); });
        auto moves = std::make_shared<bool>(false);  // the plugin's values change with the actor
        a_chain.ThenDo([handle = a_npc->GetHandle(), moves]() {
            auto npc = handle.get();
            if (!npc) {
                return;
            }
            auto values = RaceSwitch::KeyMorphs(npc.get(), kKey);
            const bool own = HasPresent(values);
            if (!own) {
                values = { { kPresent, 1.0f } };  // a fresh NPC starts unchanged (RestoreAll reads 0 = unchanged, scale 1)
            }
            *moves = MovesSomething(values) || MovesSomething(RaceSwitch::KeyMorphs(RE::PlayerCharacter::GetSingleton(), kKey));
            SwapIn(npc.get(), values);
            SetDllActor(npc.get());
            {
                std::lock_guard lock(g_lock);
                g_swap.dllOnNpc = true;
            }
            logger::info("HairPos: session on {} - its Hair Positioner values in the script's store ({}), the player's kept aside", npc->GetDisplayFullName(),
                own ? std::format("{} values", values.size()) : std::string("none yet: starts unchanged"));
        });
        a_chain.Then([moves](Papyrus::Done a_done) { return *moves && Papyrus::CallMethod(g_quest, kScript, "BuildTable", a_done); });
        a_chain.Then([moves](Papyrus::Done a_done) { return *moves && Papyrus::CallMethod(g_quest, kScript, "RestoreAll", a_done); });
        a_chain.ThenDo([]() { Release(); });
    }

    void LookIsOn(RE::Actor* a_npc) { QueueApply(a_npc); }

    void HairShifted(RE::BSGeometry* a_geo, const std::vector<RE::NiPoint3>& a_steps, float a_share)
    {
        std::lock_guard lock(g_commitLock);
        const auto      last = g_hairs.find(a_geo);
        if (last == g_hairs.end() || last->second.rest.size() != a_steps.size() * 3) {
            return;
        }
        for (std::size_t i = 0; i < a_steps.size(); ++i) {
            const float step[3]{ a_steps[i].x * a_share, a_steps[i].y * a_share, a_steps[i].z * a_share };
            for (std::size_t k = 0; k < 3; ++k) {
                last->second.rest[i * 3 + k] += step[k];
                last->second.written[i * 3 + k] += step[k];
            }
        }
    }

    bool CanHaveMoved(RE::Actor* a_actor)
    {
        static const bool there = GetModuleHandleW(L"HairPositioner.dll") != nullptr;
        if (!there || !a_actor) {
            return false;
        }
        const bool player = a_actor->IsPlayerRef();
        bool       edited = player, inPlayersStore = player;
        {
            std::lock_guard lock(g_lock);
            if (player && g_swap.storeSwapped) {
                return !HasPresent(g_swap.player) || MovesSomething(g_swap.player);
            }
            if (!player) {
                edited = g_actor.get() == a_actor;
                inPlayersStore = g_swap.storeSwapped && g_swap.npc == a_actor->GetFormID();
            }
        }
        const auto values = RaceSwitch::KeyMorphs(inPlayersStore ? RE::PlayerCharacter::GetSingleton() : a_actor, kKey);
        return HasPresent(values) ? MovesSomething(values) : edited;
    }

    void SessionEnd(RE::Actor* a_npc)
    {
        FindScript();
        if (!g_original || !g_quest) {
            return;
        }
        if (g_patched) {
            SendFormEvent("SRMNPC_HPEnd", a_npc);
            return;
        }
        bool swapped = false;
        {
            std::lock_guard lock(g_lock);
            swapped = g_swap.storeSwapped;
        }
        if (!swapped) {
            return;
        }
        g_busy = true;
        const auto held = SwapOut();
        if (a_npc && HasPresent(held)) {
            RaceSwitch::SetKeyMorphs(a_npc, kKey, held);  // its values kept on it (re-applied when its 3D loads)
            logger::info("HairPos: {} - its Hair Positioner values kept on it ({} values)", a_npc->GetDisplayFullName(), held.size());
        }
        // its rebuilt head gets its values first (the DLL stays on it), then back to the player
        Later(1500, []() { BackToPlayer("after the session"); });
    }

    void OnSave(SKSE::SerializationInterface* a_intfc)
    {
        Values real;
        bool   inSwap = false;
        {
            std::lock_guard lock(g_lock);
            inSwap = g_swap.storeSwapped || g_swap.dllOnNpc;
            if (g_swap.storeSwapped) {
                real = g_swap.player;
            }
        }
        if (!inSwap) {
            return;
        }
        if (real.empty()) {
            real = RaceSwitch::KeyMorphs(RE::PlayerCharacter::GetSingleton(), kKey);
        }
        // the record: count, then per value: name length, name, value
        if (!a_intfc->OpenRecord(kRepairRecord, 1)) {
            return;
        }
        const auto count = static_cast<std::uint32_t>(real.size());
        a_intfc->WriteRecordData(&count, sizeof(count));
        for (const auto& [name, value] : real) {
            const auto len = static_cast<std::uint32_t>(name.size());
            a_intfc->WriteRecordData(&len, sizeof(len));
            a_intfc->WriteRecordData(name.data(), len);
            a_intfc->WriteRecordData(&value, sizeof(value));
        }
        logger::warn("HairPos: the game saved while Hair Positioner was on an NPC - the player's {} real values kept in the co-save (put back after this save loads)",
            count);
    }

    void OnLoadRecord(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
    {
        if (a_version != 1) {
            return;
        }
        std::uint32_t count = 0;
        if (a_intfc->ReadRecordData(&count, sizeof(count)) != sizeof(count) || count > 4096) {
            return;
        }
        Values values;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint32_t len = 0;
            float         value = 0.0f;
            if (a_intfc->ReadRecordData(&len, sizeof(len)) != sizeof(len) || len > 256) {
                return;
            }
            std::string name(len, '\0');
            if (a_intfc->ReadRecordData(name.data(), len) != len || a_intfc->ReadRecordData(&value, sizeof(value)) != sizeof(value)) {
                return;
            }
            values.emplace_back(std::move(name), value);
        }
        std::lock_guard lock(g_lock);
        g_repair = std::move(values);
        g_repairPending = true;
    }

    void AfterLoad()
    {
        Values repair;
        {
            std::lock_guard lock(g_lock);
            if (!std::exchange(g_repairPending, false)) {
                return;
            }
            repair = std::move(g_repair);
            g_repair.clear();
        }
        // 3 s: Papyrus ready, Hair Positioner's own load done - then the player's real values on the store and the plugin
        Later(3000, [repair]() {
            FindScript();
            if (!g_quest || g_patched) {
                return;
            }
            RaceSwitch::SetKeyMorphs(RE::PlayerCharacter::GetSingleton(), kKey, repair);
            g_busy = true;
            logger::info("HairPos: this save was made while Hair Positioner was on an NPC - the player's {} real values put back", repair.size());
            BackToPlayer("repair after a load");
        });
    }

    void Reset()
    {
        {
            std::lock_guard lock(g_lock);
            g_actor.reset();
            g_edited.clear();
            g_swap = Swap{};  // a loaded game's store is the save's (OnLoadRecord repairs a swapped one)
            g_queue.clear();
        }
        g_busy = false;
        std::lock_guard lock(g_commitLock);  // a loaded game's meshes are new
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
