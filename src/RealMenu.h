#pragma once

// RealMenu - the game's real RaceMenu (RaceSexMenu + RaceMenu's skee) opened on an NPC: the menu's player reads are
// pointed at the NPC for the session (full switch, phase 1 prototype, 0.4.0).

namespace RealMenu
{
    // kDataLoaded: menu close watcher + the pointer slots next to the exe.
    void Install();

    // Main thread: redirect the menu to a_npc and open it (Game.ShowRaceMenu). Undone when the menu closes.
    void Open(RE::Actor* a_npc);

    // 0.5.53 (user): the plugin name when a_npc's face uses head parts from a mod RaceMenu can't edit (fitted to each NPC:
    // RedguarddiasporaRefinedSeries.esp, also used by Women of Skyrim Refined), else "". Open refuses those. Main thread.
    std::string UnsupportedLook(RE::Actor* a_npc);
    std::string UnsupportedLook(RE::TESNPC* a_base);  // 0.5.55: the same for an NPC record (Actors list rows)

    // 0.5.73 (user 2026-12-11: "disable those actors for now"): an actor the game made while playing (base and reference
    // FF..., a spawned dragon / leveled spawn) with no Lazy Followers preset - no look file can be kept for it, so RaceMenu is
    // not opened on it (Open refuses, Open RaceMenu greyed out). The record form: a_ref = its reference (0 = none).
    bool MadeWhilePlaying(RE::Actor* a_npc);
    bool MadeWhilePlaying(RE::TESNPC* a_base, RE::FormID a_ref);
    inline constexpr const char* kMadeWhilePlaying = "(made while playing)";  // Logging::Row::unsupported for those

    // 0.4.244 (user): a child actor (its race has the Child flag) - not listed, never opened in RaceMenu.
    bool IsChildActor(RE::Actor* a_actor);

    // A session is running (from Open until the menu has closed and everything is put back).
    bool Active();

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
    bool SaveSwitchPreset(RE::Actor* a_actor, const std::string& a_name);

    // 0.4.133: a head part as it can be saved: an Erin runtime copy (ErinRace.esm|BFFxxx) -> the part it was made
    // from (null if not found); any other part as it is.
    RE::BGSHeadPart* ErinRealPartOf(RE::BGSHeadPart* a_part);

    // 0.4.132: a_actor's Lazy Followers Erin preset (file name in ErinRace\Preset; empty = none / not a Lazy Follower).
    std::string LfErinPresetOf(RE::Actor* a_actor);

    // 0.4.119: in a session, her tint list built again if her race / sex is no longer the one it was built for;
    // 0.4.154: her face texture set follows the new race too (white shiny face on UBE heads).
    // a_why: log text.
    void TintsFollowRace(std::string_view a_why);

    // 0.4.168, in a session: her tint list built again for the race + sex she has (race default textures), before a
    // look file of the same race is loaded (Reset race look) - its Makeup textures are matched by the race's own ones;
    // on a list still holding picked textures they landed one layer off on every reset. a_why: log text.
    // 0.4.190: in the player's own RaceMenu the player's colours / makeup go back to her race's defaults.
    // 0.4.214: in a session her list gets the race's default colours (her record's own tint layers left out); also
    // called on an NPC's first visit to a race + sex.
    void TintsToRaceDefaults(std::string_view a_why);
    // 0.5.15, in an NPC session: her tint list built again from her RECORD colour layers (her plugin's - this mod never
    // writes them), as at a session start on her own race. For a first visit back to her plugin race + sex. a_why: log text.
    void TintsFromRecord(std::string_view a_why);

    // 0.5.97: a Lazy Follower back on its original race + sex: its original look (backup of its preset) and face colours file.
    bool LfOriginalLook(RE::Actor* a_npc, nlohmann::ordered_json& a_out, std::filesystem::path& a_dds);

    // 0.5.15 (user: back on its own race + sex = its default look, no Reset NPC): main thread. If a_npc (not the player,
    // no Lazy Followers preset, a plugin look kept at data load) is on its plugin race + sex now, a_root (a first-visit
    // look file, skee's jslot format) gets its plugin head parts, face sliders / presets, weight, hair colour and skin
    // texture set; a_hairRgb = its plugin hair colour (none: no colour form). False = not its own race + sex / no look.
    bool OwnLookInto(RE::Actor* a_npc, nlohmann::ordered_json& a_root, std::optional<std::uint32_t>& a_hairRgb);

    // 0.5.70: main thread, right after the first-visit look loaded back on its plugin race + sex in a session: its plugin
    // head parts the load dropped (skee drops extra-flagged parts the record lists itself - Nyr's hair line, scar) go back
    // on, then its head is rebuilt. Returns how many went back.
    int PutBackOwnParts(RE::Actor* a_npc);

    // 0.4.126 (RaceSwitch, player's own RaceMenu): for a_ms the player's slider reloads keep her tint list (a race +
    // sex's look was just put back; the menu's reload 0.5 s later reset it to race defaults). 0 = off. Any thread.
    void GuardPlayerReloads(int a_ms);

    // 0.4.275 (RaceSwitch, NPC session only): for a_ms RaceMenu's own camera move after a sex / race change is dropped
    // (it zoomed the camera out on NPCs). Any thread.
    void HoldMenuCamera(int a_ms);

    // Main thread (0.4.87): RaceMenu.psc's script object (quest RaceMenu.esp 0x800, script "RaceMenu"); empty if not found.
    RE::BSTSmartPointer<RE::BSScript::Object> RaceMenuScript();

    // Main thread (0.4.89, pale face after a load; 0.4.90 None too): RaceMenu.psc's _tintTypes[0] = 6 (Skin Tone) when it is 0, so its
    // next OnGameReload -> LoadDefaults doesn't save the just-loaded race defaults over its colour copy. a_moment: log text.
    void GuardTintTypes(std::string_view a_moment);

    // The NPC of the running session (null if no session / she is gone). Any thread (0.4.62).
    RE::NiPointer<RE::Actor> SessionActor();

    // A head part of a_npc changed (Scars, hair...): in a session on her, her face gets the live tint again (0.4.26).
    void HeadPartChanged(RE::TESNPC* a_npc, RE::BGSHeadPart* a_part);

    // RaceMenu.psc's Makeup list (RSM_AddTints, built from the player's tints) about to reach the menu: in a session
    // its strings (one argument each) are replaced with her tint list (0.4.31). True if replaced.
    bool FillMakeupList(RE::GFxMovie* a_movie, const RE::GFxValue* a_args, std::uint32_t a_count);

    // Game -> panel GameDelegate call (0.4.94, user: no name box on an NPC; 0.4.95 from the FxDelegate::Invoke hook):
    // a_method + its arguments. In a session ShowTextEntry(true) after Done is swallowed (true) and the panel's
    // "name unchanged" answer ChangeName() is sent next frame.
    bool SkipNameEntry(const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_count);

    // Actor::DoReset3D hook: true = skip it (0.4.40: the player during a session - skee's player variable points at
    // the NPC then; done once at the session's end). 0.4.106: also an NPC during Reset NPC's clean preset load.
    bool HoldPlayerReset3D(RE::Actor* a_actor, bool a_updateWeight);

    // 0.4.151: after DoReset3D on the session's NPC (Probe hook): her session colours go back on her face.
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
    // loaded / record gone / mesh missing), Skin Texture set, shown makeup layers, overlay and face textures. One readable
    // line each; empty = nothing missing or no look file. Each new line is logged once as a warning (Plugin Status).
    std::vector<std::vector<std::string>> MissingParts(const std::vector<RE::Actor*>& a_actors, const std::vector<RE::TESNPC*>& a_npcs);

    // Main thread (0.4.71, "Reset NPC"): an NPC with no Lazy Followers preset gets its own look back - skee's preset,
    // sculpt and extra morphs cleared, its own head parts / face / hair colour / weight written back, 3D rebuilt.
    // Body morphs and overlays are left alone (other mods' too). Not during a session.
    void ResetNpc(RE::Actor* a_npc);
    // 0.4.179: the session NPC rebuilt 0.25 s from now (DoReset3D, as after Weight) - nothing without a session.
    void RebuildSessionNpcSoon(const char* a_why);
    // 0.4.182: her plugin's race + sex (female) as kept at data load; none for an NPC made while playing.
    std::optional<std::pair<RE::FormID, bool>> OwnRaceSex(RE::TESNPC* a_npc);

    // kPostLoadGame (0.4.172, user: rescue saves made before 0.4.171): a save with no preset file list
    // (RaceSwitch::LoadedOldSave) - 3 s later each Lazy Follower whose preset is her original one (no .srmnpc.bak) but
    // whose race in the save isn't one her preset's head is made for gets that race back (the look of an edit made
    // after the save is stored nowhere - at least body and head match). Her next save keeps it. 0.4.173: then her whole
    // preset is reloaded like Reset Lazy Follower (body morphs / OBody, paints, transforms) + her Erin skin.
    void RescueOldSaveRaces();

    // 0.4.261 (user: one name format for the mod's files): a default NPC's own look file - "SRMNPC_<name>~<N>_<plugin>_<id>"
    // (older "ShowRaceMenu_..." files are still read). Not the temporary race / undo looks (IsTempLookFile).
    bool IsOwnLookFile(std::string_view a_fileName);

    // 0.4.261: a temporary race / sex or undo look of an open menu ("SRMNPC_Switch_..." / "SRMNPC_Undo_...", deleted at close).
    bool IsTempLookFile(std::string_view a_path);

    // 0.4.264: main thread, NPC session - the session NPC's hair colour set to a_rgb (0xRRGGBB) like the Hair Color picker
    // does (her own colour form) + skee's in-memory preset, so a head build keeps it.
    // 0.5.32 (user video 2026-12-05 18-15-24: teeth gone after Done): 0.5.24-0.5.31 could write a part's mesh placement
    // as its sculpt (Bijin mouth: every vertex -120 z). Sculpt hosts in a_jslot that are one uniform shift of more than
    // 5 units are taken out of the file before it is loaded. True if the file was changed.
    bool DropShiftedSculpt(const std::filesystem::path& a_jslot, std::string_view a_name);

    // 0.5.33 (user video 2026-12-05 18-31-44: face sliders did nothing on Bijin Adrianne): a head part whose race / face
    // slider morph file (.tri) is not installed (Bijin NPCs SE ships none of 'actors\character\Adrianne\*.tri') gets the
    // one of a part that uses the same expression morphs, if that tri has the same vertex count. kDataLoaded.
    void FillMissingMorphs();

    // 0.5.78 (user 2026-12-11: one start): plugins' BSA-only FaceGenMorphs morphs.ini files copied loose with our own BSA
    // reader, before skee reads them at kDataLoaded. SKSEPluginLoad.
    void CopyBsaMorphInis();

    // 0.5.81: skee64 0.4.20's ReadMorphs hooked so RaceMenu also reads Meshes\ShowRaceMenuNPC\morphs.ini + expressions.ini. kPostLoad.
    void InstallMorphListHook();

    // 0.5.17 (user 2026-12-09, Chooey's Choice Eudora: face gone in RaceMenu / with overlays - its head part's mesh
    // CCAssets\Head\FemaleHead.nif is not in the download; only its baked FaceGen head hid it): a head part whose mesh is
    // not installed gets the mesh of an installed part of the same type whose morph files have the same vertex count
    // (best: same file name + sex + extra flag; Chooey 3832 = High Poly Head). In memory only. kDataLoaded.
    void FillMissingMeshes();

    void SetSessionHairColor(RE::Actor* a_actor, std::uint32_t a_rgb);

    // 0.4.265: main thread, NPC session - the session NPC back to NO hair colour form (her hair colour then comes from her
    // head), its hair meshes drawn with a_rgb (0xRRGGBB, the tint they showed) until her next head build.
    void SetSessionHairNone(RE::Actor* a_actor, std::uint32_t a_rgb);

    // 0.4.265 (user video 2026-12-02 19-40-35; Frida: Ciel's record held TWO of ErinRace's runtime copies of head, lashes
    // and brows - 'ErinMorphs1_FemaleHeadErin*3' + '*24', lashes *2 + *23, brows *21 + *42 = stretched face, wrong lashes):
    // main thread - of ErinRace's copies ("ErinMorphs..." parts) only the newest per head part type stays on a_actor's
    // record (with its extra parts); returns how many were taken off. a_rebuild: her head is rebuilt then.
    // 0.4.266: NOT called (its 4 s run came before the duplicates; which copy to keep is not known) - kept for the fix.
    int DedupeErinParts(RE::Actor* a_actor, std::string_view a_why, bool a_rebuild);

    // 0.4.262 (user: everything starts with SRMNPC_, no ".srmnpc" endings): a side file of a_file - backup / previous /
    // set-aside / race note - "SRMNPC_<file name>.<kind>" next to it (no second SRMNPC_ when the file already has one).
    std::filesystem::path SideFile(const std::filesystem::path& a_file, std::string_view a_kind);
    // 0.5.100: the same for a file path held as text (PathOf - never throws on a name the code page can't hold).
    inline std::filesystem::path SideFile(const std::string& a_file, std::string_view a_kind) { return SideFile(PathOf(a_file), a_kind); }

    // 0.4.262, data loaded: older "<file>.srmnpc.<kind>" side files and "ShowRaceMenu_..." own looks in the preset folders
    // renamed to the SRMNPC_ format (SideFile names).
    void MigrateSideFiles();

    // 0.5.39 (user): Freeze NPC Toggle hotkey - holds a_npc on its spot (RaceMenu's hold) until pressed again on it.
    // Main thread. True = frozen now.
    bool ToggleFreeze(RE::Actor* a_npc);
    // 0.5.107 (user: Actors column Frozen): a_ref is frozen with Freeze NPC Toggle now. Any thread.
    bool IsFrozen(RE::FormID a_ref);

    // 0.5.39 (user): Outfit Toggle hotkey while RaceMenu is open - its actor's worn playable armor off / back on.
    // Main thread. True = off now.
    bool ToggleOutfit();

    // 0.5.45 (user): Helmet Toggle hotkey while RaceMenu is open - its actor's worn head-slot pieces (helmet, hood, circlet)
    // off / back on. Main thread. True = off now.
    bool ToggleHelmet();

    // 0.5.39: what Outfit Toggle took off goes back on (RaceMenu closing). Main thread.
    void RestoreOutfit(std::string_view a_why);
}
