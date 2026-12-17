#pragma once

// RaceSwitch - 0.4.119: a race / sex change in RaceMenu (the player's own menu or a RaceMenu NPC session) keeps each
// race + sex its own look for the menu session: the look is saved before the change and put back when that race + sex
// is picked again. 0.4.130-0.5.13 also kept them after the menu closed, in the save; 0.5.14 (user): menu session only.

namespace RaceSwitch
{
    // Plugin load (0.4.130): the co-save callbacks (edited preset files; 0.5.14 older saves' kept looks read, not written).
    void InstallSave();

    // 0.4.227, kNewGame: option "Keep Modified NPC into a New Save" off -> every own look file is set aside
    // (.srmnpc.later, like a load of a save made before them) so the new game starts NPCs with their plugin look.
    void NewGame();

    // kPostPostLoad (0.4.132): MuErinRace's interface (for an Erin LF follower's Erin preset after a switch to Erin).
    void InitErin();
    // 0.4.188: main thread - ErinRace checks a_actor's "is Erin" again (it keeps that answer per actor; interface [5]).
    void ErinReverify(RE::Actor* a_actor, std::string_view a_why);

    // 0.4.162: 1.5 s later (main thread), if she is still an Erin race with 3D, only the Erin skin (SkinID) of her Erin
    // preset .ini (file name in Data/SKSE/Plugins/ErinRace/Preset) is loaded through MuErinRace's interface - ErinRace
    // drops her skin while she is on another race and Reset Lazy Follower brought nothing back.
    // 0.4.172: the last game load had no preset file list (a save from before 0.4.171). Any thread.
    bool LoadedOldSave();

    // 0.4.172: the races an actor has a kept look of in an older save (0.5.14: from 0.4.130-0.5.13 saves only). Main thread.
    std::vector<RE::FormID> KeptRacesOf(RE::FormID a_ref);

    // 0.4.264: a_updateBody = also ErinRace.UpdateSkin (body follows the skin) - only when the actor stays Erin; after a
    // race change back to Erin, ErinRace's own setup does the body and an extra UpdateSkin left TWO Erin heads (Ciel).
    void LoadErinSkinLater(RE::Actor* a_actor, const std::string& a_preset, std::string_view a_why, bool a_updateBody = false);

    // 0.4.131: an actor's (ref form ID) old kept races (KeptRacesOf) dropped - Reset NPC / Reset Lazy Follower. a_why: log.
    void ForgetActor(RE::FormID a_ref, std::string_view a_why);

    // 0.4.166 (user: undo a wrong preset inside the menu), UI thread, while RaceMenu is open (NPC session; 0.4.167 the
    // player's own too): the look for the race + sex now goes back to what it was when the menu opened on it / first
    // got to it (hotkey).
    void ResetRaceLook();
    // 0.4.180: UI thread, RaceMenu open - the race + sex the actor is on now back to the race's defaults (hotkey).
    void DefaultRaceLook();  // 0.5.120: no caller (its hotkey was removed, user 2026-12-17)

    // 0.4.167 (user: a hotkey to leave the menu and undo everything), UI thread, while RaceMenu is open (player or NPC):
    // sex and race back to the ones the menu opened on, their start look, then the menu closes like Done (no name box)
    // and this session's race / sex looks are not kept. Steps ~2.5 s apart.
    void LeaveAndUndo();

    // 0.4.278 (hotkey RaceMenu Reset Look, user 2026-12-03): back to her look at the menu's open - sex, race, then that
    // race's start look; the menu stays open. UI thread.
    void ResetToStartLook();

    // 0.4.191 (user 2026-11-26: RaceMenu Undo / Redo, player + NPC, race / sex too): any thread - a change in the open
    // RaceMenu (a_what: the menu call / mod event, for the log). When nothing changes for a moment her look is kept as
    // one undo step (up to 100 per menu session).
    // 0.4.194: RaceMenu mod events / preset loads (not RSM_SliderChange - the slider's menu call is its entry). UI thread.
    void NoteUndoEdit(std::string_view a_what);
    // 0.4.194: every panel -> game call while RaceMenu is open, before the game handles it (Probe's FxDelegate hook,
    // UI thread): a slider move (its value before / after) or another change (her look before / after).
    void NoteMenuCall(const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_argCount);
    // 0.5.104 (user 2026-12-16: Undo / Redo should take the Sculpt tab too): skee added sculpt action a_id (a brush stroke,
    // Reset Sculpt / Mask, import) to its own undo stack - one undo step (Probe's movie Invoke hook: call('AddAction'), UI thread).
    void NoteSculptAction(int a_id);

    // 0.4.198, UI thread, right before a Presets-tab load (a_path; this plugin's own SRMNPC_ files are skipped): bones
    // that lose all their skee keys in the load are set back 1 s later (scale 1, old offsets off) - skee leaves them drawn.
    void BeforePresetLoad(std::string_view a_path);
    // UI thread, RaceMenu open (hotkeys): the look one step back / forward; a step on another race / sex switches the
    // menu there first (its own ChangeSex / ChangeRace, ~2.5 s each).
    void Undo();
    void Redo();

    // 0.4.174 (user: Leave left her "Modified"): true once if the menu's last close was a Leave and undo (set when the
    // close event is seen, before RealMenu's End task runs; cleared by this call and by the next menu open).
    bool TakeLeftByUndo();

    // 0.4.149: Reset NPC - every skee body slider value and node transform on the actor taken off (a preset load in a
    // session leaves them: RaceMenu, OBody, MuSE keys; mods that set their own put them back on her next 3D load).
    // Main thread. Returns the number of body slider values taken off.
    std::size_t ClearBody(RE::Actor* a_actor);

    // 0.5.15 (user: Reset NPC changed the NPC's OBody preset): the actor's OBody body slider values (skee key "OBody",
    // with OBody's "obody_processed" marker) as [{ "name", "value" }], and putting such a list back (applied at once).
    nlohmann::ordered_json OBodyMorphs(RE::Actor* a_actor);
    std::size_t            PutOBodyMorphs(RE::Actor* a_actor, const nlohmann::ordered_json& a_values);

    // 0.4.202: Reset NPC - The New Gentleman's genital size + addon back to TNG's defaults (its Papyrus calls). Main thread.
    void ResetTng(RE::Actor* a_actor);

    // 0.5.31 (user video 2026-12-09 21-23-10: Eudora's body invisible on Argonian / UBE races): main thread - an NPC's own
    // skin (WNAM; Chooey's via SkyPatcher) with no body piece (armor addon) for its race now is set aside for the game run
    // (the race's skin is used); back on a race it fits it is put back. True if the skin changed (rebuild the body).
    // 0.5.50 (user): its own skin is kept only on its plugin race and a sibling race, else the race's own body.
    bool FitSkinToRace(RE::Actor* a_actor, std::string_view a_why);

    // 0.5.50 (user: "copy her look to a sibling race like Breton DZ"): a_race is a sibling of a_npc's plugin race - its name
    // is the plugin race's name, alone or + more ("Breton" -> "Breton DZ"; vampire races share the name) and the NPC's own skin (WNAM) has a body piece for it.
    // There it keeps its own skin (FitSkinToRace). Any thread. (0.5.50-0.5.51 also kept its head / face / colours there -
    // removed in 0.5.52, user: warped face.)
    bool IsSiblingRace(RE::TESNPC* a_npc, RE::TESRace* a_race);

    // 0.5.59 (Hair Positioner without the patched script): every body morph value of a_actor under key a_key (name, value),
    // and replacing them all (old names under a_key cleared first; no mesh update - these keys are a script's value store).
    // Main thread / VM thread. SetKeyMorphs false: skee's interface missing.
    std::vector<std::pair<std::string, float>> KeyMorphs(RE::Actor* a_actor, const char* a_key);
    bool SetKeyMorphs(RE::Actor* a_actor, const char* a_key, const std::vector<std::pair<std::string, float>>& a_values);

    // 0.5.41: TNG re-checks the NPC a_ms from now (its cover item under clothes for the NPC's sex then). Any thread.
    void TngRecheck(RE::Actor* a_actor, int a_ms, std::string_view a_why);

    // kDataLoaded: hooks the menu's ChangeRace / ChangeSex handlers (bytes checked) and watches the menu close.
    void Install();

    // 0.5.11 (user 2026-12-06: leftovers in CharGen\Exported): kDataLoaded - deletes every SRMNPC_Switch_*.jslot and
    // SRMNPC_Undo_*.jslot (temporary looks of an open menu; a game closed / crashed with RaceMenu open left them).
    void DeleteLeftoverFiles();
}
