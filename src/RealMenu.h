#pragma once

#include "MissingPart.h"

// RealMenu - the game's real RaceMenu (RaceSexMenu + RaceMenu's skee) opened on an NPC: the menu's player reads are
// pointed at the NPC for the session (full switch, phase 1 prototype, 0.4.0).

namespace RealMenu
{
    // kDataLoaded: menu close watcher + the pointer slots next to the exe.
    void Install();

    // UI thread, before a race or sex change: the slider list lent to RaceMenu Enhancer's part picker as it was (EnhancerPicker.cpp).
    void TakeBackPickerSliders();

    // Main thread: redirect the menu to a_npc and open it (Game.ShowRaceMenu). Undone when the menu closes.
    void Open(RE::Actor* a_npc);

    // The plugin name when a_npc's face uses head parts from a mod RaceMenu can't edit (fitted to each NPC:
    // RedguarddiasporaRefinedSeries.esp, also used by Women of Skyrim Refined), else "". Open refuses those. Main thread.
    std::string UnsupportedLook(RE::Actor* a_npc);
    std::string UnsupportedLook(RE::TESNPC* a_base);  // the same for an NPC record (Actors list rows)

    // An actor whose NPC record the game made while playing (base FF...: a leveled bandit or guard, a spawned dragon) with no Lazy
    // Followers preset. That record is in the save, an edited look would be too, also with the mod gone - so RaceMenu is not opened
    // on it (Open refuses, Open RaceMenu greyed out). Resets still work on ones edited with an older version.
    bool MadeWhilePlaying(RE::Actor* a_npc);
    bool MadeWhilePlaying(RE::TESNPC* a_base);
    inline constexpr const char* kMadeWhilePlaying = "(made while playing)";  // Logging::Row::unsupported for those

    // a child actor (its race has the Child flag) - not listed, never opened in RaceMenu.
    bool IsChildActor(RE::Actor* a_actor);

    // A session is running (from Open until the menu has closed and everything is put back).
    bool Active();

    // Main thread: the running session (its menu may still be opening) is on this actor. It must stay loaded: the menu asks the
    // game for its 3D every frame and crashes without one.
    bool IsEditing(RE::FormID a_ref);

    // Main thread: a_handle's 3D is being loaded again with its look on already (a teleport): its eyes go into their place once it is there.
    void EyesAfterReload(RE::ActorHandle a_handle, int a_tries);

    // Main thread, in a session: a head part was changed, the hair colour of now onto its mesh once that is there.
    void HairColourOnNewPart(RE::Actor* a_npc);

    // UI thread, in RaceMenu: the hair colour is the one RaceMenu's Hair Color slider gives at a_position. False: a picked one or a preset's,
    // the slider cannot bring it back.
    bool HairColourOnSlider(double a_position);

    // kPreLoadGame / kNewGame (0.4.98): default NPCs' own presets go on them again on their next 3D load.
    void OwnLooksGameLoading();

    // kPostLoadGame (0.4.189): 3 s later, loaded NPCs whose own preset is not on them yet get it.
    void OwnLooksAfterLoad();

    // 0.4.201, game load (RaceSwitch, after the save's own look files are back on disk): the own look list read again
    // from disk. a_why: log text.
    void RescanOwnLooks(std::string_view a_why);

    // Any thread (0.4.102): something was changed in the running session (a_what for the log). Done after an edit
    // keeps a default NPC's look in her own preset (Logging page: Modified).
    void NoteEdit(std::string_view a_what);

    // 0.4.119 race / sex switch (RaceSwitch): a_actor's whole look saved with skee's own save into
    // CharGen\Exported\<a_name>.jslot; in a session her session colours go into its tintInfo. True if written.
    // a_colours false: without the own beard / eyebrow colours, the caller writes them (ColoursIntoLook).
    bool SaveSwitchPreset(RE::Actor* a_actor, const std::string& a_name, bool a_colours = true);

    // Any thread: the own beard / eyebrow colours of a_npc into a look.
    void ColoursIntoLook(nlohmann::ordered_json& a_look, RE::TESNPC* a_npc);

    // When RaceMenu opened last (util::NowMs).
    std::int64_t OwnMenuOpenedAt();

    // a head part as it can be saved: an Erin runtime copy (ErinRace.esm|BFFxxx) -> the part it was made
    // from (null if not found); any other part as it is.
    RE::BGSHeadPart* ErinRealPartOf(RE::BGSHeadPart* a_part);

    // a_actor's Lazy Followers Erin preset (file name in ErinRace\Preset; empty = none / not a Lazy Follower).
    std::string LfErinPresetOf(RE::Actor* a_actor);

    // In a session, her tint list built again if her race / sex is no longer the one it was built for;
    // Her face texture set follows the new race too (white shiny face on UBE heads).
    // a_why: log text.
    void TintsFollowRace(std::string_view a_why);

    // 0.4.168, in a session: her tint list built again for the race + sex she has (race default textures), before a
    // look file of the same race is loaded (Reset race look) - its Makeup textures are matched by the race's own ones;
    // on a list still holding picked textures they landed one layer off on every reset. a_why: log text.
    // In the player's own RaceMenu the player's colours / makeup go back to her race's defaults.
    // In a session her list gets the race's default colours (her record's own tint layers left out); also
    // called on an NPC's first visit to a race + sex.
    // a_bodyBuiltNext: the player's body is about to be built new - its colour is only stored, not put on the old body.
    void TintsToRaceDefaults(std::string_view a_why, bool a_bodyBuiltNext = false);
    // UI thread, right after the game's race / sex change: the new race + sex's colours at once, not with its look 0.3 s
    // later (the race's default skin / makeup showed until then). a_look: its saved look file's name, "" = first visit
    // (the race's defaults). The player: put on in the slider reload that follows (the game resets the colours there),
    // before the new head and body are built. An NPC in a session: on its colour list now.
    void ColoursForNewRace(const std::string& a_look);
    // 0.5.15, in an NPC session: her tint list built again from her RECORD colour layers (her plugin's - this mod never
    // writes them), as at a session start on her own race. For a first visit back to her plugin race + sex. a_why: log text.
    void TintsFromRecord(std::string_view a_why);

    // a Lazy Follower back on its original race + sex: its original look (backup of its preset) and face colours file.
    bool LfOriginalLook(RE::Actor* a_npc, nlohmann::ordered_json& a_out, std::filesystem::path& a_dds);

    // Main thread. If a_npc (not the player,
    // no Lazy Followers preset, a plugin look kept at data load) is on its plugin race + sex now, a_root (a first-visit
    // look file, skee's jslot format) gets its plugin head parts, face sliders / presets, weight, hair colour and skin
    // texture set; a_hairRgb = its plugin hair colour (none: no colour form). False = not its own race + sex / no look.
    bool OwnLookInto(RE::Actor* a_npc, nlohmann::ordered_json& a_root, std::optional<std::uint32_t>& a_hairRgb);

    // Main thread, right after the first-visit look loaded back on its plugin race + sex in a session: its plugin
    // head parts the load dropped (skee drops extra-flagged parts the record lists itself - Nyr's hair line, scar) go back
    // on, then its head is rebuilt. Returns how many went back.
    int PutBackOwnParts(RE::Actor* a_npc);

    // UI thread, RaceMenu Leave: "NPC Horns" of the NPC or the player as when RaceMenu opened.
    void HornsAsAtOpen();

    // For a_ms the player's slider reloads keep her tint list (a race +
    // sex's look was just put back; the menu's reload 0.5 s later reset it to race defaults). 0 = off. Any thread.
    void GuardPlayerReloads(int a_ms);

    // The panel calls the game (UI thread, before the game handles it): a race / sex change or the Hair Color slider ends the
    // hold on the player's hair colour.
    void NoteHairCall(std::string_view a_method);

    // For a_ms RaceMenu's own camera move after a sex / race change keeps the zoom the camera has
    // (after a sex change it zoomed out on NPCs). Any thread.
    void HoldMenuCamera(int a_ms);

    // Main thread (0.4.87): RaceMenu.psc's script object (quest RaceMenu.esp 0x800, script "RaceMenu"); empty if not found.
    RE::BSTSmartPointer<RE::BSScript::Object> RaceMenuScript();

    // Main thread (0.4.89, pale face after a load; 0.4.90 None too): RaceMenu.psc's _tintTypes[0] = 6 (Skin Tone) when it is 0, so its
    // next OnGameReload -> LoadDefaults doesn't save the just-loaded race defaults over its colour copy. a_moment: log text.
    void GuardTintTypes(std::string_view a_moment);

    // Main thread, a save was loaded: the player's hair colour and makeup from RaceMenu.psc's copy, at once. The script puts them on itself,
    // but only after its whole start-up: seconds of black hair and the race's default face colours on screen.
    void PlayerColoursAtLoad();

    // What a replacer's preset gave the player (eyes, face textures, face colours, body skin) as text for the save, "" = none;
    // read back from it ("" = none in this save); put on again after the load. Main thread.
    std::string PlayerLookForSave();
    void PlayerLookFromSave(const std::string& a_text);
    void PlayerLookAfterLoad();

    // Clean Everything / Reset Player: that look and the head parts it came with off the player, the race's own parts instead. Main thread.
    // True = taken off, false = the player has none, no value = not now (RaceMenu is open).
    std::optional<bool> RemovePlayerLook(std::string_view a_why);

    // Reset Player (hotkey, Logging page): an NPC's preset off the player and the own look from before it back on.
    // Main thread, RaceMenu closed.
    // a_stay: the RaceMenu it needs for the own look stays open afterwards (Reset Player pressed inside RaceMenu).
    void ResetPlayer(bool a_stay = false);
    // What it would do now: nothing, a normal head of the race (no own look kept), the own look. Any thread.
    enum class PlayerReset
    {
        kNothing,
        kRaceHead,
        kOwnFace
    };
    PlayerReset PlayerResetState();
    // A record's own ID in a_plugin from the ID in a preset. RaceMenu 0.4.16 writes a light plugin's place in the load order into it
    // ("KSHairdosSMP.esp|00F8A7" = record 8A7). Any thread.
    RE::FormID LocalIdIn(std::string_view a_plugin, RE::FormID a_id);
    // An NPC's look is on the player (Clean Everything takes only that off). Any thread.
    bool NpcLookOnPlayer();
    // The kept own look is not needed any more (Clean Everything, a preset of the user is on). Any thread.
    void ForgetOwnFace();
    // UI thread: the player's race / sex is about to be changed in RaceMenu - the look now is kept for Reset Player.
    void KeepOwnFaceForChange();
    // The kept own look on again through the player's RaceMenu, which opens and closes by itself once this mod's window is
    // closed. False: none kept. PlayerResetting: that runs or waits. Any thread.
    bool PutOwnFaceBack(bool a_stay = false);
    // Main thread: a_actor has an own look that is not on it yet in this loaded game (it waits or is on its way).
    bool OwnLookComes(RE::Actor* a_actor);
    bool PlayerResetting();
    // The kept own look as text for the save ("" = none) / back from it.
    std::string OwnFaceForSave();
    // Empty entries out of the head part list the game keeps for a race-changed NPC (ErinRace crashes on them on 1.7.104).
    // Main thread. Returns how many there were.
    std::size_t CleanOverlayParts(RE::TESNPC* a_npc);
    void        OwnFaceFromSave(const std::string& a_text);

    // A RaceMenu opened: notes which NPCs near the player are not drawn already.
    void PlayerMenuOpened();

    // The player's own RaceMenu closed (nothing in an NPC session).
    void PlayerMenuClosed();

    // The NPC of the running session (null if no session / she is gone). Any thread (0.4.62).
    RE::NiPointer<RE::Actor> SessionActor();

    // a_part is about to go on somebody: its mesh file is made when its own mesh is not installed. Any thread.
    void PrepareHeadPart(RE::BGSHeadPart* a_part);

    // A head part of a_npc changed (Scars, hair...): in a session on her, her face gets the live tint again (0.4.26).
    void HeadPartChanged(RE::TESNPC* a_npc, RE::BGSHeadPart* a_part);

    // RaceMenu.psc's Makeup list (RSM_AddTints, built from the player's tints) about to reach the menu: in a session
    // its strings (one argument each) are replaced with her tint list (0.4.31). True if replaced.
    bool FillMakeupList(RE::GFxMovie* a_movie, const RE::GFxValue* a_args, std::uint32_t a_count);

    // Main thread: the name RaceMenu is closed with while this lives. The game closes the menu only on a name and writes it to the
    // NPC's record: an NPC without one gets a stand-in for the call and is nameless again when this ends.
    class NameToClose
    {
    public:
        explicit NameToClose(RE::Actor* a_actor);
        ~NameToClose();
        NameToClose(const NameToClose&) = delete;
        NameToClose& operator=(const NameToClose&) = delete;

        std::string name;  // "" = no actor

    private:
        RE::TESNPC* nameless = nullptr;  // its record had no name
    };

    // UI thread, RaceMenu is about to close: off RaceMenu Enhancer's Presets panel, to the Sliders tab. Its panel fades out for half a
    // second; still open when RaceMenu closes, its pictures are gone by then and FLICK, which draws it, crashes the game.
    void LeaveEnhancerPanel();

    // Game -> panel GameDelegate call (0.4.94, user: no name box on an NPC; 0.4.95 from the FxDelegate::Invoke hook):
    // a_method + its arguments. In a session ShowTextEntry(true) after Done is swallowed (true) and the panel's
    // "name unchanged" answer ChangeName() is sent next frame.
    bool SkipNameEntry(const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_count);

    // Actor::DoReset3D hook: true = skip it (0.4.40: the player during a session - skee's player variable points at
    // the NPC then; done once at the session's end). 0.4.106: also an NPC during Reset NPC's clean preset load.
    // a_script: a script asked for it (Actor.QueueNiNodeUpdate).
    bool HoldPlayerReset3D(RE::Actor* a_actor, bool a_updateWeight, bool a_script);

    // After DoReset3D on the session's NPC (Probe hook): her session colours go back on her face.
    void AfterReset3D(RE::Actor* a_actor);

    // Main thread: put the SkinID line of a_npc's Lazy Followers Erin preset back to the one in its .srmnpc.bak
    // (the original before any SaveErinSkin), her RaceMenu preset's .jslot / .dds (colours) back from their backups,
    // and reload her 3D. Not during a session.
    void RestoreErinSkin(RE::Actor* a_npc);

    // kDataLoaded (0.4.71): every NPC's own head data as loaded from its plugins, for ResetNpc.
    void KeepOwnLooks();

    // Main thread (0.4.84, Logging page): each actor's look state - a Lazy Follower: "Modified" when this mod saved over
    // her preset (a .srmnpc.bak exists), else "LF Default"; any other NPC: "Modified" when her head data differs
    // from her own look kept at kDataLoaded, or (0.4.101) she has her own preset / a RaceMenu paint shown, else
    // "Default" ("?" = none kept). a_lf (0.4.88): true per actor that is
    // a Lazy Follower (the Logging page's right-click Reset picks Reset Lazy Follower / Reset NPC by it).
    std::vector<std::string> LookStates(const std::vector<RE::Actor*>& a_actors, std::vector<bool>* a_lf = nullptr);

    // One NPC of ModifiedForms: a ref or base form ID (Lazy Followers: as in their keep file) and whether she is a Lazy Follower.
    struct ModifiedForm
    {
        RE::FormID id = 0;
        bool       lf = false;
    };

    // Main thread (0.4.91, Logging page "Modified" tab): every NPC whose head data differs from her own look kept at
    // kDataLoaded (base IDs) + every Lazy Follower whose preset this mod saved over (a .srmnpc.bak exists).
    std::vector<ModifiedForm> ModifiedForms();

    // Main thread (0.5.36, user: mods removed after an edit): per actor (a_npcs[i] when a_actors[i] is null - not loaded),
    // what its saved look (own look file, a Lazy Follower's preset) names that the game no longer has - head parts (mod not
    // loaded / record gone / mesh missing), Skin Texture set, shown makeup layers, overlay and face textures. One
    // entry each; empty = nothing missing or no look file. Each new line is logged once as a warning (Plugin Status).
    std::vector<std::vector<MissingPart>> MissingParts(const std::vector<RE::Actor*>& a_actors, const std::vector<RE::TESNPC*>& a_npcs);

    // Main thread: for each of them (same lists as above), its saved look is held back after crashes (LookGuard).
    std::vector<bool> HeldBackLooks(const std::vector<RE::Actor*>& a_actors, const std::vector<RE::TESNPC*>& a_npcs);

    // Main thread (0.4.71, "Reset NPC"): an NPC with no Lazy Followers preset gets its own look back - skee's preset,
    // sculpt and extra morphs cleared, its own head parts / face / hair colour / weight written back, 3D rebuilt.
    // Body morphs and overlays are left alone (other mods' too). Not during a session.
    void ResetNpc(RE::Actor* a_npc);

    // The actor's look belongs into the save: a Lazy Follower (its own mod), or an NPC made while playing (no plugin record to
    // go back to).
    bool LookStaysInSave(RE::Actor* a_actor);

    // Export / Import (SharePack), main thread.
    // The NPC record of "_<plugin>_<id>" (null: its mod is not installed).
    RE::TESNPC* LookNpc(const std::string& a_owner);
    // One of Lazy Followers NG's followers (its look is that mod's preset).
    bool IsFollowersNpc(RE::TESNPC* a_npc);
    // The files of an NPC's edited look, its "_<plugin>_<id>" and the editor ID of the race it was made on. False: not edited.
    bool LookFilesOf(RE::TESNPC* a_npc, std::string& a_owner, std::filesystem::path& a_jslot, std::filesystem::path& a_dds, std::string& a_race);
    // a_look (a look file's data) + a_dds (its face colours file) become a_npc's edited look in place of the one it has, and go on
    // it when it is here. a_pack = folder name of the pack it is from (it is used as long as that is installed). False + a_why:
    // nothing changed.
    bool InstallLook(RE::TESNPC* a_npc, nlohmann::ordered_json a_look, const std::string& a_dds, const std::string& a_pack, std::string& a_why);

    // kPostLoadGame (first of all) / kNewGame: the save's data is in, also RaceMenu's. Bodies of looks that went on before it again.
    void GameIsLoaded();

    // kPostLoadGame, a save of the version that keeps looks in saves: NPCs that were reset get their record back at once, and the
    // edits of NPCs nobody went near stay out of the next save too.
    void CleanOlderSave();

    // kPostLoad: Lazy Followers NG's question before it puts a follower's preset on - which look and race to use ('LFLK').
    void ListenToLazyFollowers();

    // kSaveGame, right before the game writes the save: the edited NPCs' records lose their 'changed' marks for face, sex and
    // race, the original sex is on them while the save is written, and their bodies leave RaceMenu's data.
    void LooksOutOfSave();
    // The session NPC rebuilt 0.25 s from now (DoReset3D, as after Weight) - nothing without a session.
    void RebuildSessionNpcSoon(const char* a_why);
    // Main thread: the same at once.
    void RebuildSessionNpcNow(const char* a_why);
    // Main thread: the session NPC got the Erin extra preset a_name (file in ErinRace\Preset) - Done keeps it in its look.
    void NoteErinPreset(const std::string& a_name);
    // The Erin extra preset (+ picked skin) the session NPC has now, as .ini text ("" = none / not on an Erin race).
    std::string SessionErinPreset();
    // An NPC's first visit to a race / sex: the game's own face sliders + shapes as that race starts with (its first preset,
    // else 0). The game does this for the player; an NPC kept the old race's.
    // The face the game shares among all NPCs without face sliders of their own: emptied if something wrote into it. Any thread.
    void KeepFaceEmpty(std::string_view a_when);
    void FaceFollowsRace(RE::Actor* a_npc, std::string_view a_why);

    // Main thread, the same for an NPC back on its plugin race + sex: its own face sliders. False: it gets the race's defaults there
    // (another race, a Lazy Follower), nothing done.
    bool OwnFaceAtOnce(RE::Actor* a_npc);
    // The hair colour the NPC's race starts with (its default, else its first preset's, else the first in its list), 0xRRGGBB.
    std::optional<std::uint32_t> RaceHairColor(RE::Actor* a_npc);
    // RaceMenu's own CharGen.LoadPreset under the name it has while this mod's stands in for it (InstallLoadPresetFilter).
    inline constexpr const char* kOriginalLoadPreset = "SRMNPC_RealLoadPreset";
    // An NPC's head as its record has it: head parts, face sliders / shapes, weight.
    struct HeadNow
    {
        std::vector<RE::BGSHeadPart*>       parts;
        std::optional<RE::TESNPC::FaceData> face;
        float                               weight = 0.0f;
    };
    HeadNow HeadOf(RE::Actor* a_npc);
    // The head a look file (RaceMenu .jslot) gives the NPC on the race it is on now; no parts = not usable.
    HeadNow HeadFromLook(RE::Actor* a_npc, const nlohmann::ordered_json& a_look);
    // The session NPC gets a_head back on its record (the next head build shows it). False: nothing changed.
    bool PutHead(RE::Actor* a_npc, const HeadNow& a_head, std::string_view a_why);
    // Right after RaceMenu loaded the session NPC's look on its plugin race: the parts of a_before it left out go back on the
    // record: marked for the other sex only (some mods give a woman hair marked as men's), on a fitted head any (COtR's eyes and brows).
    void PutBackLeftOutParts(RE::Actor* a_npc, const std::vector<RE::BGSHeadPart*>& a_before);
    // Her plugin's race + sex (female) as kept at data load; none for an NPC made while playing.
    std::optional<std::pair<RE::FormID, bool>> OwnRaceSex(RE::TESNPC* a_npc);
    // a_race has no face texture set for a_npc's sex (the race's look is on its head part) and is not a_npc's plugin race + sex.
    bool NoFaceSetOn(RE::TESNPC* a_npc, RE::TESRace* a_race);

    // kPostLoadGame (0.4.172, user: rescue saves made before 0.4.171): a save with no preset file list
    // (RaceSwitch::LoadedOldSave) - 3 s later each Lazy Follower whose preset is her original one (no .srmnpc.bak) but
    // whose race in the save isn't one her preset's head is made for gets that race back (the look of an edit made
    // after the save is stored nowhere - at least body and head match). Her next save keeps it. 0.4.173: then her whole
    // preset is reloaded like Reset Lazy Follower (body morphs / OBody, paints, transforms) + her Erin skin.
    void RescueOldSaveRaces();


    // a temporary race / sex or undo look of an open menu ("SRMNPC_Switch_..." / "SRMNPC_Undo_...", deleted at close).
    bool IsTempLookFile(std::string_view a_path);

    // Main thread, NPC session - the session NPC's hair colour set to a_rgb (0xRRGGBB) like the Hair Color picker
    // does (her own colour form) + skee's in-memory preset, so a head build keeps it.
    // 0.5.24-0.5.31 could write a part's mesh placement
    // as its sculpt (Bijin mouth: every vertex -120 z). Sculpt hosts in a_jslot that are one uniform shift of more than
    // 5 units are taken out of the file before it is loaded. True if the file was changed.
    bool DropShiftedSculpt(const std::filesystem::path& a_jslot, std::string_view a_name);

    // a head part whose race / face
    // slider morph file (.tri) is not installed (Bijin NPCs SE ships none of 'actors\character\Adrianne\*.tri') gets the
    // one of a part that uses the same expression morphs, if that tri has the same vertex count. kDataLoaded.
    void FillMissingMorphs();

    // Empty spare mesh files made before Skyrim lists its loose files, for head meshes made during the game. SKSEPluginLoad.
    void ReserveMeshFiles();

    // plugins' BSA-only FaceGenMorphs morphs.ini files copied loose with our own BSA
    // reader, before skee reads them at kDataLoaded. SKSEPluginLoad.
    void CopyBsaMorphInis();

    // skee64 0.4.20's ReadMorphs hooked so RaceMenu also reads Meshes\ShowRaceMenuNPC\morphs.ini + expressions.ini. kPostLoad.
    void InstallMorphListHook();

    // 0.5.17 (user 2026-12-09, Chooey's Choice Eudora: face gone in RaceMenu / with overlays - its head part's mesh
    // CCAssets\Head\FemaleHead.nif is not in the download; only its baked FaceGen head hid it): a head part whose mesh is
    // not installed gets the mesh of an installed part of the same type whose morph files have the same vertex count
    // (best: same file name + sex + extra flag; Chooey 3832 = High Poly Head). In memory only. kDataLoaded.
    void FillMissingMeshes();

    // Main thread, data loaded: extracted meshes for the player's head parts that can't change shape (a replacer's preset).
    void FindPlayerMeshes();

    void SetSessionHairColor(RE::Actor* a_actor, std::uint32_t a_rgb);

    // Main thread, NPC session - the session NPC back to NO hair colour form (her hair colour then comes from her
    // head), its hair meshes drawn with a_rgb (0xRRGGBB, the tint they showed) until her next head build.
    void SetSessionHairNone(RE::Actor* a_actor, std::uint32_t a_rgb);

    // 0.4.265 (user video 2026-12-02 19-40-35; Frida: Ciel's record held TWO of ErinRace's runtime copies of head, lashes
    // and brows - 'ErinMorphs1_FemaleHeadErin*3' + '*24', lashes *2 + *23, brows *21 + *42 = stretched face, wrong lashes):
    // main thread - of ErinRace's copies ("ErinMorphs..." parts) only the newest per head part type stays on a_actor's
    // record (with its extra parts); returns how many were taken off. a_rebuild: her head is rebuilt then.
    // NOT called (its 4 s run came before the duplicates; which copy to keep is not known) - kept for the fix.
    int DedupeErinParts(RE::Actor* a_actor, std::string_view a_why, bool a_rebuild);

    // a side file of a_file - backup / previous /
    // set-aside / race note - "SRMNPC_<file name>.<kind>" next to it (no second SRMNPC_ when the file already has one).
    std::filesystem::path SideFile(const std::filesystem::path& a_file, std::string_view a_kind);
    // The same for a file path held as text (PathOf - never throws on a name the code page can't hold).
    inline std::filesystem::path SideFile(const std::string& a_file, std::string_view a_kind) { return SideFile(PathOf(a_file), a_kind); }

    // 0.4.262, data loaded: older "<file>.srmnpc.<kind>" side files and "ShowRaceMenu_..." own looks in the preset folders
    // renamed to the SRMNPC_ format (SideFile names).
    void MigrateSideFiles();

    // Freeze NPC Toggle hotkey - holds a_npc on its spot (RaceMenu's hold) until pressed again on it.
    // Main thread. True = frozen now.
    bool ToggleFreeze(RE::Actor* a_npc);
    // a_ref is frozen with Freeze NPC Toggle now. Any thread.
    bool IsFrozen(RE::FormID a_ref);

    // Outfit Toggle hotkey while RaceMenu is open - its actor's worn playable armor off / back on.
    // Main thread. True = off now.
    bool ToggleOutfit();

    // Helmet Toggle hotkey while RaceMenu is open - its actor's worn head-slot pieces (helmet, hood, circlet)
    // off / back on. Main thread. True = off now.
    bool ToggleHelmet();

    // What Outfit Toggle took off goes back on (RaceMenu closing). Main thread.
    void RestoreOutfit(std::string_view a_why);

    // Any thread (Clean Everything, after every edited NPC was reset): deletes the files this mod made - NPC look files, face colour
    // copies, extracted head part meshes, morph files. Not the user's presets, preset originals (.bak) or the settings.
    // Returns their number + the space they took on the drive (bytes).
    std::pair<std::size_t, std::uintmax_t> DeleteMadeFiles();

    // Any thread: the files this mod made that Clean Everything can delete, each with the space it takes on the drive.
    std::map<std::filesystem::path, std::uintmax_t> MadeFiles();

    // ResetInMenu.cpp: Reset NPC / Reset Player pressed in RaceMenu (Yes / No, closes without saving, resets, opens again). Main thread.
    void ResetInMenu(bool a_player);
    bool ResettingInMenu();  // that is going on: no other RaceMenu now. Any thread.

    // LookHold.cpp: RaceMenu's panel waits while a look goes on (race / sex change, preset), the player's too.
    // For a_ms from now (longer if it is held longer already); nothing if RaceMenu is closed. Any thread.
    void HoldMenu(int a_ms, std::string_view a_why);
    // The race / sex a preset needs is being changed (true) ... the preset is on (false).
    void HoldMenuForPreset(bool a_onItsWay);
    bool MenuHeld();
    // The player's own beard / eyebrow colour for the game save ("" = none) and from it.
    // Main thread: a_actor has a head whose face sliders are borrowed: they go to 0. False: it has not. (BorrowedSliders.cpp)
    bool ClearBorrowedFace(RE::Actor* a_actor, std::string_view a_why);
    // The save being loaded was made while the player's face sliders worked on such heads.
    void PlayerSlidersSeen(bool a_seen);
    std::string PlayerPartColoursForSave();
    void        PlayerPartColoursFromSave(const std::string& a_line);
    // Main thread: a bright copy of a_texture when that is too dark to take a hair tint. Null: not needed, not possible, or not read yet
    // (ask again).
    RE::NiPointer<RE::NiSourceTexture> TintableTexture(RE::NiSourceTexture* a_texture);
    // UI thread: RaceMenu's panel still has to reload its sliders for the look loaded last (0.5 s after it).
    bool PanelReloading();
    // "Please wait" in RaceMenu's status line.
    void TellWaiting();
    // UI thread, a call of the panel to the game: true = not now (Done and a race are sent again later).
    bool HoldsBack(std::string_view a_method, const RE::GFxValue* a_args, std::uint32_t a_argCount);
    // UI thread: RaceMenu opened / each of its frames.
    void MenuHoldOpened(RE::IMenu* a_menu);
    void MenuHoldFrame();

    // While one exists, calls through the panel's GameDelegate are this plugin's own and go through (UI thread).
    struct OwnMenuCall
    {
        OwnMenuCall();
        ~OwnMenuCall();
        OwnMenuCall(const OwnMenuCall&) = delete;
        OwnMenuCall& operator=(const OwnMenuCall&) = delete;
    };

    // Callback of the Reset Expressions slider (ExpressionReset.cpp).
    inline constexpr const char* kResetExpressions = "SRMNPC_ResetExpressions";

    // The symbol that means a tab in RaceMenu's search ("!mak" goes to MAKEUP), and a new one: the last character of a_typed, if it can be
    // one. Empty: turned off. Any thread.
    inline constexpr const char* kDefaultTabSymbol = "!";
    std::string                  TabSymbol();
    void                         PickTabSymbol(const std::string& a_typed);

    // Main thread, RaceMenu open: the number of paint slots has changed for these of the four parts. Their paint tabs are filled again.
    void PaintSlotsChanged(const std::array<bool, 4>& a_parts);
}
