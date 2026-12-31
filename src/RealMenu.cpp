// RealMenu - one RaceMenu session on an NPC, from start to end. The other parts are in the RealMenu folder.
//
// Open     checks the NPC, prepares the session, points the player reads at the NPC and opens the menu
// MenuSink sees the menu open and close
// End      puts everything back when the menu has closed
// Install  every hook, once at game start
//
// Where the player reads are: RealMenu/PlayerReads.cpp. What the files share: RealMenu/Internal.h.

#include "RealMenu/Internal.h"
#include "HairFit.h"
#include "PlainHair.h"

namespace RealMenu
{
    // PlayerCharacter tint masks: +0xB18 on 1.6, +0xB10 on 1.5.97 (0.5.109; SE PlayerCharacter is 8 bytes shorter there),
    // +0xB20 on 1.7.104 (0.5.115; 8 bytes longer from 0x2D0 on). The shadow block (kShadowSize) still covers 1.7's 0xBED.
    std::size_t TintListOffset() { return Addr::IsSE() ? 0xB10 : Addr::Is17() ? 0xB20 : 0xB18; }

    constexpr std::uintptr_t kOpenLoadSliders = 0x951375;      // ProcessMessage (open): call LoadSliders 956340
    constexpr std::uintptr_t kReloadLoadSliders = 0x9515EF;    // (reference, 0.4.67 hooks the entry) 9514B0: call LoadSliders(menu, 0, 0)
    constexpr std::uintptr_t kReloadLoadSliders2 = 0x953B94;   // 953Bxx (next to race change 953B51): call LoadSliders(menu, 0, 0)
    constexpr std::uintptr_t kRaceLoadSliders = 0x953B51;      // same function, race slider "changed": LoadSliders(menu, race, 1)
    constexpr std::uintptr_t kLoadSliders = 0x956340;

    std::mutex        g_lock;
    std::atomic<bool> g_active{ false };
    std::atomic<std::uint32_t> g_session{ 0 };  // number of the current session (its timers stop when it changes)
    // Player slider reloads before this steady-clock tick keep her tints (GuardPlayerReloads)
    std::atomic<std::int64_t> g_playerReloadGuardUntil{ 0 };
    std::optional<ReloadColours> g_reloadColours;
    // The session's current LookSet (below): 0 = the NPC's own baked data, else a loaded preset's
    std::atomic<int> g_lookSet{ 0 };
    // The current LookSet has data a preset brought that RaceMenu's format has no place for. Such a look of a Lazy Follower
    // is kept in its Lazy Followers preset file (LfLook); an NPC with a look of its own always keeps it there.
    std::atomic<bool> g_setExtras{ false };
    std::atomic<bool> g_opened{ false };
    std::map<std::uint32_t, RE::BGSHeadPart*> g_partsChanged;  // session: head part type -> part the menu put on her
    // The NPC's own head
    // parts (now + its plugin look) - listed in the menu for the session; those made playable for it (undone at End)
    std::set<RE::BGSHeadPart*>    g_ownSessionParts;
    std::vector<RE::BGSHeadPart*> g_madePlayable;
    // The empty Facial Hair part ('no ears') listed for the session + its own flags (put back at the session's end)
    RE::BGSHeadPart*                 g_emptyPart = nullptr;
    decltype(RE::BGSHeadPart::flags) g_emptyPartFlags{};
    RE::BGSHeadPart*                 g_sexlessHair = nullptr;  // a hair without its men's / women's mark while LoadSliders looks at it (UI thread)
    decltype(RE::BGSHeadPart::flags) g_sexlessHairFlags{};
    std::map<void*, std::string>              g_texOrig;       // session: tint entry with a new texture -> its original path
    bool                                      g_makeupChanged = false;  // session: a Makeup texture was picked
    bool                                      g_tintFileWritten = false;  // End: her tint .dds was exported (0.4.60)
    std::atomic<bool>                         g_tintEdited{ false };    // session: a colour slider / picker was used (0.4.51)
    // Why: a new race / first visit showed the old race's makeup, saved at Done.
    // Her tint list changed (race / sex rebuild) - LiveTint renders even though her face already shows her own texture
    std::atomic<bool>                         g_tintListDirty{ false };
    std::array<std::byte, 0x18>               g_skinTone{};             // session: her last Skin Tone tint entry (0.4.52)
    bool                                      g_hasSkinTone = false;
    bool                                      g_bodyTintLogged = false;  // session: body colour logged (0.4.57)
    std::uint32_t                             g_bodyFromFace = 0;        // body colour taken from its colours file (RGB)
    RE::FormID                                g_bodyFromFaceActor = 0;   // ... for this actor (0 = none)
    RE::TESRace*                              g_bodyFromFaceRace = nullptr;  // ... made on this race
    bool                                      g_bodyFromFaceFemale = false;  // ... and sex
    RE::ActorHandle   g_npc;
    RE::NiPointer<RE::NiSourceTexture> g_ownTint;  // session: her own face tint texture (RenderOwnTint)
    std::uint32_t                      g_ownTintW = 0, g_ownTintH = 0;  // its size (BakedTint's or the game's)
    // After a Done that made an own preset, the session's face render kept for the actor until the preset's
    // tint file is on its face (HoldDoneTint / KeepDoneTint / ReleaseDoneTint)
    std::mutex                         g_doneTintLock;
    RE::NiPointer<RE::NiSourceTexture> g_doneTint;
    RE::FormID                         g_doneTintActor = 0;
    RE::FormID                         g_doneTintBase = 0;
    std::uint32_t                      g_doneTintTicket = 0;
    std::string                        g_doneTintWant;  // lower-case name of this Done's own preset (its .dds ends the hold)
    // Her weight (0..1) her face's neck was last morphed / built for - set at open, after each Weight step and
    // after a preset load (skee rebuilds her head for the preset's weight). Used for the menu's first (FLT_MAX) delta.
    float g_neckWeight = 0.0f;
    bool g_holdRepaint = false;  // main thread - while skee exports her face tint at Done, the player's repaint waits
    // steady_clock ticks until which the player's tint is repainted after NPC renders outside a session too
    // (Reset NPC / Reset Lazy Follower rebuild her head with no session open - the player's face took her colours).
    std::atomic<std::int64_t> g_repaintUntil{ 0 };
    RE::TESRace*      g_shadowRace = nullptr;  // race + sex the shadow tint list was built for
    bool              g_shadowFemale = false;
    RE::TESRace*      g_openRace = nullptr;  // her race + sex when the session opened
    bool              g_openFemale = false;
    bool              g_presetLoaded = false;  // a preset was loaded in this session (Presets tab / RaceSwitch)
    std::atomic<std::int32_t> g_erinSkin{ -1 };  // Erin skin number set in this session (-1 = none)
    std::string               g_erinText;        // main thread: the Erin extra preset on the session NPC (its .ini text; not a Lazy Follower's)
    std::string                g_lfPreset;       // her RaceMenu preset name: Lazy Followers' "Preset" or our own (0.4.98), "" = none
    std::string                g_ownPreset;      // our own preset name for a default NPC ("" = LF NPC / none possible)
    nlohmann::ordered_json     g_obodyAtOpen;    // its OBody sliders before its first edit (kept in its own look)
    std::string                g_ownPresetOld;   // the version this Done replaces ("" = none) - deleted once the new one is on
    bool                       g_ownPresetNew = false;  // this session's Done made her own preset (stub written)
    // Main thread - an own preset whose Done finish still waits for skee's .dds ("" = none), its actor, and
    // the reopen's request to stop waiting (any thread)
    std::string                g_ownFinishPending;
    RE::FormID                 g_ownFinishActor = 0;
    std::atomic<bool>          g_ownFinishNow{ false };
    std::atomic<bool>          g_sessionEdited{ false };   // any slider / part / paint / colour / preset change
    std::chrono::steady_clock::time_point g_openedAt;      // the menu opened (its own setup calls come first)
    std::mutex                      g_ownLookLock;
    std::unordered_set<std::string> g_ownLookFiles;  // own presets on disk (names)
    std::unordered_set<std::string> g_ownNamesUsed;  // own preset names written this game run (lower case) - never again
    std::unordered_set<std::string> g_ownLookApplied;  // own presets put on their NPC since the last game load
    std::unordered_set<std::string> g_ownLookDone;     // ... and LoadCharacterEx answered (the call really ran)
    // 0.4.259 (user video 2026-12-02 11-25-44, log 11:26:08 / 11:26:39: reopened after Done -> 'no own preset' -> race
    // DEFAULT colours, and no fresh tint copy at the next Done) - own presets whose .dds skee's export wrote in this game
    // run: complete even while MO2's virtual file system does not show the .dds to us yet (g_ownLookLock)
    std::unordered_set<std::string> g_ownTrusted;
    // Default NPCs (base form IDs) whose own preset was made with her original head + colours - while her
    // head is still her plugin's she gets her baked FaceGen head (own preset field 'srmnpcBakedHead'). g_ownLookLock.
    std::unordered_set<RE::FormID> g_bakedHeads;
    std::mutex                     g_bakedShownLock;  // head builds may run off the main thread
    std::unordered_set<RE::TESNPC*> g_bakedShown;     // NPCs whose head now is the baked FaceGen head (HeadBuild)
    // Actors made while playing (reference + base FF,
    // no own look file possible) edited + Done in this game run - Modified until the game closes (nothing saved)
    std::mutex                     g_editedThisRunLock;
    std::unordered_set<RE::FormID> g_editedThisRun;
    bool                           g_bakedSession = false;   // session NPC may show her baked head (set at open)
    bool                           g_doneColoursChanged = false;  // Done - SaveTints found a colour change
    std::vector<std::uint32_t> g_tintsAtOpen;     // the tint list's colours when the session opened (ARGB)
    // Her record
    // colours on her plugin race + sex, as the game's NPC tint builder makes them (ARGB, list order). Empty = not
    // seen this session. Lets the baked-look rule see 'her original again' after an earlier Done on another race.
    std::vector<std::uint32_t> g_tintsOriginal;
    // The colours right after a race look kept as ORIGINAL
    // ("srmnpcOriginal" in its file, SaveSwitchPreset) was loaded back - same rounding as what she shows.
    std::vector<std::uint32_t> g_tintsTagged;
    // The session's look has a RaceMenu extra face slider (Eye Size, Iris Size ...; not Expressions). Those are not in
    // the record's face data and skee puts them on runtime heads only, so the baked FaceGen head would not show them.
    // Read from the look file at open, when a race look is saved / loaded back and at Done.
    std::atomic<bool> g_extraFace{ false };
    std::int8_t g_spineAtOpen = -1;                // her graph bool bHeadTrackSpine before the session (-1 = unread)
    std::int8_t g_isNpcAtOpen = -1;                // her graph bool IsNPC before the session (-1 = unread)
    std::atomic<bool> g_playerResetHeld{ false };  // a player DoReset3D was held back in the session
    std::atomic<bool> g_playerResetNeeded{ false };  // one of them was not just a script's (or the player was changed)
    std::atomic<std::int64_t> g_sessionEndedAt{ 0 };  // NowMs of the last session's end that left the player as it was, else 0
    std::atomic<RE::FormID> g_holdResetOf{ 0 };     // Reset NPC - her 3D rebuilds held during the clean load
    std::atomic<bool> g_playerResetWeight{ false };  // ... and one of them asked for a weight update

    std::atomic<std::uint32_t> g_npcResets{ 0 };  // DoReset3D calls on the session's NPC so far (AfterReset3D)

    // The NPC of the running session (null if none / gone).
    RE::NiPointer<RE::Actor> SessionNpc()
    {
        std::lock_guard lock(g_lock);
        return g_npc.get();
    }

    // One graph bool of an actor: 0 / 1, -1 if her graph has no such variable.
    std::int8_t GraphBool(RE::Actor* a_actor, const char* a_name)
    {
        bool value = false;
        return a_actor && a_actor->GetGraphVariableBool(a_name, value) ? static_cast<std::int8_t>(value) : -1;
    }

    // Puts her head-tracking graph bools back to their values from before the session.
    void RestoreHeadVars(RE::Actor* a_npc)
    {
        if (g_spineAtOpen >= 0) {
            a_npc->SetGraphVariableBool("bHeadTrackSpine", g_spineAtOpen == 1);
        }
        if (g_isNpcAtOpen >= 0) {
            a_npc->SetGraphVariableBool("IsNPC", g_isNpcAtOpen == 1);
        }
        logger::info("RealMenu: its bHeadTrackSpine / IsNPC back to {} / {}", g_spineAtOpen, g_isNpcAtOpen);
        g_spineAtOpen = -1;
        g_isNpcAtOpen = -1;
    }

    // RaceMenu's light (RaceMenu.esp 0x803) is placed by RaceMenu.psc 60 units in front of the PLAYER at the player's height (Enhancer
    // places its own there too when the script is late, then moves the script's light onto it; its code reads the player). In an NPC session
    // every such light in the NPC's / player's cell is put at that spot in front of the NPC for 10 s after the menu opens. And it is
    // connected to the NPC as long as the session runs: the game connects a light only to what is near it as it comes on, so an NPC that
    // stood away from the player stayed dark. Any thread.
    void FollowMenuLight(std::uint32_t a_session)
    {
        std::thread([a_session]() {
            const auto logged = std::make_shared<int>(0);  // main thread
            for (int i = 0;; ++i) {
                const bool place = i < 100;  // later the user may have moved it
                std::this_thread::sleep_for(std::chrono::milliseconds(place ? 100 : 500));
                if (!g_active || g_session != a_session) {
                    return;
                }
                SKSE::GetTaskInterface()->AddTask([a_session, place, logged]() {
                    auto npc = SessionNpc();
                    auto handler = RE::TESDataHandler::GetSingleton();
                    auto base = handler ? handler->LookupForm<RE::TESObjectLIGH>(0x803, "RaceMenu.esp") : nullptr;
                    if (!g_active || g_session != a_session || !npc || !base || !npc->Is3DLoaded()) {
                        return;
                    }
                    const float  heading = npc->GetAngleZ();
                    RE::NiPoint3 spot = npc->GetPosition();
                    spot.x += 60.0f * std::sin(heading);
                    spot.y += 60.0f * std::cos(heading);
                    spot.z += npc->GetHeight();
                    std::vector<RE::TESObjectREFR*> lights;
                    auto player = RE::PlayerCharacter::GetSingleton();
                    for (auto cell : { npc->GetParentCell(), player ? player->GetParentCell() : nullptr }) {
                        if (!cell) {
                            continue;
                        }
                        cell->ForEachReference([&](RE::TESObjectREFR& a_ref) {
                            if (a_ref.GetBaseObject() == base && !a_ref.IsDeleted() &&
                                std::find(lights.begin(), lights.end(), &a_ref) == lights.end()) {
                                lights.push_back(&a_ref);
                            }
                            return RE::BSContainer::ForEachResult::kContinue;
                        });
                    }
                    for (auto light : lights) {
                        const float away = light->GetPosition().GetDistance(spot);
                        const bool  move = place && away >= 2.0f;
                        if (move) {
                            light->SetPosition(spot);
                        }
                        const auto extra = light->IsDisabled() ? nullptr : light->extraList.GetByType<RE::ExtraLight>();
                        const auto shown = extra && extra->lightData ? extra->lightData->light.get() : nullptr;
                        const int  meshes = shown ? BodyLights::Shine(npc.get(), shown) : 0;
                        if ((move || meshes) && *logged < 8) {
                            ++*logged;
                            logger::info("RealMenu: RaceMenu's light {:08X} {} {}, {} mesh(es) of it connected to it{}", light->GetFormID(),
                                move ? std::format("moved {:.0f} units in front of", away) : std::string("in front of"), npc->GetDisplayFullName(), meshes,
                                shown ? std::format(" (it shines {:.0f} units from there)", shown->world.translate.GetDistance(spot)) : std::string(", it is not on yet"));
                        }
                    }
                });
            }
        }).detach();
    }

    // 0.5.94 (Nexus 2026-12-11 'my saves disappear after customizing an NPC'; the user's own Saves: a new character ID in
    // the file names after almost every NPC session - the Load menu groups saves by it): BGSSaveLoadManager::currentPlayerID
    // (+0xD0; live 2026-12-11 F99538EA, not in any save yet = the next save's ID) is kept at session start and put back
    // when the session ends and 0.1 / 0.5 / 1.5 / 3 s later (the game may make the new one late). Main thread.
    std::uint64_t g_playerIdAtOpen = 0;

    void KeepPlayerId(std::string_view a_when)
    {
        auto mgr = RE::BGSSaveLoadManager::GetSingleton();
        if (!mgr || !g_playerIdAtOpen || mgr->currentPlayerID == g_playerIdAtOpen) {
            return;
        }
        logger::info("RealMenu: the player's character ID {:08X} -> {:08X} after RaceMenu on an NPC ({}) - put back (its saves stay with the same character)",
            g_playerIdAtOpen, mgr->currentPlayerID, a_when);
        mgr->currentPlayerID = g_playerIdAtOpen;
    }

    // Main thread: everything back to the player.
    void End()
    {
        if (!g_active.exchange(false)) {
            return;
        }
        AddOns::Resume();
        KeepPlayerId("menu closed");
        std::thread([]() {
            for (const int ms : { 100, 400, 1000, 1500 }) {  // 0.1 / 0.5 / 1.5 / 3 s
                std::this_thread::sleep_for(std::chrono::milliseconds(ms));
                SKSE::GetTaskInterface()->AddTask([]() { KeepPlayerId("after the menu closed"); });
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            SKSE::GetTaskInterface()->AddTask([]() {
                if (!g_active) {
                    g_playerIdAtOpen = 0;
                }
            });
        }).detach();
        CloseOwnParts();  // its own non-playable parts out of the lists again
        // a Leave and undo close saves no files (no preset .jslot / .dds,
        // no own preset, no Erin skin, no .srmnpc.bak) - her look is already back to the start in memory.
        const bool leave = RaceSwitch::TakeLeftByUndo();
        if (leave) {
            HornsAsAtOpen();
            logger::info("RealMenu: closed by RaceMenu Leave - nothing saved (its files stay as they were)");
        }
        if (auto npc = SessionNpc(); npc && g_opened) {
            if (!leave && g_sessionEdited.load()) {
                Logging::NoteModified();  // an edit after Clean Everything - its "Done" goes away
                if (OwnSuffix(npc.get()).empty() && LfField(npc.get(), "Preset").empty()) {  // no look file possible
                    std::lock_guard lock(g_editedThisRunLock);
                    if (g_editedThisRun.insert(npc->GetFormID()).second) {
                        logger::info("RealMenu: {} [{:08X}] (made while playing - no look file) listed as Modified for this game run",
                            npc->GetDisplayFullName(), npc->GetFormID());
                    }
                }
            }
            RaceSwitch::TngRecheck(npc.get(), 2000, "menu closed");  // TNG's cover item for the sex it ends on
        }
        if (auto npc = SessionNpc(); npc && g_opened) {
            const auto tints = SessionTintInfo();
            SkinTrace::Log(npc.get(), leave ? "Leave pressed (nothing saved)" : "Done pressed (before save)", &tints);
            SkinTrace::Dump3D(npc.get(), leave ? "Leave pressed" : "Done pressed (before save)");
            SkinTrace::Dump3DLater(npc->GetHandle(), leave ? "3 s after Leave" : "3 s after Done", 3000);
            if (!leave) {
                SaveTints(npc.get());  // needs the redirects (her face, skee's g_thePlayer): before they are undone
            }
            ApplyBodyTint(npc.get());  // her body = the session's Skin Tone (0.4.51)
            if (!leave) {
                SaveHairColor(npc.get());
            }
        }
        PatchSites(false);
        RestoreRefs();
        PatchSkeeCode(false);
        RestoreRaceLabels();
        g_slots[0] = 0;
        g_slots[1] = 0;
        if (auto npc = SessionNpc(); npc && g_opened && !leave && g_ownPresetNew) {
            HoldDoneTint(npc.get());  // before her rebuild below gives her the game's own render
        }
        g_ownTint.reset();  // her face keeps its own reference until her rebuild
        BakedTint::End();
        SKSE::ModCallbackEvent restore{ "RSMDT_SendRestore", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&restore);
        SetRaceMenuTarget(RE::PlayerCharacter::GetSingleton());  // RaceMenu.psc ignores RSMDT_SendRestore (0.4.25)
        GlowSliderValues(RE::PlayerCharacter::GetSingleton());  // Erin glow sliders show the player's again
        g_rmScripts.clear();
        RaceSwitch::PlayerBonesBack("RaceMenu closed");
        RaceSwitch::PlayerBonesForget();
        SessionPlayerTintsBack();  // the player's own layers / body colour as at open, before her render below
        // The menu rendered the NPC's tints into the player's shared tint texture: render the player's again.
        REL::Relocation<std::uint32_t (*)()> updatePlayerTints{ Addr::Game(kUpdatePlayerTints) };
        updatePlayerTints();
        ShownHairOff(!leave && (g_ownPresetNew || !g_lfPreset.empty()));
        Anims::SessionEnd();  // Enhancer pause on her ended (0.4.62)
        ReleaseHold();  // a walking actor held at open moves on
        if (auto npc = SessionNpc()) {
            HoldBlinkSoon(npc->GetHandle(), FrozenByUser(npc->GetFormID()), 20);  // it blinks again
        }
        if (auto npc = SessionNpc()) {
            RestoreHeadVars(npc.get());
            if (g_opened && !leave) {
                SaveLook(npc.get());  // redirects undone: skee sees her as an NPC (no player tints)
            }
            if (!leave) {
                SaveErinSkin(npc.get());  // before her 3D reload: Lazy Followers applies the preset again
            }
            AddSkeeOverlays(npc.get());  // skee re-adds her face paint on the rebuild below (and later 3D loads)
            if (g_opened) {
                SyncMappedFace(npc->GetActorBase());  // the rebuild keeps the session's face sliders (0.4.44)
            }
            // Open detached
            // its head from its template face (SkyPatcher copyVisualStyle sets faceNPC); with no change and no own look
            // of its own the template face is linked again, so the rebuild shows its template's baked FaceGen head
            if ((leave || !g_sessionEdited.load()) && !std::filesystem::exists(PresetJslot(OwnPresetName(npc.get())))) {
                ReattachTemplateFace(npc->GetActorBase(), "closed without a change");
            }
            // Done without a colour change: the face shows the colours its file has. The rebuild gives it the game's own render
            // (dark on many replacers) - these go back on at once, without reading the file.
            RE::NiPointer<RE::NiSourceTexture> same;
            if (!leave && !g_lfPreset.empty() && !g_tintFileWritten && !g_tintEdited && !g_makeupChanged) {
                const auto tint = FaceTint(npc.get());
                const auto name = Lower(util::TexName(tint));
                if (LookFiles::IsCopy(name) || name.find("facegendata") != std::string::npos) {
                    same.reset(tint);
                }
            }
            npc->DoReset3D(false);  // her head rebuilt with a texture of her own again
            if (g_opened) {
                if (!leave) {
                    FinishOwnPreset(npc.get());  // a new own preset goes on her (skee's mapped preset)
                    LfLookAfterDone(npc.get());
                }
                ReapplyPaintsLater(npc.get());  // body paint colour after her rebuild / preset recolours
            }
            SkinTrace::Remember(npc.get());  // her skin line again on later 3D loads
            if (SkinTrace::On()) {
                std::thread([handle = npc->GetHandle()]() {
                    for (int s : { 1, 2, 3 }) {  // 1, 3, 6 s after Done
                        std::this_thread::sleep_for(std::chrono::seconds(s));
                        SKSE::GetTaskInterface()->AddTask([handle, s]() {
                            if (auto a = handle.get()) {
                                SkinTrace::Log(a.get(), std::format("{} s after Done", s == 1 ? 1 : s == 2 ? 3 : 6), nullptr);
                            }
                        });
                    }
                }).detach();
            }
            if (std::exchange(g_tintFileWritten, false) && !g_lfPreset.empty()) {
                WatchFreshTint(npc.get(), g_lfPreset);  // the new file, not the in-memory old one
            } else if (!g_lfPreset.empty()) {
                WatchFreshTint(npc.get(), g_lfPreset, false, true, same);  // no new file, but the in-memory one may be old
            }
        }
        // Hair Positioner: its values onto the rebuilt head, then the plugin back to the player (0.5.59: either script).
        HairPos::SessionEnd(SessionNpc().get());
        if (!g_ownPreset.empty()) {
            KeepHairPos(SessionNpc().get(), g_ownPreset);
        }
        const bool resetNeeded = g_playerResetNeeded.exchange(false) || g_sessionEndedAt.load() == 0;
        if (const bool held = g_playerResetHeld.exchange(false); held && !resetNeeded) {
            logger::info("RealMenu: the player's 3D rebuild a script asked for is left out - nothing on it changed");
            g_playerResetWeight = false;
        } else if (held) {
            // Redirects undone: the player's 3D rebuild a script asked for during the session (0.4.40).
            logger::info("RealMenu: the player's held-back 3D rebuild is done now");
            RE::PlayerCharacter::GetSingleton()->DoReset3D(g_playerResetWeight.exchange(false));
        }
        PlayerSkinKeepPaints();  // the player's own body colour on the player's 3D
        // Backup for the paints: RaceMenu.psc puts their own colours on again on this event, some frames later (a 3D rebuild
        // would do it as well, but that is left out when nothing on the player changed).
        SKSE::ModCallbackEvent paints{ "RSM_ShadersInvalidated", "", 0.0f, nullptr };
        SKSE::GetModCallbackEventSource()->SendEvent(&paints);
        logger::info("RealMenu: RaceMenu asked to put the player's paint colours on again too");
        // The player's tint was rendered above, before her held-back 3D rebuild: again later (0.4.48: 1 s; 0.4.61: 1, 3
        // and 6 s - head rebuilds after that still left the player's face pale, user screenshot; her values were fine).
        RepaintPlayerFaceLater();
        logger::info("RealMenu: the player's own face tint is rendered again in 1 / 3 / 6 s");
        // RaceMenu.psc's OnMenuClose SaveTints (Papyrus, runs after this) stores type 0 -> guard it after.
        std::thread([]() {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            SKSE::GetTaskInterface()->AddTask([]() { GuardTintTypes("3 s after an NPC session"); });
        }).detach();
        LogColourStats();
        Logging::RescanSoon(200);   // its look file is written by now
        Logging::RescanSoon(2000);  // her row / the Modified list show the session's result
        logger::info("RealMenu: session ended - menu reads the player again");
    }

    // Watches RaceSexMenu: opened (session confirmed) / closed (End on the next main-thread task).
    class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (a_event && !a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                SKSE::GetTaskInterface()->AddTask([]() { RestoreOutfit("RaceMenu closed"); });  // Outfit Toggle
            }
            if (a_event && !g_active && a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                // The player's own RaceMenu - preset loads get the head parts skee skipped (Erin + BDOr hair)
                SKSE::GetTaskInterface()->AddUITask([]() {
                    auto menu = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME);
                    if (auto movie = menu ? menu->uiMovie.get() : nullptr; movie && !g_active) {
                        // + skse.SendModEvent (only noted for RaceMenu Undo here - passed on unchanged)
                        InstallModEventFilter();
                    }
                });
            }
            if (a_event && g_active && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                if (a_event->opening) {
                    g_opened = true;
                    g_openedAt = std::chrono::steady_clock::now();
                    logger::info("RealMenu: RaceSex Menu opened");
                    FollowMenuLight(g_session.load());
                    SKSE::GetTaskInterface()->AddUITask(InstallModEventFilter);
                    // RaceMenu.psc's OnMenuOpen has just set its target back to the player: send the NPC again
                    // (queued after that event).
                    SKSE::GetTaskInterface()->AddTask([]() {
                        auto npc = SessionNpc();
                        if (g_active && npc) {
                            auto chain = Papyrus::Chain::Make();
                            AddTargetActorSteps(*chain, npc.get());
                            chain->Run();
                            SetRaceMenuTarget(npc.get());  // RaceMenu.psc's own target (0.4.25)
                            GlowSliderValues(npc.get());  // Erin glow sliders show hers
                            // Her idle is kept (no IdleForceDefaultState any more - user). Enhancer's Stop /
                            // its idles (now on her, Anims) give the full head turn when her own idle limits it.
                            LogFace(npc.get(), "menu opened");  // 0.4.22 diagnostic: fresh load
                            const auto tints = SessionTintInfo();
                            SkinTrace::Log(npc.get(), "menu opened", &tints, true);
                            SkinTrace::Dump3D(npc.get(), "menu opened");
                            // Reopened while Done's held
                            // colours still waited for the preset's .dds -> the open's rebuild may show that file
                            // before MO2 lets the game read it (purple). The session's own render goes on its face now.
                            bool held = false;
                            {
                                std::lock_guard lock(g_doneTintLock);
                                held = g_doneTint && g_doneTintActor == npc->GetFormID();
                            }
                            ReleaseDoneTint("a menu opened");  // the new session renders its own
                            if (held) {
                                logger::info("RealMenu: {} - reopened before its own preset's tint file was on: the session's colours put on its face: {}",
                                    npc->GetDisplayFullName(), RenderOwnTint());
                            } else if (!Lower(Tint::LoadedTintPath(npc.get())).ends_with(".dds")) {
                                // 0.5.47 (user video 2026-12-10 09-14-59: COtR 'Prisoner' black face after Done; its
                                // exported .dds was all 0): an actor whose face shows no colours file got its own
                                // texture only at Done, and skee's export read it before the game had drawn into it.
                                // It is drawn now, so it has its colours long before Done (its face was a render anyway).
                                logger::info("RealMenu: {} - its face shows no colours file: its own colours texture drawn now (for Done's export): {}",
                                    npc->GetDisplayFullName(), RenderOwnTint());
                            }
                            if (!g_lfPreset.empty()) {
                                WatchFreshTint(npc.get(), g_lfPreset, true);  // not the game's old <preset>.dds
                            }
                            // Head follows the cursor with neck + upper spine, like the player's (0.4.20).
                            const bool set = npc->SetGraphVariableBool("bHeadTrackSpine", true);
                            logger::info("RealMenu: its bHeadTrackSpine on: {} (player's: {})", set,
                                GraphBool(RE::PlayerCharacter::GetSingleton(), "bHeadTrackSpine"));
                        }
                    });
                } else {
                    logger::info("RealMenu: RaceSex Menu closed");
                    SKSE::GetTaskInterface()->AddTask(End);
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // The Weight slider's start value (0.4.70): LoadSliders builds the sliders from the NPC record it is given.
    // At open the menu passes none when her face morph 1 is unset (FLT_MAX, 951353); LoadSliders then reads the
    // race's first preset NPC (956440..) - its weight, not hers (Vicky: slider 0, her record 30). After every
    // LoadSliders in a session the ChangeWeight sliders get her record's weight; the lists go to the panel later.
    void FixWeightSlider(RE::RaceSexMenu* a_menu, RE::TESNPC* a_given)
    {
        auto npc = SessionNpc();
        auto base = npc ? npc->GetActorBase() : nullptr;
        if (!a_menu || !base) {
            return;
        }
        const float hers = std::clamp(base->weight / 100.0f, 0.0f, 1.0f);
        auto        data = reinterpret_cast<RE::BSTArray<MenuRaceSliders>*>(reinterpret_cast<std::uintptr_t>(a_menu) + 0x140);
        for (std::uint32_t sex = 0; sex < 2; ++sex) {
            for (auto& comp : data[sex]) {
                for (auto& slider : comp.sliders) {
                    if (std::strncmp(slider.callback, "ChangeWeight", sizeof(slider.callback)) != 0 || slider.value == hers) {
                        continue;
                    }
                    logger::info("RealMenu: Weight slider start {:.2f} -> {:.2f} (its record's weight; the sliders were built from {})",
                        slider.value, hers, a_given == base ? "its record" : a_given ? "another record" : "no record (race preset / fallback)");
                    slider.value = hers;
                }
            }
        }
    }

    // Each slider keeps the value it shows (+0x08) and the value last applied (+0x130, written by the setters and the
    // load's apply step). Mask colour sliders (Dirt Color, War Paint Color) read their mask slider's applied value to
    // pick the layer they colour (955A30; -1 = none: nothing changes). With the apply step skipped in a session the
    // applied values stay 0 = the race's first mask, and a colour pick turned that hidden mask on. After each
    // LoadSliders in a session the mask sliders ('ChangeMask') get their shown value as applied value; nothing is
    // put on the NPC.
    void SyncMaskSliders(RE::RaceSexMenu* a_menu)
    {
        if (!a_menu) {
            return;
        }
        int  synced = 0;
        auto data = reinterpret_cast<RE::BSTArray<MenuRaceSliders>*>(reinterpret_cast<std::uintptr_t>(a_menu) + 0x140);
        for (std::uint32_t sex = 0; sex < 2; ++sex) {
            for (auto& comp : data[sex]) {
                for (auto& slider : comp.sliders) {
                    if (std::strncmp(slider.callback, "ChangeMask", sizeof(slider.callback)) != 0) {
                        continue;
                    }
                    auto& applied = slider.applied;
                    if (applied != slider.value) {
                        applied = slider.value;
                        ++synced;
                    }
                }
            }
        }
        static bool logged = false;
        if (synced > 0 && !std::exchange(logged, true)) {
            logger::info("RealMenu: {} mask slider(s) (Dirt / War Paint) given their shown value - their colour sliders colour only a picked mask (logged once)",
                synced);
        }
    }

    // The menu does nothing when a head part slider is moved to its applied value. With the apply step skipped that stays 0, so the first
    // move to a list's first entry (an NPC's ears to 'no ears') was lost. After each LoadSliders in a session: the shown value when the NPC
    // wears that part, else none (PartApplyOld finds the part it wears).
    void SyncPartSliders(RE::RaceSexMenu* a_menu)
    {
        const auto npc = SessionNpc();
        const auto base = npc ? npc->GetActorBase() : nullptr;
        if (!a_menu || !base) {
            return;
        }
        constexpr std::uint32_t kLists = 7;
        const auto              menu = reinterpret_cast<std::uintptr_t>(a_menu);
        const auto              lists = reinterpret_cast<RE::BSTArray<RE::BGSHeadPart*>*>(menu + 0x40);
        auto                    data = reinterpret_cast<RE::BSTArray<MenuRaceSliders>*>(menu + 0x140);
        for (std::uint32_t sex = 0; sex < 2; ++sex) {
            for (auto& comp : data[sex]) {
                for (auto& slider : comp.sliders) {
                    const auto type = slider.index;
                    if (std::strncmp(slider.callback, "ChangeHeadPart", sizeof(slider.callback)) != 0 || type >= kLists) {
                        continue;
                    }
                    const auto& list = lists[type];
                    const auto  at = slider.value >= 0.0f ? static_cast<std::uint32_t>(slider.value) : list.size();
                    const auto  part = at < list.size() ? list[at] : nullptr;
                    const bool  worn = part && base->headParts && std::find(base->headParts, base->headParts + std::max<std::int8_t>(base->numHeadParts, 0), part) !=
                                                                      base->headParts + std::max<std::int8_t>(base->numHeadParts, 0);
                    slider.applied = worn ? slider.value : FLT_MAX;  // FLT_MAX = the game's 'none yet'
                }
            }
        }
    }

    // The menu's open-time LoadSliders (0.4.3). After building the sliders from the "player" it applies every
    // slider's value back to her (head parts, hair colour, tints, morphs, weight). A part / colour of the NPC
    // that is not in the menu's lists (not playable, preset-made, not a race preset) has value 0 there, so that
    // step swapped in the list's first entry: her eyes / brows / scars / hair colour changed the moment the menu
    // opened (0.4.2 video). In a session the apply step is skipped for this one call (its loop jumps straight to
    // the next slider); the values stay on the sliders, nothing is written to her. Race change (953AED) and the
    // player's own RaceMenu are untouched.
    struct OpenLoadSliders
    {
        static std::uintptr_t Thunk(RE::RaceSexMenu* a_menu, RE::TESNPC* a_npc, bool a_flag)
        {
            const auto addr = Addr::Game(kApplyJump);
            const bool skip = g_active.load() &&
                              std::memcmp(reinterpret_cast<const void*>(addr), Hex(Addr::Expect(kApplyJump, kApplyJumpBytes)).data(), 6) == 0;
            if (skip) {
                const auto bytes = ApplySkipBytes();
                REL::safe_write(addr, bytes.data(), bytes.size());
            }
            const bool player = !g_active.load();
            if (player) {
                ForgetLookHair();  // a new menu session
                CloseOwnParts();
                OpenPlayerParts();  // before the menu builds its lists
                PlayerTintsBeforeOpen();  // the reset below would lose them if RaceMenu's copy is stale
            }
            const auto result = Original(a_menu, a_npc, a_flag);
            HairMarkBack();
            if (player) {
                PlayerTintsAfterOpen();
            } else {
                FixWeightSlider(a_menu, a_npc);
                SyncMaskSliders(a_menu);
                SyncPartSliders(a_menu);
            }
            if (skip) {
                const auto bytes = Hex(Addr::Expect(kApplyJump, kApplyJumpBytes));
                REL::safe_write(addr, bytes.data(), bytes.size());
                logger::info("RealMenu: sliders loaded - open-time re-apply skipped (the NPC keeps its own parts / colours)");
            }
            return result;
        }
        static inline REL::Relocation<decltype(Thunk)> Original;
    };

    // The menu's LoadSliders on ReloadSliders (9514B0 -> 9515EF; the Presets tab asks for it 0.5 s after a preset
    // load). Its apply step put every slider value back on her: Skin Tone 0 = the race's default colour (DDDDDD),
    // War Paint -1 = her first paint layer (freckles) off - the loaded preset's colours were gone and Done saved
    // that (0.4.59, Frida). In a session the apply step is skipped like at open; the player's own menu is untouched.
    // Hooked at LoadSliders' entry (MinHook) instead of its exe call sites (0.4.59-0.4.66: 9515EF / 953B94 /
    // 953B51): the Presets tab reloads through skee's Scaleform ReloadSliders, which calls LoadSliders directly.
    // Inside the open-time call the jump is already patched, so this does nothing there.
    struct ReloadLoadSliders
    {
        static std::uintptr_t Thunk(RE::RaceSexMenu* a_menu, RE::TESNPC* a_npc, bool a_flag)
        {
            if (g_active.load() && g_opened.load()) {
                RebuildShadowTints("slider reload");  // an empty / old race list crashed a sex change
            }
            if (!g_active.load()) {
                OpenPlayerParts();
            }
            const auto addr = Addr::Game(kApplyJump);
            const bool skip = g_active.load() &&
                              std::memcmp(reinterpret_cast<const void*>(addr), Hex(Addr::Expect(kApplyJump, kApplyJumpBytes)).data(), 6) == 0;
            if (skip) {
                const auto bytes = ApplySkipBytes();
                REL::safe_write(addr, bytes.data(), bytes.size());
            }
            // RaceSwitch put UBE's look back (12 visible layers), RaceMenu's
            // reload 0.5 s later reset her list to race defaults (2 visible, DDDDDD) and its copy saved that.
            // Right after a race + sex's look came back, the player's list is kept around the reload like at open.
            const bool guardPlayer = !g_active.load() &&
                                     std::chrono::steady_clock::now().time_since_epoch().count() < g_playerReloadGuardUntil.load();
            if (guardPlayer) {
                PlayerTintsBeforeOpen();
            }
            // An NPC's own ears sit in the Facial Hair slot: its slider gets their name. The menu reads the name while it makes the slider.
            static char ears[] = "NPC Extra Ears";
            const auto  settings = RE::GameSettingCollection::GetSingleton();
            const auto  label = g_active.load() && settings && OnlyEarsInFacialSlot(SessionNpc().get()) ? settings->GetSetting("sRSMFacialHairPresets") : nullptr;
            const auto  labelBefore = label ? std::exchange(label->data.s, ears) : nullptr;
            const auto  result = Original(a_menu, a_npc, a_flag);
            if (!g_active.load()) {
                PlayerWholeHair();  // the call puts each head part on again and keeps one Hair part; the player's rebuild comes after it
            }
            if (label) {
                label->data.s = labelBefore;
            }
            HairMarkBack();
            if (guardPlayer) {
                logger::info("RealMenu: player's slider reload right after a race / sex look came back - its tints kept");
                PlayerTintsAfterOpen();
            }
            if (!g_active.load()) {
                if (!guardPlayer) {  // its look is on already: the kept tints are the right ones (edits too)
                    PlayerColoursAfterRaceReload();
                    if (g_reloadColours && g_reloadColours->look.empty() && !HairHeld()) {
                        // a first visit: the race's default colour the game just set. Only the first reload: a later one
                        // finds RaceMenu's own colour form on the record, not in its list, and takes the list's first colour
                        HoldHairAsNow();
                    }
                }
                HoldPlayerHair();  // what this reload changed, before it is drawn
                PlayerPresetParts();
            }
            if (g_active.load()) {
                FixWeightSlider(a_menu, a_npc);
                SyncMaskSliders(a_menu);
                SyncPartSliders(a_menu);
            }
            if (skip) {
                const auto bytes = Hex(Addr::Expect(kApplyJump, kApplyJumpBytes));
                REL::safe_write(addr, bytes.data(), bytes.size());
                logger::info("RealMenu: sliders reloaded{} - re-apply skipped (its preset's colours stay)", a_flag ? " (race path)" : "");
            }
            return result;
        }
        static inline std::uintptr_t (*Original)(RE::RaceSexMenu*, RE::TESNPC*, bool) = nullptr;
    };

    // Hooks the open-time LoadSliders call (bytes checked: a plain call to 956340).
    void HookOpenLoadSliders()
    {
        const auto site = Addr::Game(kOpenLoadSliders);
        std::int32_t rel = 0;
        std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), 4);
        if (!Addr::Supported() || *reinterpret_cast<const std::uint8_t*>(site) != 0xE8 ||
            site + 5 + static_cast<std::intptr_t>(rel) != Addr::Game(kLoadSliders)) {
            logger::warn("RealMenu: open-time LoadSliders call not as expected (another mod hooks it?) - not hooked");
            return;
        }
        OpenLoadSliders::Original = SKSE::GetTrampoline().write_call<5>(site, OpenLoadSliders::Thunk);
        // Every other LoadSliders (reloads: the game's 9515EF / 953B94 / 953B51 and skee's ReloadSliders) at its
        // entry (MinHook).
        const auto init = MH_Initialize();  // may be done already (Probe / Anims) -> MH_ERROR_ALREADY_INITIALIZED
        auto       target = reinterpret_cast<void*>(Addr::Game(kLoadSliders));
        if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(target, reinterpret_cast<void*>(&ReloadLoadSliders::Thunk), reinterpret_cast<void**>(&ReloadLoadSliders::Original)) != MH_OK ||
            MH_EnableHook(target) != MH_OK) {
            logger::warn("RealMenu: LoadSliders entry not hooked - a preset load may reset its colours");
        }
    }

    void Install()
    {
        SKSE::AllocTrampoline(1024);  // was 512, one more call hook
        g_slots = static_cast<std::uintptr_t*>(SKSE::GetTrampoline().allocate(16));
        g_slots[0] = 0;
        g_slots[1] = 0;
        SafeStep("HookOpenLoadSliders", [] { HookOpenLoadSliders(); });
        SafeStep("HookResetPlayerTints", [] { HookResetPlayerTints(); });
        SafeStep("HookMenuCameraHeight", [] { HookMenuCameraHeight(); });
        SafeStep("HookMenuCameraEyes", [] { HookMenuCameraEyes(); });      // third person: same aim as first person
        SafeStep("HookMenuAdvanceMovie", [] { HookMenuAdvanceMovie(); });
        SafeStep("HookHeadAim", [] { HookHeadAim(); });
        SafeStep("HookSetFaceDetails", [] { HookSetFaceDetails(); });
        SafeStep("HookWeightNeck", [] { HookWeightNeck(); });
        SafeStep("HookPartApplyOld", [] { HookPartApplyOld(); });   // old part taken off on a slider's first change
        SafeStep("HookHeadMorphGuard", [] { HookHeadMorphGuard(); });  // static head meshes (Anima Nera) no CTD
        SafeStep("HookPartValidRace", [] { HookPartValidRace(); });  // all hairs in her Hair list
        SafeStep("KeepRaceLabels", [] { KeepRaceLabels(); });     // label values before any save
        SafeStep("HookFaceMorph", [] { HookFaceMorph(); });
        SafeStep("HookMorphFitsShape", [] { HookMorphFitsShape(); });
        SafeStep("HookPartWithExpressions", [] { HookPartWithExpressions(); });
        SafeStep("HookTintRenders", [] { HookTintRenders(); });
        SafeStep("HookPlayerTintRender", [] { HookPlayerTintRender(); });
        SafeStep("HookTintRenderRepaint", [] { HookTintRenderRepaint(); });
        SafeStep("HookSkinRecolour", [] { HookSkinRecolour(); });
        SafeStep("HookBakedHead", [] { HookBakedHead(); });
        SafeStep("HookHeadBuild", [] { HookHeadBuild(); });
        SafeStep("VanillaRaceMorph::Install", [] { VanillaRaceMorph::Install(); });  // EFM fix B1
        SafeStep("ErinPositioner::Install", [] { ErinPositioner::Install(); });
        SafeStep("PoseHold::Install", [] { PoseHold::Install(); });  // Freeze NPC Toggle
        SafeStep("FindEmptyFace", [] { FindEmptyFace(); });  // before any look is read or put on
        SafeStep("KeepOwnLooks", [] { KeepOwnLooks(); });  // Reset NPC
        SafeStep("MigrateSideFiles", [] { MigrateSideFiles(); });  // older "<file>.srmnpc.<kind>" side files get their SRMNPC_ names
        SafeStep("SetUpLookFolders", [] { SetUpLookFolders(); });
        SafeStep("SetUpFollowerFolder", [] { SetUpFollowerFolder(); });
        SafeStep("FindOwnLooks", [] { FindOwnLooks(); });  // default NPCs' own presets
        static OwnLookSink ownLookSink;
        RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESObjectLoadedEvent>(&ownLookSink);
        WatchForMissedLooks();
        SkinHair::Start();
        SkinHorns::Start();
        PartColours::Start();
        HairFit::Start();
        PlainHair::Start();  // a hair colour on hair that takes none by itself
        FacePaints::Start();
        static MenuSink sink;
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        }
        static DoneTintSink doneTintSink;
        if (auto source = SKSE::GetNiNodeUpdateEventSource()) {
            source->AddEventSink(&doneTintSink);
        }
    }

    bool Active()
    {
        return g_active.load();
    }

    bool IsEditing(RE::FormID a_ref)
    {
        const auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
        return npc && npc->GetFormID() == a_ref;
    }

    void NoteEdit(std::string_view a_what)
    {
        if (!g_active || !g_opened || std::chrono::steady_clock::now() - g_openedAt < std::chrono::milliseconds(1500)) {
            return;
        }
        if (!g_sessionEdited.exchange(true)) {
            logger::info("RealMenu: first edit in this session ({})", a_what);
        }
        // RaceMenu's extra sliders (Expressions etc.) morph the baked head's FOD through skee, not
        // the game's face slider push (FaceMorph -> SyncFaceLater) - the baked shape is retaken 0.5 s after any edit too.
        static std::atomic<std::uint32_t> ticket{};
        const auto                        mine = ++ticket;
        std::thread([mine]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            if (ticket != mine || !g_active) {
                return;
            }
            SKSE::GetTaskInterface()->AddTask([]() {
                if (auto npc = g_active ? SessionNpc() : RE::NiPointer<RE::Actor>()) {
                    ShapeSnapshot(npc.get());
                }
            });
        }).detach();
    }

    RE::NiPointer<RE::Actor> SessionActor()
    {
        return g_active ? SessionNpc() : RE::NiPointer<RE::Actor>();
    }

    std::atomic<std::int64_t> g_ownMenuAt{ 0 };           // when RaceMenu opened last (NowMs)
    std::atomic<bool>         g_ownMenuTouched{ false };  // something was changed in it since

    void MenuJustOpened()
    {
        g_ownMenuTouched = false;
        g_ownMenuAt = NowMs();
        if (!g_active) {
            BodyLights::Opens(RE::PlayerCharacter::GetSingleton());
        }
    }

    void MenuTouched() { g_ownMenuTouched = true; }

    std::int64_t OwnMenuAge() { return !g_active && Probe::RaceMenuOpen() ? NowMs() - g_ownMenuAt.load() : -1; }

    std::int64_t OwnMenuOpenedAt() { return g_ownMenuAt.load(); }

    bool HoldPlayerReset3D(RE::Actor* a_actor, bool a_updateWeight, bool a_script)
    {
        if (const auto held = g_holdResetOf.load(); held && a_actor && a_actor->GetFormID() == held) {
            logger::info("RealMenu: Reset NPC - skee's rebuild of it held back (clean load; its 3D is already its own look)");
            return true;
        }
        if (!a_actor || a_actor != RE::PlayerCharacter::GetSingleton()) {
            return false;
        }
        const bool plain = a_script && !a_updateWeight;
        if (!g_active) {
            // RaceMenu add-ons' scripts are handed back to the player when an NPC session ends, and one of them has the player
            // built again 1 - 3 s later: half a second of standstill for a body nobody touched.
            const auto ended = g_sessionEndedAt.load();
            auto       ui = RE::UI::GetSingleton();
            // RaceMenu's own script has the player built again about a second after the player's own RaceMenu opened, though the menu has just
            // done that: the body jumped and the head sank while the idle started over. Not needed until something is changed.
            if (plain && ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME) && NowMs() - g_ownMenuAt.load() < 4000 && !g_ownMenuTouched.load() && !MenuHeld() &&
                a_actor->Is3DLoaded()) {
                logger::info("RealMenu: a 3D rebuild of the player a script asked for right after RaceMenu opened left out - nothing on it changed");
                return true;
            }
            if (!plain || ended == 0 || NowMs() - ended > 4000 || !a_actor->Is3DLoaded() || (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME))) {
                return false;
            }
            logger::info("RealMenu: a 3D rebuild of the player a script asked for right after an NPC session left out - nothing on it changed");
            return true;
        }
        if (!plain) {
            g_playerResetNeeded = true;
        }
        if (a_updateWeight) {
            g_playerResetWeight = true;
        }
        if (!g_playerResetHeld.exchange(true)) {
            logger::info("RealMenu: a 3D rebuild of the player held back until the session ends");
        }
        return true;
    }

    bool IsChildActor(RE::Actor* a_actor)
    {
        auto race = a_actor ? a_actor->GetRace() : nullptr;
        return race && race->IsChildRace();
    }

    // 0.4.258 (user video 2026-12-02 10-31-07, log 10:31:20: menu reopened on Delphine 2.4 s after a Dark Elf Done -
    // her own preset still waited for skee's .dds, so the session took Dark Elf's DEFAULT colours, then the preset
    // landed in the middle of the session): main thread - a reopen on the actor whose Done finish is pending cuts the
    // wait short and opens the menu once the preset is on (its LoadCharacterEx returned) or 3 s pass. True = deferred.
    bool OpenAfterOwnPreset(RE::Actor* a_npc)
    {
        if (g_ownFinishPending.empty() || !a_npc || a_npc->GetFormID() != g_ownFinishActor) {
            return false;
        }
        const auto name = g_ownFinishPending;
        g_ownFinishNow = true;
        logger::info("RealMenu: {} - its own preset {} from the last Done is not on yet: the menu opens after it", a_npc->GetDisplayFullName(), name);
        std::thread([handle = a_npc->GetHandle(), name]() {
            for (int left = 30; left > 0; --left) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                bool done = false;
                {
                    std::lock_guard lock(g_ownLookLock);
                    done = g_ownLookDone.contains(name);
                }
                if (done) {
                    break;
                }
            }
            SKSE::GetTaskInterface()->AddTask([handle]() {
                if (auto npc = handle.get()) {
                    g_ownFinishPending.clear();  // never deferred twice
                    Open(npc.get());
                }
            });
        }).detach();
        return true;
    }

    std::string UnsupportedLook(RE::Actor* a_npc)
    {
        return UnsupportedLook(a_npc ? a_npc->GetActorBase() : nullptr);
    }

    std::string UnsupportedLook(RE::TESNPC* a_base)
    {
        // plugins whose head parts are fitted to each NPC (their own face morph files per NPC, a baked face, parts whose
        // meshes the mod does not ship) - RaceMenu can't edit those faces (user 2026-12-10, Delphine / Bagrak tests)
        // None at the moment
        static constexpr std::array<std::string_view, 0> kBlocked{};
        auto base = a_base;
        for (auto npc : { base, base ? base->faceNPC : nullptr }) {
            for (std::int8_t i = 0; npc && npc->headParts && i < npc->numHeadParts; ++i) {
                auto part = npc->headParts[i];
                auto file = part ? part->GetFile(0) : nullptr;
                if (!file) {
                    continue;
                }
                const std::string_view name = file->GetFilename();
                for (const auto blocked : kBlocked) {
                    if (name.size() == blocked.size() && _strnicmp(name.data(), blocked.data(), name.size()) == 0) {
                        return std::string(blocked);
                    }
                }
            }
        }
        return {};
    }

    bool MadeWhilePlaying(RE::Actor* a_npc)
    {
        return a_npc && !a_npc->IsPlayerRef() && a_npc->GetActorBase() && (MadeWhilePlaying(a_npc->GetActorBase()) || OwnSuffix(a_npc).empty()) &&
               LfField(a_npc, "Preset").empty();
    }

    bool MadeWhilePlaying(RE::TESNPC* a_base) { return a_base && a_base->GetFormID() >= 0xFF000000; }

    // The NPC can be edited now (not made while playing, no unsupported fitted head parts, not a child, loaded, no
    // session open, the menu's code as expected). Tells the user why not.
    bool CanOpen(RE::Actor* a_npc)
    {
        if (MadeWhilePlaying(a_npc)) {  // its look would stay in the save
            logger::info("RealMenu: {} [{:08X}] - its record was made while playing (base {:08X}) - RaceMenu not opened",
                a_npc->GetDisplayFullName(), a_npc->GetFormID(), a_npc->GetActorBase()->GetFormID());
            const auto note = std::format("ShowRaceMenu NPC: {} is a random NPC and can't be edited", a_npc->GetDisplayFullName());
            RE::DebugNotification(note.c_str());
            return false;
        }
        // 0.5.53 (user 2026-12-10: "block this type of mod ... too buggy" - Redguarddiaspora's per-NPC fitted heads, used by
        // Women of Skyrim Refined): not opened, a message says why
        if (const auto mod = UnsupportedLook(a_npc); !mod.empty()) {
            logger::info("RealMenu: {} [{:08X}] - its face uses head parts from {} (fitted to each NPC) - RaceMenu not opened (not supported)",
                a_npc->GetDisplayFullName(), a_npc->GetFormID(), mod);
            const auto note = std::format("ShowRaceMenu NPC: {} uses head parts from {} that can't be edited", a_npc->GetDisplayFullName(), mod);
            RE::DebugNotification(note.c_str());
            return false;
        }
        // Its edit is not on it now: Done would save what shows over that edit
        if (LookKeptOff(a_npc)) {
            const bool safe = LookGuard::SafeMode();
            logger::info("RealMenu: {} [{:08X}] - its edited look is kept off ({}) - RaceMenu not opened", a_npc->GetDisplayFullName(), a_npc->GetFormID(),
                safe ? "Safe Mode" : "held back after crashes");
            const auto note = safe ? std::format("ShowRaceMenu NPC: {} can't be edited while Safe Mode is on", a_npc->GetDisplayFullName()) :
                                     std::format("ShowRaceMenu NPC: click Allow Again before you edit {}", a_npc->GetDisplayFullName());
            RE::DebugNotification(note.c_str());
            return false;
        }
        if (IsChildActor(a_npc)) {  // children are never edited
            logger::info("RealMenu: {} [{:08X}] is a child actor - not opened", a_npc->GetDisplayFullName(), a_npc->GetFormID());
            RE::DebugNotification("ShowRaceMenu NPC: children can't be edited");
            return false;
        }
        auto base = a_npc ? a_npc->GetActorBase() : nullptr;
        if (!base || !a_npc->Is3DLoaded()) {
            RE::DebugNotification("ShowRaceMenu NPC: go near that NPC first");
            return false;
        }
        if (g_active || RE::UI::GetSingleton()->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            logger::warn("RealMenu: a session / RaceMenu is already open");
            return false;
        }
        if (!Check()) {
            RE::DebugNotification("ShowRaceMenu NPC: RaceMenu can't be opened on NPCs. See ShowRaceMenuNPC.log");
            return false;
        }
        return true;
    }

    // Session flags back to their start values.
    void ResetSessionFlags()
    {
        g_texOrig.clear();
        g_makeupChanged = false;
        g_tintEdited = false;
        g_tintFileWritten = false;
        g_hasSkinTone = false;
        g_bodyTintLogged = false;
        g_bodyFromFaceActor = 0;  // set again by this session's ApplyBodyTint if its colours file gives the body colour
    }

    // The OBody sliders Reset NPC gives a_npc back, a_look = its own look file: the ones from before its first edit, or what it has on now if
    // that is another body than the look's (picked in OBody after the edit). A look without OBody sliders says nothing: OBody may have
    // given it a random body since. Null: none known.
    nlohmann::ordered_json BodyToGoBackTo(RE::Actor* a_npc, const nlohmann::ordered_json& a_look)
    {
        if (!a_look.is_object() || !a_look.contains("srmnpcOBody") || !a_look["srmnpcOBody"].is_array()) {
            return nullptr;
        }
        std::map<std::string, float> worn, now;
        if (a_look.contains("bodyMorphs") && a_look["bodyMorphs"].is_array()) {
            for (const auto& morph : a_look["bodyMorphs"]) {
                if (!morph.is_object() || !morph.contains("name") || !morph["name"].is_string() || !morph.contains("keys") || !morph["keys"].is_array()) {
                    continue;
                }
                for (const auto& k : morph["keys"]) {
                    if (k.is_object() && k.contains("key") && k["key"].is_string() && k.contains("value") && k["value"].is_number() &&
                        _stricmp(k["key"].get<std::string>().c_str(), "OBody") == 0) {
                        worn[Lower(morph["name"].get<std::string>())] = k["value"].get<float>();
                    }
                }
            }
        }
        auto shown = RaceSwitch::OBodyMorphs(a_npc);
        for (const auto& v : shown) {
            now[Lower(v["name"].get<std::string>())] = v["value"].get<float>();
        }
        const bool same = std::ranges::equal(worn, now, [](const auto& a_a, const auto& a_b) { return a_a.first == a_b.first && std::abs(a_a.second - a_b.second) < 0.001f; });
        if (worn.empty() || now.empty() || same) {
            return a_look["srmnpcOBody"];
        }
        logger::info("RealMenu: {} - another OBody body was picked since its last edit ({} slider value(s)): Reset NPC gives that one back", a_npc->GetDisplayFullName(),
            now.size());
        return shown;
    }

    // Which preset the session starts from: its Lazy Followers preset, else its own preset from an earlier Done (+ its
    // OBody body before the first edit); no preset and not on its plugin race -> the race's default colours.
    void PickSessionPreset(RE::Actor* a_npc, RE::TESNPC* a_base)
    {
        auto base = a_base;
        g_lfPreset = LfField(a_npc, "Preset");
        KeepLfRace(a_npc, g_lfPreset);
        g_ownPreset.clear();
        g_ownPresetNew = false;
        if (g_lfPreset.empty()) {  // a default NPC - her own preset, if an earlier Done made one
            g_ownPreset = OwnPresetName(a_npc);
            if (!g_ownPreset.empty() && OwnPresetComplete(g_ownPreset)) {
                g_lfPreset = g_ownPreset;
                logger::info("RealMenu: its own preset {} (from an earlier Done)", g_ownPreset);
            }
            // Its OBody sliders from before its first edit - from its
            // own look file when an earlier Done kept them there, else as it has them now
            g_obodyAtOpen = nullptr;
            if (!g_ownPreset.empty()) {
                if (std::ifstream in(PresetJslot(g_ownPreset)); in) {
                    const auto old = nlohmann::ordered_json::parse(in, nullptr, false);
                    g_obodyAtOpen = BodyToGoBackTo(a_npc, old);
                }
                if (g_obodyAtOpen.is_null()) {
                    g_obodyAtOpen = RaceSwitch::OBodyMorphs(a_npc);
                }
                logger::info("RealMenu: its OBody body before the edit: {} slider value(s)", g_obodyAtOpen.size());
            }
        }
        if (!g_lfPreset.empty()) {
            LoadPresetTints(g_lfPreset);
        } else if (!g_ownPreset.empty() && !OnPluginRace(a_npc)) {
            // 0.4.252 (user video 2026-11-29 09-45-35: whole body brown / black on High Elf - 'body colour = Skin Tone
            // 42A95452', an eye-socket colour): no own preset to load and not on her plugin race - her list was built with
            // her RECORD layers matched by index on another race's list (0.4.214 issue at session start). Race defaults.
            if (auto list = reinterpret_cast<RE::BSTArray<void*>*>(g_shadow + TintListOffset())) {
                const auto layers = base->tintLayers;
                const auto recordRace = base->race;
                base->tintLayers = nullptr;
                if (auto race = a_npc->GetRace()) {
                    base->race = race;  // as RebuildShadowTints: the race the actor has now
                }
                REL::Relocation<void (*)(RE::TESNPC*, RE::BSTArray<void*>*)> build{ Addr::Game(kBuildNpcTints) };
                build(base, list);
                base->race = recordRace;
                base->tintLayers = layers;
                logger::info("RealMenu: no own preset and not on its plugin race - its colour list uses {}'s default colours ({} layers)",
                    a_npc->GetRace() ? a_npc->GetRace()->GetFormEditorID() : "?", list->size());
            }
        }
    }

    // Its colours file vs its colour layers: BakedTint starts from the baked colours an earlier Done kept.
    void StartBakedTint(RE::Actor* a_npc, RE::TESNPC* a_base)
    {
        auto base = a_base;
        g_doneColoursChanged = false;
        g_tintsAtOpen = ShadowColors();
        {
            // Its colours file vs its colour layers
            REL::Relocation<void* (*)(void*)> listOf{ Addr::Game(kTintListOf) };
            nlohmann::ordered_json            saved;  // its baked colours from an earlier Done (its own look file)
            if (!g_ownPreset.empty()) {
                if (std::ifstream in(PresetJslot(g_ownPreset)); in) {
                    const auto old = nlohmann::ordered_json::parse(in, nullptr, false);
                    if (old.is_object() && old.contains("srmnpcBakedTint")) {
                        saved = old["srmnpcBakedTint"];
                    }
                    BakedTexturesLoad(old, base);
                }
            } else if (std::ifstream in(PresetJslot(g_lfPreset)); !g_lfPreset.empty() && in) {
                // a Lazy Follower whose look has what a preset brought (an earlier Done)
                const auto old = nlohmann::ordered_json::parse(in, nullptr, false);
                if (old.is_object() && old.contains(kLfLook)) {
                    g_setExtras = true;
                    if (old.contains("srmnpcBakedTint")) {
                        saved = old["srmnpcBakedTint"];
                    }
                    BakedTexturesLoad(old, base);
                }
            }
            BakedTint::Begin(a_npc, listOf(g_shadow + TintListOffset()), *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintWidth)),
                *reinterpret_cast<const std::uint32_t*>(Addr::Game(kTintHeight)), saved);
        }
    }

    // The menu's player reads, skee / FLICK variables and skee code now point at the NPC.
    void PatchForSession(RE::Actor* a_npc)
    {
        PatchSites(true);
        const auto refs = RedirectRefs();
        const auto raceDisp = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&a_npc->GetActorRuntimeData().race) - reinterpret_cast<std::uintptr_t>(a_npc));
        PatchSkeeCode(true, raceDisp);
        logger::info("RealMenu: {} player reads + {} skee / FLICK variable(s) now point at the NPC; skee code patched: {} (race at +{:X})",
            Sites().size(), refs, g_skeePatched, raceDisp);
    }

    // RaceMenu's Papyrus plugins: the NPC as their target (RaceMenuBase.OnReceiveTargetActor), then the menu.
    void ShowMenuOn(RE::Actor* a_npc)
    {
        auto chain = Papyrus::Chain::Make();
        HairPos::AddSessionStartSteps(*chain, a_npc);  // Hair Positioner on the NPC (0.5.59: own script or the patched one)
        AddTargetActorSteps(*chain, a_npc);
        const bool stood = StandUp(a_npc);  // sitting / in furniture -> standing
        if (HoldStill(a_npc, stood)) {  // a walking actor stops before the menu (no walk in place)
            chain->Then([](Papyrus::Done a_done) {
                SKSE::GetTaskInterface()->AddTask([a_done]() { WaitStopped(a_done, 15); });
                return true;
            });
    }
    chain->Then([](Papyrus::Done a_done) {
        const bool ok = Papyrus::CallStatic("Game", "ShowRaceMenu", a_done);
        if (!ok) {
            logger::error("RealMenu: could not call Game.ShowRaceMenu - undoing");
            SKSE::GetTaskInterface()->AddTask(End);
        }
        return ok;
    });
    chain->Run();
    }

    // While the session runs: skee / FLICK variables set after the first scan are caught; the menu never opened -> undo.
    void StartSessionWatch(std::uint32_t a_session)
    {
        const auto session = a_session;
        // skee / FLICK variables set after the first scan (lazy singletons).
        std::thread([session]() {
            while (g_active && g_session == session) {  // a quick Done + reopen does not leave two loops
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                SKSE::GetTaskInterface()->AddTask([session]() {
                    if (!g_active || g_session != session) {
                        return;
                    }
                    if (const auto n = RedirectRefs()) {
                        logger::info("RealMenu: {} more skee / FLICK variable(s) now point at the NPC", n);
                    }
                });
            }
        }).detach();

        // Safety: the menu never opened -> undo.
        std::thread([session]() {
            std::this_thread::sleep_for(std::chrono::seconds(10));
            SKSE::GetTaskInterface()->AddTask([session]() {
                if (g_active && !g_opened && g_session == session) {  // only this session (not a reopened one)
                    logger::warn("RealMenu: RaceSex Menu did not open within 10 s - undoing");
                    End();
                }
            });
        }).detach();
    }

    // Opens the real RaceMenu on a_npc: checks, session state, patches, then the menu (steps above).
    void Open(RE::Actor* a_npc)
    {
        if (!CanOpen(a_npc)) {
            return;
        }
        if (Teleport::IsLeaving(a_npc->GetFormID())) {
            logger::info("RealMenu: {} is just being sent back - RaceMenu not opened", a_npc->GetDisplayFullName());
            RE::DebugNotification("ShowRaceMenu NPC: that NPC is just going back. Open RaceMenu on it again");
            return;
        }
        auto base = a_npc->GetActorBase();
        // Its look is not on yet: first that, else the session starts from the plugin's face on the look's race
        if (const auto name = g_ownFinishPending.empty() ? LookNotOn(a_npc, true) : std::string();
            !name.empty() && a_npc->Is3DLoaded() && g_lookOpenWait.insert(name).second) {
            if (LeaveTurns(name) || !LookNotOn(a_npc, false).empty()) {
                logger::info("RealMenu: {} - own look {} goes on before RaceMenu opens", a_npc->GetDisplayFullName(), name);
                LookGuard::Begin(name, PresetJslot(name));
                ApplyOwnLook(a_npc, name, "RaceMenu is opening");
            }
            g_ownFinishPending = name;
            g_ownFinishActor = a_npc->GetFormID();
        }
        if (OpenAfterOwnPreset(a_npc)) {
            return;  // opened again once the last Done's own preset is on
        }
        g_shape.reset();  // a new session keeps its own FaceGen head shape
        ResetLookSets();
        BakedTexturesLoad(nullptr, nullptr);  // its own look's are read below
        logger::info("RealMenu: opening the real RaceMenu on {} [{:08X}]", a_npc->GetDisplayFullName(), a_npc->GetFormID());
        RepairHairParts(base, "RaceMenu opens");  // before the menu looks for its hair (the menu builds the head again)
        PrepareBakedHair(a_npc);  // its baked FaceGen hair for runtime head builds (race switch, extra sliders)
        Logging::NoteRecent(a_npc->GetFormID(), base->GetFormID());  // Recent tab
        Anims::Install();  // RaceMenu Enhancer idle buttons -> the NPC (0.4.62; once)

        ResetSessionFlags();
        SessionPlayerTintsKeep();
        RaceSwitch::PlayerBonesKeep();
        DetachTemplateFace(a_npc, "RaceMenu opened");  // else her head stays her template's
        OwnFaceData(base);
        g_shadow = MakeShadow(base);
        SkinToneFromTemplate(a_npc, "session start");  // before its colours are noted as original
        g_shadowRace = a_npc->GetRace();
        g_shadowFemale = base->GetSex() == RE::SEX::kFemale;
        g_tintsOriginal.clear();
        g_tintsTagged.clear();
        NoteOriginalColours(a_npc, "session start");  // the list is still her record's (before any preset colours)
        g_openRace = g_shadowRace;
        g_openFemale = g_shadowFemale;
        g_presetLoaded = false;
        PickSessionPreset(a_npc, base);
        {
            // Its look from an earlier Done with an extra face slider: the runtime head from the start, as in the world
            bool others = false;
            if (!g_ownPreset.empty() && g_lfPreset == g_ownPreset) {
                LookExpressions(g_ownPreset, &others);
            }
            g_extraFace = others;
        }
        {
            // a default NPC with no own preset yet, or one made with her original head + colours, shows her
            // baked head whenever her head is back to her plugin's (race, sex, parts, face sliders) and colours unchanged
            std::lock_guard lock(g_ownLookLock);
            g_bakedSession = !g_ownPreset.empty() && (g_lfPreset.empty() || g_bakedHeads.contains(base->GetFormID()));
        }
        StartBakedTint(a_npc, base);
        ApplyBodyTint(a_npc);  // her body colour from her Skin Tone (was the default grey)
        {
            std::lock_guard lock(g_lock);
            g_npc = a_npc->GetHandle();
        }
        g_slots[0] = reinterpret_cast<std::uintptr_t>(a_npc);
        g_slots[1] = reinterpret_cast<std::uintptr_t>(g_shadow);
        g_opened = false;
        g_sessionEdited = false;
        g_partsChanged.clear();
        g_erinSkin = -1;
        g_erinText = g_ownPreset.empty() ? std::string() : ErinTextOf(g_ownPreset);
        g_neckWeight = a_npc->GetActorBase() ? a_npc->GetActorBase()->weight / 100.0f : 0.0f;  // her face's neck
        g_hornsAtOpen = SkinHorns::Hidden(a_npc->GetActorBase());
        PartColoursOpened(a_npc->GetActorBase());
        g_spineAtOpen = GraphBool(a_npc, "bHeadTrackSpine");
        g_isNpcAtOpen = GraphBool(a_npc, "IsNPC");
        logger::info("RealMenu: its bHeadTrackSpine / IsNPC before the session: {} / {}", g_spineAtOpen, g_isNpcAtOpen);
        OpenOwnParts(a_npc);  // before the menu builds its lists
        if (auto mgr = RE::BGSSaveLoadManager::GetSingleton()) {
            g_playerIdAtOpen = mgr->currentPlayerID;
        }
        g_active = true;
        AddOns::Pause();  // editors that would edit the player; back in End
        const auto session = ++g_session;
        StartStepWatch(a_npc->GetHandle(), session);  // logs when the actor steps in place
        FaceSetFollowsRace("session start");  // before the menu builds her head
        SetRaceLabels(a_npc);  // Complexion / Facial Hair labels for her race (put back in End)
        PatchForSession(a_npc);

        ShowMenuOn(a_npc);

        StartSessionWatch(session);
    }
}
