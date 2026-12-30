// HeadBuild - the game's head build: baked head or built head, and rebuilding it after a change.

#include "Internal.h"

namespace RealMenu
{
    // An NPC with no
    // skee preset gets her baked FaceGen head on every rebuild (skee UsePreprocessedHead true, no race overlay) -
    // the menu's Face Part / preset parts only showed after Done. After the session's first edit her baked head
    // is refused, so the game builds it from her current parts (the same path as with a skee preset / after Done).
    struct BakedHeadSkip
    {
        static bool Thunk(RE::TESNPC* a_npc, void* a_out, void* a_arg)
        {
            if (g_active && g_sessionEdited && a_npc && !BakedHeadWanted(a_npc)) {  // her original head is wanted
                if (auto npc = SessionNpc(); npc) {
                    auto base = npc->GetActorBase();
                    if (base && (a_npc == base || a_npc == base->faceNPC)) {
                        static bool logged = false;
                        if (!logged) {
                            logged = true;
                            logger::info("RealMenu: its baked FaceGen head skipped in the session - head built from its current parts (logged once)");
                        }
                        return false;
                    }
                }
            }
            return Original(a_npc, a_out, a_arg);
        }
        static inline bool (*Original)(RE::TESNPC*, void*, void*) = nullptr;
    };

    // Hooks the baked FaceGen head load at its start (bytes checked).
    void HookBakedHead()
    {
        const auto                addr = Addr::Game(kLoadBakedHead);
        std::vector<std::uint8_t> bytes;
        for (std::string_view hex = Addr::Expect(kLoadBakedHead, kLoadBakedHeadBytes); hex.size() >= 2; hex.remove_prefix(2)) {
            bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
        }
        const auto init = MH_Initialize();
        if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
            logger::warn("RealMenu: baked head load not as expected (another mod hooks it?) - an NPC with no preset shows its baked head until Done");
            return;
        }
        if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&BakedHeadSkip::Thunk),
                reinterpret_cast<void**>(&BakedHeadSkip::Original)) != MH_OK ||
            MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
            logger::warn("RealMenu: baked head load could not be hooked - an NPC with no preset shows its baked head until Done");
            return;
        }
        logger::info("RealMenu: baked head load hooked - in a session its edited head parts show before Done");
    }

    // Main thread (0.4.46): only a_npc's head rebuilt from her TESNPC (face morphs / parts) - flags Head | Face, then
    // Update3DModel (the game's head build, no body / skin reload). False if she has no middle-high process.
    bool RebuildHead(RE::Actor* a_npc)
    {
        auto process = a_npc->GetActorRuntimeData().currentProcess;
        if (!process || !process->middleHigh) {
            return false;
        }
        process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kHead);
        process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kFace);
        process->Update3DModel(a_npc);
        return true;
    }

    // After the last Weight / face slider change (0.4.42 - 0.4.46): Weight (0.25 s): her 3D rebuilt (neck fits the
    // weight); face sliders (0.15 s): only her head rebuilt (0.4.46, smaller hitch), full rebuild if that fails.
    void RebuildLater(const char* a_what, bool a_headOnly)
    {
        static std::atomic<std::uint32_t> tickets[2]{};  // own wait per kind: a face slider keeps Weight's rebuild
        auto&                             ticket = tickets[a_headOnly ? 1 : 0];
        const auto                        mine = ++ticket;
        std::thread([&ticket, mine, a_what, a_headOnly]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_headOnly ? 150 : 250));
            if (ticket != mine || !g_active) {
                return;
            }
            SKSE::GetTaskInterface()->AddTask([a_what, a_headOnly]() {
                auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                if (!npc) {
                    return;
                }
                SyncMappedFace(npc->GetActorBase());  // else skee puts its old face values back (0.4.44)
                if (a_headOnly && RebuildHead(npc.get())) {
                    static bool logged = false;
                    if (!logged) {
                        logged = true;
                        logger::info("RealMenu: {} changed - its head is rebuilt (logged once)", a_what);
                    }
                    WatchLiveTint();
                    return;
                }
                logger::info("RealMenu: {} changed - it is rebuilt", a_what);
                npc->DoReset3D(true);
                WatchLiveTint();
            });
        }).detach();
    }

    // The Weight slider's neck morph (0.4.65): runs on her face like on the player's, then her face node is
    // refreshed onto the mesh (432550, as the main loop does for the player) - no full rebuild. The body part of
    // the handler (Update3DModel flags 0x13) already runs on her. 0.4.41-0.4.64 skipped it and rebuilt her.
    // The menu's delta (old - new) is FLT_MAX on the first change (the slider's old value is never set: the open-time
    // apply is skipped, 0.4.3) - that broke her face in 0.4.40. Then the delta comes from her own weight:
    // g_neckWeight (declared at the top) = her weight her face's neck was last morphed / built for.
    std::uint32_t g_neckSteps = 0;  // diagnostic (0.4.78): our part of a Weight step in this session
    double        g_neckMs = 0.0, g_neckMaxMs = 0.0, g_neckRefreshMs = 0.0;

    // 0.3 s after the last face slider change (0.4.64): her face / weight into skee's preset in memory (no rebuild),
    // so a later head build (hair, Weight, Done) keeps the session's face sliders (0.4.44).
    void SyncFaceLater()
    {
        static std::atomic<std::uint32_t> ticket{};
        const auto                        mine = ++ticket;
        std::thread([mine]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            if (ticket != mine || !g_active) {
                return;
            }
            SKSE::GetTaskInterface()->AddTask([]() {
                auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
                if (npc) {
                    SyncMappedFace(npc->GetActorBase());
                    ShapeSnapshot(npc.get());  // the baked head's shape with this slider edit
                }
            });
        }).detach();
    }

    // Right before the session NPC's head is built, after a change: the extra parts of its head parts are in the list too (the skull of the
    // Mal0 race, Zentreya's horns). The game builds what is in the list and nothing more, and neither the list a race change makes nor the
    // one RaceMenu makes when it loads a look (the race's default parts, those it wears already are not put on again) names them.
    void ExtraPartsForBuild(RE::TESNPC* a_npc)
    {
        const auto actor = g_active && g_sessionEdited ? SessionNpc() : RE::NiPointer<RE::Actor>();
        if (!actor || actor->GetActorBase() != a_npc || !a_npc) {
            return;
        }
        const bool overlay = a_npc->HasOverlays();
        const auto count = overlay ? static_cast<std::size_t>(a_npc->GetNumBaseOverlays()) : static_cast<std::size_t>(std::max<int>(a_npc->numHeadParts, 0));
        const auto list = overlay ? a_npc->GetBaseOverlays() : a_npc->headParts;
        if (!list || count == 0 || count > 127) {
            return;
        }
        std::vector<RE::BGSHeadPart*> parts(list, list + count);
        const auto                    own = OwnPartsOf(a_npc);
        std::string                   added;
        for (std::size_t i = 0; i < parts.size(); ++i) {  // grows: an extra part can have extra parts
            const auto part = parts[i];
            if (!part || (own && std::ranges::find(*own, part) != own->end())) {
                continue;  // its own look stays as its mod made it
            }
            for (const auto extra : part->extraParts) {
                if (extra && extra != g_fittedLashes && std::ranges::find(parts, extra) == parts.end()) {
                    parts.push_back(extra);
                    added += std::format(" {}", extra->GetFormEditorID() ? extra->GetFormEditorID() : "?");
                }
            }
        }
        if (added.empty() || parts.size() > 127) {
            return;
        }
        if (overlay) {
            const auto at = Addr::Game(kSetBaseOverlays);
            const auto bytes = Hex(Addr::Expect(kSetBaseOverlays, kSetBaseOverlaysBytes));
            if (!Addr::Supported() || std::memcmp(reinterpret_cast<const void*>(at), bytes.data(), bytes.size()) != 0) {
                return;
            }
            REL::Relocation<void (*)(RE::TESNPC*, RE::BGSHeadPart**, std::uint32_t)> setOverlays{ at };
            setOverlays(a_npc, parts.data(), static_cast<std::uint32_t>(parts.size()));  // the game copies the array
        } else {
            SetRecordParts(a_npc, parts);
        }
        static int logged = 0;
        if (logged < 40) {
            ++logged;
            logger::info("RealMenu: {} - extra parts put on its head ({}):{}", actor->GetDisplayFullName(), overlay ? "race change" : "look loaded", added);
        }
    }

    // Head build 3BCAB0 (npc, out, ?) - its start hooked (0.4.204): an NPC whose baked head is wanted gets it
    // loaded here, before skee's UsePreprocessedHead (a mapped preset) or a race overlay sends her to a runtime build.
    struct HeadBuild
    {
        static std::uint64_t Thunk(RE::TESNPC* a_npc, void* a_out, void* a_arg)
        {
            auto race = a_npc ? a_npc->race : nullptr;
            // the race's FaceGen head flag, as 3BCAB0 reads it (+0x108 bit 1)
            if (race && (*reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const std::byte*>(race) + 0x108) & 2) &&
                BakedHeadWanted(a_npc)) {
                auto load = BakedHeadSkip::Original ? BakedHeadSkip::Original :
                                                      reinterpret_cast<bool (*)(RE::TESNPC*, void*, void*)>(Addr::Game(kLoadBakedHead));
                // a head detached from its template face (open,
                // DetachTemplateFace) loads the TEMPLATE's baked head - faceNPC is null then, and the NPC's own file
                // (EudoraFernFollwer.esp 00000D64.nif) is the follower's old face, not the SkyPatcher look (800)
                auto face = TemplateOf(a_npc);
                if (load(face ? face : a_npc, a_out, a_arg)) {
                    {
                        std::lock_guard lock(g_bakedShownLock);
                        g_bakedShown.insert(a_npc);
                    }
                    ShapeOnHeadBuild(a_npc, true);
                    ExpressionsOnBakedLater(a_npc);
                    static RE::TESNPC* last = nullptr;  // log changes only
                    if (std::exchange(last, a_npc) != a_npc) {
                        logger::info("RealMenu: {} [{:08X}] - its head is its original: baked FaceGen head loaded (not built at runtime)",
                            a_npc->GetName() ? a_npc->GetName() : "?", a_npc->GetFormID());
                    }
                    return 1;
                }
            }
            {
                std::lock_guard lock(g_bakedShownLock);  // a runtime build (or another race's FaceGen head)
                g_bakedShown.erase(a_npc);
            }
            ExtraPartsForBuild(a_npc);
            for (std::int8_t i = 0; a_npc && a_npc->headParts && i < a_npc->numHeadParts; ++i) {
                MakePartMeshes(a_npc->headParts[i]);
            }
            Probe::HeapCheck("before a head build");
            // Its baked FaceGen hair as its hair part's mesh for this build only (PrepareBakedHair)
            KeepFaceEmpty("head build");
            if (a_npc && IsEmptyFace(a_npc->faceData) && WithMappedPreset(a_npc, [](std::byte*) {})) {
                OwnFaceData(a_npc);  // skee writes the look it keeps for it in this build
            }
            LashesForBuild(a_npc);
            MouthForBuild(a_npc);
            bool       mustLock = false;
            const auto swaps = HairSwapsFor(a_npc, mustLock);
            std::unique_lock build(g_hairBuildLock, std::defer_lock);
            if (mustLock) {
                build.lock();
            }
            std::vector<std::pair<RE::BGSHeadPart*, std::string>> back;
            for (const auto& [part, model] : swaps) {
                back.emplace_back(part, part->GetModel() ? part->GetModel() : "");
                part->SetModel(LoadableMesh(model).c_str());
            }
            const auto result = Original(a_npc, a_out, a_arg);
            for (auto it = back.rbegin(); it != back.rend(); ++it) {
                it->first->SetModel(it->second.c_str());
            }
            if (build.owns_lock()) {
                build.unlock();
            }
            Probe::HeapCheck("after a head build (game + skee)");
            ShapeOnHeadBuild(a_npc, false);  // its FaceGen head shape as sculpt
            PartTexturesAfterHeadBuild(a_npc);  // head part texture sets after a runtime head build
            KeepDoneTintAfterHeadBuild(a_npc);  // the menu's colours after Done until the preset's file is on
            FreshTintAfterBuild(a_npc ? a_npc->GetFormID() : 0);  // a Lazy Follower's old colours file replaced
            return result;
        }
        static inline std::uint64_t (*Original)(RE::TESNPC*, void*, void*) = nullptr;
    };

    // Hooks the head build at its start (bytes checked; skee patches it further in, at +0x58 / +0x81).
    void HookHeadBuild()
    {
        const auto                addr = Addr::Game(kHeadBuild);
        std::vector<std::uint8_t> bytes;
        for (std::string_view hex = Addr::Expect(kHeadBuild, kHeadBuildBytes); hex.size() >= 2; hex.remove_prefix(2)) {
            bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(0, 2)), nullptr, 16)));
        }
        const auto init = MH_Initialize();
        if (!Addr::Supported() || (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            std::memcmp(reinterpret_cast<const void*>(addr), bytes.data(), bytes.size()) != 0) {
            logger::warn("RealMenu: head build not as expected (another mod hooks it?) - an NPC back to its own head is built at runtime");
            return;
        }
        if (MH_CreateHook(reinterpret_cast<void*>(addr), reinterpret_cast<void*>(&HeadBuild::Thunk),
                reinterpret_cast<void**>(&HeadBuild::Original)) != MH_OK ||
            MH_EnableHook(reinterpret_cast<void*>(addr)) != MH_OK) {
            logger::warn("RealMenu: head build could not be hooked - an NPC back to its own head is built at runtime");
            return;
        }
        logger::info("RealMenu: head build hooked - an NPC whose head is its plugin's again gets its baked FaceGen head");
    }
}
