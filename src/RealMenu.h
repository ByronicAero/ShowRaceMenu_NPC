#pragma once

// RealMenu - the game's real RaceMenu (RaceSexMenu + RaceMenu's skee) opened on an NPC: the menu's player reads are
// pointed at the NPC for the session (full switch, phase 1 prototype, 0.4.0).

namespace RealMenu
{
    // kDataLoaded: menu close watcher + the pointer slots next to the exe.
    void Install();

    // Main thread: redirect the menu to a_npc and open it (Game.ShowRaceMenu). Undone when the menu closes.
    void Open(RE::Actor* a_npc);

    // A session is running (from Open until the menu has closed and everything is put back).
    bool Active();

    // kPreLoadGame / kNewGame (0.4.98): default NPCs' own presets go on them again on their next 3D load.
    void OwnLooksGameLoading();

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
    void TintsToRaceDefaults(std::string_view a_why);

    // 0.4.126 (RaceSwitch, player's own RaceMenu): for a_ms the player's slider reloads keep her tint list (a race +
    // sex's look was just put back; the menu's reload 0.5 s later reset it to race defaults). 0 = off. Any thread.
    void GuardPlayerReloads(int a_ms);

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

    // Main thread (0.4.71, "Reset NPC"): an NPC with no Lazy Followers preset gets its own look back - skee's preset,
    // sculpt and extra morphs cleared, its own head parts / face / hair colour / weight written back, 3D rebuilt.
    // Body morphs and overlays are left alone (other mods' too). Not during a session.
    void ResetNpc(RE::Actor* a_npc);

    // kPostLoadGame (0.4.172, user: rescue saves made before 0.4.171): a save with no preset file list
    // (RaceSwitch::LoadedOldSave) - 3 s later each Lazy Follower whose preset is her original one (no .srmnpc.bak) but
    // whose race in the save isn't one her preset's head is made for gets that race back (the look of an edit made
    // after the save is stored nowhere - at least body and head match). Her next save keeps it. 0.4.173: then her whole
    // preset is reloaded like Reset Lazy Follower (body morphs / OBody, paints, transforms) + her Erin skin.
    void RescueOldSaveRaces();
}
