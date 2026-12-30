// Erin - ErinRace (another author's mod): its extra presets, head parts, face shapes and skins on an actor whose race changes, and the
// player's own ones for the save.

#include "Internal.h"

namespace RaceSwitch
{
    namespace
    {
        // MuErinRace's interface (ERIN::ErinRaceInterface, asked like Lazy Followers NG does: SKSE message 'MUER'
        // to "MuErinRace", it writes the pointer). vtable [1] version, [3] LoadErinExtraPresetForActor(actor, path) ->
        // bool (path relative to Data/SKSE/Plugins), [5] re-verify the actor (Erin keeps its "is Erin" answer per actor).
        void*                   g_erin = nullptr;

        // Skyrim 1.7.104: ErinRace crashes on an empty entry in the head part list the game keeps for a race-changed NPC, and
        // entries go empty some time after an Erin preset went on. Kept clean, Erin presets work there (as Lazy Followers
        // NG does); the only 1.7 version it was tested on.
        bool ErinNeedsCleanList()
        {
            static const bool on = REL::Module::get().version() == REL::Version(1, 7, 104, 0);
            return on;
        }

        // Main thread, before an Erin preset goes on a_actor: its list cleaned now, then ~100 times a second for as long as it is
        // loaded and on an Erin race.
        void WatchErinParts(RE::Actor* a_actor, std::string_view a_why)
        {
            static std::set<RE::FormID> watched;  // main thread
            static bool                 running = false;
            if (!ErinNeedsCleanList() || !a_actor || a_actor->IsPlayerRef()) {
                return;
            }
            auto base = a_actor->GetActorBase();
            logger::info("RaceSwitch: {} - Erin preset goes on {} [{:08X}] (race-change list: {} parts, {} empty taken out)", a_why,
                a_actor->GetDisplayFullName(), a_actor->GetFormID(), base && base->HasOverlays() ? base->GetNumBaseOverlays() : 0,
                RealMenu::CleanOverlayParts(base));
            watched.insert(a_actor->GetFormID());
            if (std::exchange(running, true)) {
                return;
            }
            std::thread([]() {
                auto busy = std::make_shared<std::atomic<bool>>(false);
                auto done = std::make_shared<std::atomic<bool>>(false);
                while (!*done) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    if (busy->exchange(true)) {
                        continue;  // the game did not get to the last one yet
                    }
                    SKSE::GetTaskInterface()->AddTask([busy, done]() {
                        std::erase_if(watched, [](RE::FormID a_id) {
                            auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
                            auto race = actor && actor->Is3DLoaded() ? actor->GetRace() : nullptr;
                            if (!race || !IsErinRace(race->GetFormID())) {
                                return true;
                            }
                            if (const auto gone = RealMenu::CleanOverlayParts(actor->GetActorBase()); gone > 0) {
                                static int logged = 0;
                                if (logged++ < 60) {
                                    logger::info("RaceSwitch: {} [{:08X}] - {} empty head part entries taken out (ErinRace would crash on them)",
                                        actor->GetDisplayFullName(), a_id, gone);
                                }
                            }
                            return false;
                        });
                        if (watched.empty()) {
                            running = false;
                            *done = true;
                        }
                        *busy = false;
                    });
                }
            }).detach();
        }
        constexpr std::uint32_t kErinRequest = 'MUER';
        constexpr std::uint32_t kErinMinVersion = 6;
    }

    // An ErinRace race (ErinRace.esm or an "ErinRace..." editor ID, like Lazy Followers NG checks).
    bool IsErinRace(RE::FormID a_race)
    {
        auto race = RE::TESForm::LookupByID<RE::TESRace>(a_race);
        if (!race) {
            return false;
        }
        auto       file = race->GetFile(0);
        const auto id = race->GetFormEditorID();
        return (file && _stricmp(file->fileName, "ErinRace.esm") == 0) || (id && _strnicmp(id, "ErinRace", 8) == 0);
    }

    // 0.4.132 (user 2026-11-19: Ciel back on Erin had no Erin preset - skin etc. - until Lazy Followers' Apply; before
    // LF NG 1.3.2 its snap-back loaded it by chance): main thread, 1.5 s after a change to an Erin race in a RaceMenu
    // NPC session (after the look load + RaceMenu's slider reload), her Lazy Followers Erin preset .ini is loaded
    // with Erin's own call, the way Lazy Followers does it. Nothing for a non-LF NPC or one without an Erin preset.
    // 0.4.160 (user video 2026-11-20 09-19-54: Ciel's eyes right after her saved Erin look loaded, blank white 1 s
    // later = this preset load: Ciel_Erin _CBBE 3BA.ini (ErinRace - Overwrite, 2026-11-14) has eye tint 2|0|1
    // ffffffff): only on a first visit to Erin - a saved Erin look (this session's or kept in the save) already
    // carries her Erin eyes / parts, the preset on top painted the eyes over. 0.4.162 (user video 2026-11-20
    // 09-42-35: wrong Erin skin texture after 0.4.160 - ErinRace.log 'Registered Erin Skin -1' everywhere; ErinRace
    // drops her skin while she is on another race): with a saved look ONLY the preset's skin is loaded.
    void ErinPresetLater(const Key& a_key, int a_ticket, bool a_savedLook)
    {
        auto actor = Target();
        if (!g_erin || !RealMenu::Active() || !actor || actor->IsPlayerRef() || !IsErinRace(a_key.race)) {
            return;
        }
        const auto preset = RealMenu::LfErinPresetOf(actor.get());
        if (preset.empty()) {
            // no Lazy Follower: the Erin extra preset it had on before it left Erin in this session (ErinRace drops the skin)
            if (a_savedLook) {
                std::thread([a_key, a_ticket]() {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                    SKSE::GetTaskInterface()->AddTask([a_key, a_ticket]() {
                        auto       actor = Target();
                        const auto now = KeyOf(actor.get());
                        if (a_ticket == g_ticket.load() && now && *now == a_key && RealMenu::Active() &&
                            LoadErinText(actor.get(), RealMenu::SessionErinPreset(), "back on Erin")) {
                            RealMenu::RebuildSessionNpcSoon("Erin extra preset");
                        }
                    });
                }).detach();
            }
            return;
        }
        std::thread([a_key, a_ticket, preset, a_savedLook]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            SKSE::GetTaskInterface()->AddTask([a_key, a_ticket, preset, a_savedLook]() {
                auto       actor = Target();
                const auto now = KeyOf(actor.get());
                auto       ui = RE::UI::GetSingleton();
                if (a_ticket != g_ticket.load() || !now || *now != a_key || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME) ||
                    !actor->Is3DLoaded()) {
                    logger::info("RaceSwitch: {} - Erin preset {} not loaded (changed again / menu closed)", KeyText(a_key), preset);
                    return;
                }
                const auto path = "ErinRace\\Preset\\" + preset;
                auto       vtbl = *reinterpret_cast<void***>(g_erin);
                WatchErinParts(actor.get(), "race change to Erin");
                if (a_savedLook) {
                    // vtbl[7] LoadErinExtraPresetForActor(actor, path, mask), mask 2 = skin (SkinID) only
                    // (Lazy Followers NG lf-internals); no re-verify [5] - her eyes / extra tints stay the saved look's.
                    reinterpret_cast<void (*)(void*, RE::Actor*, const char*, std::uint32_t)>(vtbl[7])(g_erin, actor.get(), path.c_str(), 2);
                    logger::info("RaceSwitch: {} - its saved Erin look came back: only the Erin skin of {} loaded (eyes / tints kept)",
                        KeyText(a_key), preset);
                    return;
                }
                reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, actor.get());
                const bool ok = reinterpret_cast<bool (*)(void*, RE::Actor*, const char*)>(vtbl[3])(g_erin, actor.get(), path.c_str());
                logger::info("RaceSwitch: {} - its Lazy Followers Erin preset {} loaded: {} (false can still be loaded - see ErinRace.log)",
                    KeyText(a_key), preset, ok);
                // ErinRace shows its skin at once, but its face shape and colours only at the next head build. Not in 0.25 s:
                // the new skin on the old face shape has no eye lines until then.
                RealMenu::RebuildSessionNpcNow("Erin preset");
            });
        }).detach();
    }

    namespace
    {
        // RaceMenuErin's
        // slider calls Papyrus ErinRace.LoadExtraPreset(name) - no actor; its native MuErinRace+219F30 loads onto the
        // PLAYER (REA 2026-11-25: LoadErinExtraPresetFile +275F70 with Erin's preset manager only). In a RaceMenu NPC
        // session the picked preset goes onto HER through Erin's interface instead ([5] re-verify, [3] load for actor,
        // like a first visit to Erin above). SaveExtraPreset stays the player's (no actor version in the interface).
        constexpr std::uintptr_t kErinLoadExtraPreset = 0x219F30;  // MuErinRace.dll 1.4.28 RVA
        constexpr const char*    kErinLoadExtraPresetBytes = "48895C2408" "4889742418" "57" "4881EC80000000";

        // Papyrus native ErinRace.LoadExtraPreset (static, string by value: the callee frees it - same here).
        struct ErinLoadExtraPresetHook
        {
            static bool Thunk(void* a_tag, RE::BSFixedString a_name)
            {
                auto actor = RealMenu::Active() ? RealMenu::SessionActor() : nullptr;
                if (!actor || actor->IsPlayerRef() || !g_erin) {
                    return Original(a_tag, a_name);
                }
                const std::string name = a_name.c_str() ? a_name.c_str() : "";
                if (name.empty()) {
                    return false;
                }
                const auto handle = actor->GetHandle();
                SKSE::GetTaskInterface()->AddTask([handle, name]() {
                    auto actor = handle.get();
                    if (!actor || !RealMenu::Active() || !actor->Is3DLoaded()) {
                        logger::info("RaceSwitch: Erin extra preset {} not loaded on it (session closed / no 3D)", name);
                        return;
                    }
                    const auto path = "ErinRace\\Preset\\" + name;
                    SkinTrace::Dump3D(actor.get(), "Erin extra preset " + name + " (before)");  // eyes / skin before vs after
                    SkinTrace::Dump3DLater(handle, "2 s after Erin extra preset " + name, 2000);
                    auto       vtbl = *reinterpret_cast<void***>(g_erin);
                    WatchErinParts(actor.get(), "Erin Extra Preset Load");
                    reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, actor.get());
                    const bool ok = reinterpret_cast<bool (*)(void*, RE::Actor*, const char*)>(vtbl[3])(g_erin, actor.get(), path.c_str());
                    RealMenu::NoteErinPreset(name);  // kept in its look at Done
                    RealMenu::NoteEdit("Erin extra preset");
                    logger::info("RaceSwitch: Erin Extra Preset Load in a session - {} loaded on {} [{:08X}], not the player: {} (see ErinRace.log)",
                        name, actor->GetDisplayFullName(), actor->GetFormID(), ok);
                    // The interface load only
                    // registers it in ErinRace (log 'Registered Erin Skin 20', 'Extra preset ... Loaded'); ErinRace puts
                    // skin / tri morphs on the mesh at her next head build ('Facegen NiNode Update' -> 'Re do tri
                    // morphs'), which came only at Done. Her rebuild now follows the load, like after Weight.
                    RealMenu::RebuildSessionNpcSoon("Erin extra preset");
                });
                return true;
            }
            static inline bool (*Original)(void*, RE::BSFixedString) = nullptr;
        };

        // Hooks MuErinRace's LoadExtraPreset native (bytes checked: version 1.4.28's code only).
        void HookErinExtraPreset()
        {
            const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"MuErinRace.dll"));
            if (!module) {
                return;
            }
            const auto bytes = Hex(kErinLoadExtraPresetBytes);
            const auto target = reinterpret_cast<void*>(module + kErinLoadExtraPreset);
            if (std::memcmp(target, bytes.data(), bytes.size()) != 0) {
                logger::warn("RaceSwitch: ErinRace's LoadExtraPreset not as in 1.4.28 - Erin Extra Preset Load stays the player's in NPC sessions");
                return;
            }
            const auto init = MH_Initialize();
            if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                MH_CreateHook(target, reinterpret_cast<void*>(&ErinLoadExtraPresetHook::Thunk),
                    reinterpret_cast<void**>(&ErinLoadExtraPresetHook::Original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RaceSwitch: ErinRace's LoadExtraPreset could not be hooked");
                return;
            }
            logger::info("RaceSwitch: Erin Extra Preset Load hooked - in an NPC session it loads on it");
        }

        // 0.4.267 (user 2026-12-02, videos 19-52-48 / 21-12-28: Ciel two Erin heads / lashes / brows after Reset Lazy
        // Follower from another race; Frida watchpoint 21:12:57: written by MuErinRace+1E10C2): ErinRace's
        // HeadPartManager::ChangeTriMorph (+1E03A0) keeps per actor (map this+6D8, key form ID) the list of its head part
        // copies and copies that list over the record's head parts whenever the COUNT is the same - it never checks the
        // parts. After a reset the record has its own parts again, same count, so the old list (copies of an earlier
        // look, two heads) came back. Now, before each ChangeTriMorph: if a cached part is not the record's part or
        // ErinRace's copy of it (by editor ID "ErinMorphs<n>_<original>*<n>"), the cached list is emptied (end = begin)
        // and ErinRace builds it again from the record, as it does after any count change.
        constexpr std::uintptr_t kErinChangeTriMorph = 0x1E03A0;  // MuErinRace.dll 1.4.28 RVA
        constexpr const char*    kErinChangeTriMorphBytes = "48895C2420" "5556574154415541564157" "488DAC24E0FBFFFF";
        constexpr std::uintptr_t kErinTriMapFind = 0x1FDE00;  // unordered_map<FormID, ...>::find -> node (value at +0x18)
        constexpr const char*    kErinTriMapFindBytes = "48895C2418" "48896C2420" "565741564883EC30";

        // A head part's original editor ID: an ErinRace copy gives the part it was copied from.
        std::string_view ErinBaseId(RE::BGSHeadPart* a_part)
        {
            const std::string_view id = a_part ? a_part->GetFormEditorID() : "";
            const auto             star = id.rfind('*');
            const auto             under = id.find('_');
            if (!id.starts_with("ErinMorphs") || star == std::string_view::npos || under == std::string_view::npos || under + 1 >= star) {
                return id;
            }
            return id.substr(under + 1, star - under - 1);
        }

        // After Reset Lazy Follower back to Erin the head part
        // list was right (one head *45) but the face stayed broken (mouth open, eyes rolled) until the user did console
        // disable / enable. Her 3D was built at the reset, BEFORE ErinRace made its copies (~4 s later); nothing builds it
        // again. Now one disable / enable (what fixed it by hand). 0.4.270 (user video 01-56-10: 'slow', face right only
        // ~10 s after the reset): no longer after ErinRace's copies (+1 s, then ErinRace's setup ran a second time) but
        // right after the reset's Erin skin load (~1.8 s); the fresh load gets ErinRace's normal setup once, like a game
        // load. 10 s fallback if the skin load did not run. Only for the actor of that reset (g_freshPending), once.
        std::atomic<RE::FormID> g_freshPending{ 0 };

        // Disable + enable of a_id a_delayMs from now, if it is still the pending actor (any thread).
        void ReloadAfterErinSetup(RE::FormID a_id, std::string a_why, int a_delayMs = 1000)
        {
            RE::FormID expected = a_id;
            if (a_id == 0 || !g_freshPending.compare_exchange_strong(expected, 0)) {
                return;  // not pending (done already / another actor)
            }
            std::thread([a_id, why = std::move(a_why), a_delayMs]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_delayMs));
                SKSE::GetTaskInterface()->AddTask([a_id, why]() {
                    auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
                    if (!actor || !actor->Is3DLoaded() || actor->IsDisabled()) {
                        return;
                    }
                    logger::info("RaceSwitch: {} [{:08X}] disabled / enabled once ({}) - its 3D built fresh, ErinRace's setup runs on it",
                        actor->GetDisplayFullName(), a_id, why);
                    auto chain = Papyrus::Chain::Make();
                    chain->Then([actor](Papyrus::Done d) { return Papyrus::CallMethod(actor, "ObjectReference", "Disable", d, false); });
                    chain->Then([actor](Papyrus::Done d) { return Papyrus::CallMethod(actor, "ObjectReference", "Enable", d, false); });
                    chain->Run();
                });
            }).detach();
        }

        // MuErinRace HeadPartManager::ChangeTriMorph(triName, actor, force).
        struct ErinChangeTriMorphHook
        {
            static std::uint64_t Thunk(void* a_manager, void* a_triName, RE::Actor* a_actor, std::uint64_t a_force)
            {
                DropStaleCache(a_manager, a_actor);
                const auto result = Original(a_manager, a_triName, a_actor, a_force);
                DoublesAfter(a_manager, a_actor);
                return result;
            }

            // 0.4.270 (user video 2026-12-03 01-56-10, Skin3D 01:56:33: heads *3 + *24 again after ErinRace's own rebuild;
            // colourless lashes): ErinRace's rebuild (cache count != record count) can itself put old copies next to new
            // ones - the check before the call never sees that. After the call the record is checked again; when parts
            // were taken out, ErinRace's cached list is set to the clean record (shrunk in place: raw pointers, capacity
            // kept), so its next copy over the record keeps it clean.
            static void DoublesAfter(void* a_manager, RE::Actor* a_actor)
            {
                auto npc = a_actor && a_manager && Find ? a_actor->GetActorBase() : nullptr;
                if (!npc || npc->HasOverlays() || !npc->headParts || npc->numHeadParts <= 0 || !DropDoubleParts(npc, a_actor)) {
                    return;
                }
                const std::uint32_t id = a_actor->GetFormID();
                auto                node = Find(reinterpret_cast<std::uint8_t*>(a_manager) + 0x6D8, &id);
                if (!node) {
                    return;
                }
                auto&      begin = *reinterpret_cast<RE::BGSHeadPart***>(node + 0x40);
                auto&      end = *reinterpret_cast<RE::BGSHeadPart***>(node + 0x48);
                const auto count = static_cast<std::ptrdiff_t>(npc->numHeadParts);
                if (!begin || end - begin < count) {
                    return;
                }
                for (std::ptrdiff_t i = 0; i < count; ++i) {
                    begin[i] = npc->headParts[i];
                }
                end = begin + count;
                logger::info("RaceSwitch: ErinRace's cached head parts of {} [{:08X}] set to the cleaned record ({} parts)",
                    a_actor->GetDisplayFullName(), id, count);
            }

            // a copy's serial (the number after its last '*'; 0 for an original).
            static int Serial(RE::BGSHeadPart* a_part)
            {
                const std::string_view id = a_part ? a_part->GetFormEditorID() : "";
                const auto             star = id.rfind('*');
                if (!id.starts_with("ErinMorphs") || star == std::string_view::npos) {
                    return 0;
                }
                int value = 0;
                std::from_chars(id.data() + star + 1, id.data() + id.size(), value);
                return value;
            }

            // the
            // record held OLD ErinRace copies (*2 lashes, *3 head, *4, *21 brows) next to new ones (*23, *24, *42) - two
            // heads. A list that holds one original part twice (as original and / or copies) is cut down to one per
            // original: the original if the list has it (ErinRace copies it again), else the newest copy. Returns true
            // if parts were taken out (the record is compacted in place, count lowered).
            static bool DropDoubleParts(RE::TESNPC* a_npc, RE::Actor* a_actor)
            {
                const auto count = static_cast<int>(a_npc->numHeadParts);
                std::map<std::string, int, std::less<>> keep;  // original editor ID -> slot kept
                for (int i = 0; i < count; ++i) {
                    auto part = a_npc->headParts[i];
                    const auto base = ErinBaseId(part);
                    if (!part || base.empty()) {
                        continue;
                    }
                    auto it = keep.find(base);
                    if (it == keep.end()) {
                        keep.emplace(std::string(base), i);
                        continue;
                    }
                    auto       held = a_npc->headParts[it->second];
                    const auto heldSerial = Serial(held);
                    const auto mySerial = Serial(part);
                    // an original (serial 0) wins; between copies the newest
                    if (heldSerial != 0 && (mySerial == 0 || mySerial > heldSerial)) {
                        it->second = i;
                    }
                }
                std::set<int> kept;
                for (const auto& [base, slot] : keep) {
                    kept.insert(slot);
                }
                std::string dropped;
                int         out = 0;
                for (int i = 0; i < count; ++i) {
                    auto       part = a_npc->headParts[i];
                    const auto base = ErinBaseId(part);
                    if (part && !base.empty() && !kept.contains(i)) {
                        dropped += std::format(" '{}'", part->GetFormEditorID());
                        continue;
                    }
                    a_npc->headParts[out++] = part;
                }
                if (out == count) {
                    return false;
                }
                for (int i = out; i < count; ++i) {
                    a_npc->headParts[i] = nullptr;
                }
                a_npc->numHeadParts = static_cast<std::int8_t>(out);
                logger::info("RaceSwitch: {} [{:08X}] had head parts twice (old + new ErinRace copies) - {} -> {} parts, taken out:{}",
                    a_actor->GetDisplayFullName(), a_actor->GetFormID(), count, out, dropped);
                return true;
            }

            // Empties ErinRace's cached copy list of a_actor when it is not exactly the record's head parts.
            // Exact (pointer per slot), was "same original" - an OLD copy of the same original passed that
            // check, so the old copies came back after a reset (0.4.267 never fired). ErinRace writes its list over the
            // record, so a list that differs from the record means someone else (reset, preset, menu) changed it.
            static void DropStaleCache(void* a_manager, RE::Actor* a_actor)
            {
                auto npc = a_actor && a_manager && Find ? a_actor->GetActorBase() : nullptr;
                if (!npc || npc->HasOverlays() || !npc->headParts || npc->numHeadParts <= 0) {
                    return;  // overlay heads: ErinRace reads another list - left alone
                }
                const bool          cut = DropDoubleParts(npc, a_actor);
                const std::uint32_t id = a_actor->GetFormID();
                auto node = Find(reinterpret_cast<std::uint8_t*>(a_manager) + 0x6D8, &id);
                if (!node) {
                    return;
                }
                auto& begin = *reinterpret_cast<RE::BGSHeadPart***>(node + 0x40);  // value +0x28
                auto& end = *reinterpret_cast<RE::BGSHeadPart***>(node + 0x48);    // value +0x30
                const auto count = static_cast<std::ptrdiff_t>(npc->numHeadParts);
                if (!begin || end - begin != count) {
                    return;  // ErinRace builds it again by itself
                }
                for (std::ptrdiff_t i = 0; i < count; ++i) {
                    auto cached = begin[i];
                    auto own = npc->headParts[i];
                    if (cached == own) {
                        continue;
                    }
                    logger::info("RaceSwitch: ErinRace's cached head parts of {} [{:08X}] are not the record's (slot {}: '{}' cached, record has '{}'{}) - "
                                 "cache emptied, ErinRace makes its copies again from the record",
                        a_actor->GetDisplayFullName(), id, i, cached ? cached->GetFormEditorID() : "none", own ? own->GetFormEditorID() : "none",
                        cut ? ", doubles taken out" : "");
                    end = begin;
                    return;
                }
            }

            static inline std::uint64_t (*Original)(void*, void*, RE::Actor*, std::uint64_t) = nullptr;
            static inline std::uint8_t* (*Find)(void*, const std::uint32_t*) = nullptr;
        };

        // Hooks MuErinRace's ChangeTriMorph (bytes of it and of the map find checked: version 1.4.28's code only).
        void HookErinTriMorph()
        {
            const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"MuErinRace.dll"));
            if (!module) {
                return;
            }
            const auto bytes = Hex(kErinChangeTriMorphBytes);
            const auto findBytes = Hex(kErinTriMapFindBytes);
            const auto target = reinterpret_cast<void*>(module + kErinChangeTriMorph);
            const auto find = reinterpret_cast<void*>(module + kErinTriMapFind);
            if (std::memcmp(target, bytes.data(), bytes.size()) != 0 || std::memcmp(find, findBytes.data(), findBytes.size()) != 0) {
                logger::warn("RaceSwitch: ErinRace's ChangeTriMorph not as in 1.4.28 - its old head part copies are not checked");
                return;
            }
            ErinChangeTriMorphHook::Find = reinterpret_cast<std::uint8_t* (*)(void*, const std::uint32_t*)>(find);
            const auto init = MH_Initialize();
            if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
                MH_CreateHook(target, reinterpret_cast<void*>(&ErinChangeTriMorphHook::Thunk),
                    reinterpret_cast<void**>(&ErinChangeTriMorphHook::Original)) != MH_OK ||
                MH_EnableHook(target) != MH_OK) {
                logger::warn("RaceSwitch: ErinRace's ChangeTriMorph could not be hooked");
                return;
            }
            logger::info("RaceSwitch: ErinRace ChangeTriMorph hooked - an old cached head part list is dropped, not put back");
        }
    }

    // Main thread: the text of an Erin extra preset (.ini, or only a SkinID line) put on a_actor through ErinRace's interface,
    // which reads files only -> written to a file for the call. Shows after the next rebuild of the actor. False: not loaded.
    bool LoadErinText(RE::Actor* a_actor, const std::string& a_text, std::string_view a_why)
    {
        auto race = a_actor ? a_actor->GetRace() : nullptr;
        if (!g_erin || a_text.empty() || !race || !IsErinRace(race->GetFormID()) || !a_actor->Is3DLoaded()) {
            return false;
        }
        if (REL::Module::get().version() >= REL::Version(1, 7, 0, 0) && !ErinNeedsCleanList()) {
            logger::info("RaceSwitch: {} - Erin preset not loaded on this Skyrim 1.7 version (only tested on 1.7.104)", a_why);
            return false;
        }
        WatchErinParts(a_actor, a_why);
        static int      counter = 0;
        const auto      name = std::format("Erin_{}.ini", ++counter);  // a new name each time: nothing kept by path is used again
        const auto      file = std::filesystem::path(LookFiles::kNewLooks) / name;
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::string back;
        if (!WriteFileBytes(PathText(file), a_text) || !ReadFileBytes(PathText(file), back) || back != a_text) {
            std::filesystem::remove(file, ec);
            logger::warn("RaceSwitch: {} - Erin preset not loaded, {} could not be written", a_why, PathText(file));
            return false;
        }
        const auto path = "CharGen\\ShowRaceMenuNPC\\" + name;  // from Data/SKSE/Plugins
        const bool skinOnly = a_text.find("TriMorphType") == std::string::npos && a_text.find("ExtraTint") == std::string::npos &&
                              a_text.find("HeadPart") == std::string::npos;
        auto       vtbl = *reinterpret_cast<void***>(g_erin);
        reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, a_actor);  // checked again: it is Erin now
        if (skinOnly) {
            reinterpret_cast<void (*)(void*, RE::Actor*, const char*, std::uint32_t)>(vtbl[7])(g_erin, a_actor, path.c_str(), 2);
        } else {
            reinterpret_cast<bool (*)(void*, RE::Actor*, const char*)>(vtbl[3])(g_erin, a_actor, path.c_str());
        }
        std::filesystem::remove(file, ec);
        logger::info("RaceSwitch: {} - its Erin {} put on {} [{:08X}]", a_why, skinOnly ? "skin" : "extra preset", a_actor->GetDisplayFullName(),
            a_actor->GetFormID());
        return true;
    }

    namespace
    {
        // A file name in ErinRace's preset folder, used only for the moment of a call.
        constexpr const char* kErinOwnName = "SRMNPC_Player";
        const std::filesystem::path kErinPresetFolder = "Data/SKSE/Plugins/ErinRace/Preset";

        bool PlayerIsErin()
        {
            auto player = RE::PlayerCharacter::GetSingleton();
            auto race = player ? player->GetRace() : nullptr;
            return race && IsErinRace(race->GetFormID());
        }
    }

    std::string PlayerErinText()
    {
        constexpr std::uintptr_t kSaveExtraPreset = 0x21A0B0;  // MuErinRace.dll 1.4.28: Papyrus ErinRace.SaveExtraPreset (the player's, at once)
        const auto               module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"MuErinRace.dll"));
        const auto               bytes = Hex(kErinLoadExtraPresetBytes);  // starts like LoadExtraPreset
        // the load hook is on = its bytes are 1.4.28's
        if (!module || !ErinLoadExtraPresetHook::Original || !PlayerIsErin() ||
            std::memcmp(reinterpret_cast<const void*>(module + kSaveExtraPreset), bytes.data(), bytes.size()) != 0) {
            return {};
        }
        const std::string name = std::string(kErinOwnName) + ".ini";
        std::error_code   ec;
        std::filesystem::create_directories(kErinPresetFolder, ec);
        reinterpret_cast<bool (*)(void*, RE::BSFixedString)>(module + kSaveExtraPreset)(nullptr, RE::BSFixedString(name));
        std::string text;
        for (const auto& file : { name, name + ".ini" }) {
            const auto path = kErinPresetFolder / file;
            if (std::string read; text.empty() && ReadFileBytes(PathText(path), read)) {
                text = std::move(read);
            }
            std::filesystem::remove(path, ec);
        }
        return text;
    }

    bool PutPlayerErinText(const std::string& a_text)
    {
        if (a_text.empty() || !ErinLoadExtraPresetHook::Original || !PlayerIsErin()) {
            return false;
        }
        const std::string name = std::string(kErinOwnName) + ".ini";
        const auto        path = kErinPresetFolder / name;
        std::error_code   ec;
        std::filesystem::create_directories(kErinPresetFolder, ec);
        const bool ok = WriteFileBytes(PathText(path), a_text) && ErinLoadExtraPresetHook::Original(nullptr, RE::BSFixedString(name));
        std::filesystem::remove(path, ec);
        return ok;
    }

    void LoadErinSkinLater(RE::Actor* a_actor, const std::string& a_preset, std::string_view a_why, bool a_updateBody)
    {
        if (!g_erin || !a_actor || a_preset.empty()) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        if (!a_updateBody && a_why == "Reset Lazy Follower") {  // race back to Erin - one fresh 3D after ErinRace's setup
            const RE::FormID id = a_actor->GetFormID();
            g_freshPending = id;
            std::thread([id]() {
                std::this_thread::sleep_for(std::chrono::seconds(10));
                ReloadAfterErinSetup(id, "10 s after the reset");
            }).detach();
        }
        std::thread([handle, preset = a_preset, why = std::string(a_why), a_updateBody]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            SKSE::GetTaskInterface()->AddTask([handle, preset, why, a_updateBody]() {
                auto actor = handle.get();
                auto race = actor ? actor->GetRace() : nullptr;
                if (!actor || !race || !IsErinRace(race->GetFormID()) || !actor->Is3DLoaded()) {
                    logger::info("RaceSwitch: {} - Erin skin of {} not loaded (no Erin race / no 3D)", why, preset);
                    return;
                }
                const auto path = "ErinRace\\Preset\\" + preset;
                auto       vtbl = *reinterpret_cast<void***>(g_erin);
                WatchErinParts(actor.get(), why);
                reinterpret_cast<void (*)(void*, RE::Actor*, const char*, std::uint32_t)>(vtbl[7])(g_erin, actor.get(), path.c_str(), 2);
                // 0.4.255 (user video 2026-12-02 02-07-42, Skin3D 02:08:59: after Reset Lazy Follower the head was face13
                // again but the body kept CatBody / CatHands): the load came after her rebuild, so only the face followed.
                // ErinRace.UpdateSkin(actor) puts the skin on the body too (as the Skin Texture slider path does, 0.4.10).
                // 0.4.264 (user video 2026-12-02 19-13-44, Skin3D 19:15:03: Reset Lazy Follower from Imperial -> TWO Erin
                // heads, 'ErinMorphs1_FemaleHeadErin*3' face13 + '*24' face1 = stretched face): after a race change back to
                // Erin, ErinRace's own setup puts the skin on head and body; an extra UpdateSkin then built a second head.
                // Only when she stayed Erin (a_updateBody).
                if (a_updateBody) {
                    Papyrus::CallStatic("ErinRace", "UpdateSkin", [](const Papyrus::Variable&) {}, actor.get());
                }
                logger::info("RaceSwitch: {} - only the Erin skin of {} loaded{}", why, preset,
                    a_updateBody ? ", body updated (ErinRace.UpdateSkin)" : " (race changed back to Erin: ErinRace's own setup does the body)");
                if (!a_updateBody && why == "Reset Lazy Follower") {
                    ReloadAfterErinSetup(actor->GetFormID(), "right after the reset's Erin skin load", 300);
                }
            });
        }).detach();
    }

    void InitErin()
    {
        void* iface = nullptr;
        auto  messaging = SKSE::GetMessagingInterface();
        if (!messaging || !messaging->Dispatch(kErinRequest, &iface, sizeof(iface), "MuErinRace") || !iface) {
            logger::info("RaceSwitch: Erin race (MuErinRace.dll) not found - no Erin preset after a switch to Erin");
            return;
        }
        auto       vtbl = *reinterpret_cast<void***>(iface);
        const auto version = reinterpret_cast<std::uint32_t (*)(void*)>(vtbl[1])(iface);
        if (version < kErinMinVersion) {
            logger::warn("RaceSwitch: Erin race interface version {} is older than {} - no Erin preset after a switch", version, kErinMinVersion);
            return;
        }
        g_erin = iface;
        logger::info("RaceSwitch: Erin race interface found (version {})", version);
        HookErinExtraPreset();
        HookErinTriMorph();
    }

    // 0.4.188 (user screenshot 2026-11-26: brows pale after Reset NPC; ErinRace.log 01:22:29: 'Tuthul is not erin' at
    // its re-check, then 'Tuthul is erin' again 0.26 s later - while his record still had the race-change leftover -
    // and from then on Erin skin / extra tint on his head parts at every rebuild): ErinRace keeps that answer per actor.
    void ErinReverify(RE::Actor* a_actor, std::string_view a_why)
    {
        if (!g_erin || !a_actor) {
            return;
        }
        auto vtbl = *reinterpret_cast<void***>(g_erin);
        reinterpret_cast<void (*)(void*, RE::Actor*)>(vtbl[5])(g_erin, a_actor);
        logger::info("RaceSwitch: {} - ErinRace asked to check {} [{:08X}] again (it keeps its 'is Erin' answer per actor)", a_why,
            a_actor->GetDisplayFullName(), a_actor->GetFormID());
    }

    // Leave on the player's own Erin: ErinRace's extra data (skin texture, extra colours, eyes - an extra preset
    // .ini) as it was at the start, if another extra preset changed it. After RaceMenu's reload of the look, before Leave closes the menu.
    void StartErinLater(const Key& a_key, int a_ticket)
    {
        std::thread([a_key, a_ticket]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(1200));
            SKSE::GetTaskInterface()->AddTask([a_key, a_ticket]() {
                auto        actor = Target();
                const auto  now = KeyOf(actor.get());
                std::string erin;
                {
                    std::lock_guard lock(g_lock);
                    if (const auto it = g_startErin.find(a_key); it != g_startErin.end()) {
                        erin = it->second;
                    }
                }
                if (a_ticket != g_ticket.load() || !now || *now != a_key || !actor->IsPlayerRef() || erin.empty() || erin == PlayerErinText()) {
                    return;
                }
                logger::info("RaceSwitch: {} - its Erin extras from the start {}", KeyText(a_key), PutPlayerErinText(erin) ? "put back" : "NOT put back");
            });
        }).detach();
    }
}
