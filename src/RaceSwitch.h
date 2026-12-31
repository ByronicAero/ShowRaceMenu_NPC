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
    // Main thread - ErinRace checks a_actor's "is Erin" again (it keeps that answer per actor; interface [5]).
    void ErinReverify(RE::Actor* a_actor, std::string_view a_why);

    // Main thread, NPC session (PlayerBones.cpp): the player's own bone sizes / positions kept at open, put back if something cleared
    // them (at the end and before a game save), forgotten at the end and when a save loads.
    void PlayerBonesKeep();
    void PlayerBonesBack(std::string_view a_when);
    void PlayerBonesForget();

    // 1.5 s later (main thread), if she is still an Erin race with 3D, only the Erin skin (SkinID) of her Erin
    // preset .ini (file name in Data/SKSE/Plugins/ErinRace/Preset) is loaded through MuErinRace's interface - ErinRace
    // drops her skin while she is on another race and Reset Lazy Follower brought nothing back.
    // The last game load had no preset file list (a save from before 0.4.171). Any thread.
    bool LoadedOldSave();

    // The races an actor has a kept look of in an older save (0.5.14: from 0.4.130-0.5.13 saves only). Main thread.
    std::vector<RE::FormID> KeptRacesOf(RE::FormID a_ref);

    // a_updateBody = also ErinRace.UpdateSkin (body follows the skin) - only when the actor stays Erin; after a
    // race change back to Erin, ErinRace's own setup does the body and an extra UpdateSkin left TWO Erin heads (Ciel).
    // Main thread: the text of an Erin extra preset (.ini) put on a_actor; shows after its next rebuild. False: not loaded.
    bool LoadErinText(RE::Actor* a_actor, const std::string& a_text, std::string_view a_why);

    // The player's Erin extras now (skin texture, extra colours, eyes) as the text of an Erin extra preset; "" when not on an Erin race
    // or with another ErinRace version. PutPlayerErinText: on the player again. Main / UI thread.
    std::string PlayerErinText();
    bool        PutPlayerErinText(const std::string& a_text);

    void LoadErinSkinLater(RE::Actor* a_actor, const std::string& a_preset, std::string_view a_why, bool a_updateBody = false);

    // An actor's (ref form ID) old kept races (KeptRacesOf) dropped - Reset NPC / Reset Lazy Follower. a_why: log.
    void ForgetActor(RE::FormID a_ref, std::string_view a_why);

    // 0.4.166 (user: undo a wrong preset inside the menu), UI thread, while RaceMenu is open (NPC session; 0.4.167 the
    // player's own too): the look for the race + sex now goes back to what it was when the menu opened on it / first
    // got to it (hotkey).
    void ResetRaceLook();
    // UI thread, RaceMenu open - the race + sex the actor is on now back to the race's defaults (hotkey).
    void DefaultRaceLook();  // no caller (its hotkey was removed, user 2026-12-17)
    // A race / sex was changed since this RaceMenu opened (a look before it is saved).
    bool ChangedThisMenu();
    // Main thread, for MeshBones: the bones with a value brought by a mesh / those values off, the bones drawn again.
    std::set<std::string> MeshBoneValues(RE::Actor* a_actor, bool a_first, bool a_female);
    void                  TakeOffMeshBones(RE::Actor* a_actor, bool a_first, bool a_female, const std::set<std::string>& a_bones, bool a_draw);
    // Main thread, the actor's 3D was just built again: after a race / sex change the old race's bone sizes go off it at once.
    void NewRace3D(RE::Actor* a_actor);

    // 0.4.167 (user: a hotkey to leave the menu and undo everything), UI thread, while RaceMenu is open (player or NPC):
    // sex and race back to the ones the menu opened on, their start look, then the menu closes like Done (no name box)
    // and this session's race / sex looks are not kept. Steps ~2.5 s apart.
    // False: not now (no menu, or no start look yet).
    bool LeaveAndUndo();
    // UI thread: the menu closes at once and nothing of it is saved; the look stays as it is (a reset follows). False: it could not.
    bool CloseWithoutSaving();

    // How long SwitchThen waits after each change: kFull = as long as every step of it takes, kShort = without the start look,
    // kFast = also the race change right after the sex change (the player).
    enum class Pace
    {
        kFull,
        kShort,
        kFast
    };

    // UI thread, RaceMenu open: the menu's actor switched to a race + sex through the menu's own calls (sex, then race), then
    // a_done(true) once the switch has settled; a_done(false) when it could not. Not called if the menu closes or another
    // switch starts. Each change is an undo step like one made by hand.
    void SwitchThen(RE::FormID a_race, bool a_female, std::function<void(bool)> a_done, Pace a_pace = Pace::kFull);
    // UI thread, RaceMenu open: a_done once the look of the last race / sex change is on and the panel has reloaded (5 s at most).
    void WhenLookIsOn(std::function<void(bool)> a_done);

    // UI thread: RaceMenu closed like Done, without the name box. a_what: log text.
    void CloseMenu(std::string_view a_what);

    // UI thread, RaceMenu open: the look the player has now counts as the one the menu opened with (Leave and undo, Reset race
    // look go back to it); undo steps and race / sex looks from before are gone.
    void StartFromNow();

    // Any thread - a change in the open
    // RaceMenu (a_what: the menu call / mod event, for the log). When nothing changes for a moment her look is kept as
    // one undo step (up to 100 per menu session).
    // RaceMenu mod events / preset loads (not RSM_SliderChange - the slider's menu call is its entry). UI thread.
    void NoteUndoEdit(std::string_view a_what);
    // Every panel -> game call while RaceMenu is open, before the game handles it (Probe's FxDelegate hook,
    // UI thread): a slider move (its value before / after) or another change (her look before / after).
    void NoteMenuCall(const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_argCount);
    // Skee added sculpt action a_id (a brush stroke,
    // Reset Sculpt / Mask, import) to its own undo stack - one undo step (Probe's movie Invoke hook: call('AddAction'), UI thread).
    void NoteSculptAction(int a_id);
    // UI thread, RaceMenu open: every face slider of the tab with RaceMenu's flag a_tab back to 0, as one undo step. How many were moved.
    int SlidersToZero(int a_tab);

    // 0.4.198, UI thread, right before a Presets-tab load (a_path; this plugin's own SRMNPC_ files are skipped): bones
    // that lose all their skee keys in the load are set back 1 s later (scale 1, old offsets off) - skee leaves them drawn.
    void BeforePresetLoad(std::string_view a_path);
    // UI thread, RaceMenu open (hotkeys): the look one step back / forward; a step on another race / sex switches the
    // menu there first (its own ChangeSex / ChangeRace, ~2.5 s each).
    void Undo();
    bool UndoRunning();  // an undo / redo step is going on: further presses wait in line
    bool LookOnItsWay();  // the look of the race + sex just picked is not on yet
    void Redo();

    // True once if the menu's last close was a Leave and undo (set when the
    // close event is seen, before RealMenu's End task runs; cleared by this call and by the next menu open).
    bool TakeLeftByUndo();

    // Reset NPC - every skee body slider value and node transform on the actor taken off (a preset load in a
    // session leaves them: RaceMenu, OBody keys; mods that set their own put them back on the next 3D load).
    // a_sameSkeleton: the actor keeps its race + sex - Mu Skeleton Editor's bone positions stay (SOFTBODY's mouth / breast
    // bones), else they go too. Main thread. Returns the number of body slider values taken off.
    std::size_t ClearBody(RE::Actor* a_actor, bool a_sameSkeleton);

    // The body sliders + RaceMenu's body scales of a look file (its .jslot) on the actor, instead of the ones the loaded save has.
    // a_newSkeleton: its race / sex was just changed. Main thread, before skee loads the look.
    void PutLookBody(RE::Actor* a_actor, const nlohmann::ordered_json& a_look, bool a_newSkeleton);

    // What the look file a_look (.jslot) puts on a_actor in skee, remembered until ForgetLookBodies: BodiesOutOfSave takes it out.
    // a_foreign: the look is on another race / sex than the plugin's. a_onlyInSave: an older save has it in its data, it is not on
    // the NPC in this game yet. Main thread.
    void NoteLookBody(RE::Actor* a_actor, const nlohmann::ordered_json& a_look, bool a_foreign, bool a_onlyInSave = false);
    void ForgetLookBody(RE::FormID a_ref);
    // The same for a Lazy Follower whose edit has its own file: its original preset's body sliders go into the save instead.
    void NoteFollowerBody(RE::Actor* a_actor, const nlohmann::ordered_json& a_look, const nlohmann::ordered_json& a_original, bool a_foreign);
    // Main thread, before the actor gets another race outside RaceMenu: Mu Skeleton Editor's bone keys of the old one off.
    void TakeOffBoneKeys(RE::Actor* a_actor);
    std::vector<RE::FormID> NotedLookBodies();
    // Main thread: the body, hand and feet paints ("Body [Ovl1]") the look of a_ref has. None: no look, or no paints in it.
    std::vector<std::string> LookPaints(RE::FormID a_ref);
    // Main thread: a save is being written, the looks' values are out of RaceMenu's data.
    bool LooksHeldForSave();
    void NoteHairPos(RE::FormID a_ref);  // its Hair Positioner values are in the look file now

    // After a load: the save goes with another version of the Lazy Followers preset a_preset than the one on the drive.
    bool FollowerBehind(const std::string& a_preset, bool a_edited);

    // Right before a save is written (kSaveGame): body sliders, body scales and paints of the noted looks leave skee's data (what
    // is shown stays), the OBody body from before the first edit goes in. They come back once the save is written, a_after is
    // run with them (main thread).
    void BodiesOutOfSave(std::function<void()> a_after);
    // The same at once, when a game load comes first. a_forget: the noted looks are forgotten too.
    void BodiesBackNow(bool a_forget);

    // Reset Lazy Follower - RaceMenu's own body scale keys (Body Scale tab) taken off the actor and its shown skeleton,
    // before its preset is loaded again. Other mods' keys stay. Main thread.
    void TakeOffBodyScales(RE::Actor* a_actor);

    // RaceMenu 0.4.16 (Skyrim 1.5.97) only: every paint off the NPC, its textures too. False: another version, nothing done.
    bool TakeOffPaints(RE::Actor* a_actor);

    // The actor's OBody body slider values (skee key "OBody",
    // with OBody's "obody_processed" marker) as [{ "name", "value" }], and putting such a list back (applied at once).
    nlohmann::ordered_json OBodyMorphs(RE::Actor* a_actor);
    std::size_t            PutOBodyMorphs(RE::Actor* a_actor, const nlohmann::ordered_json& a_values);

    // Reset NPC - The New Gentleman's genital size + addon back to TNG's defaults (its Papyrus calls). Main thread.
    void ResetTng(RE::Actor* a_actor);

    // Main thread - an NPC's own
    // skin (WNAM; Chooey's via SkyPatcher) with no body piece (armor addon) for its race now is set aside for the game run
    // (the race's skin is used); back on a race it fits it is put back. True if the skin changed (rebuild the body).
    // Its own skin is kept only on its plugin race and a sibling race, else the race's own body.
    // A skin / pieces from a preset (SetPresetSkin) are fitted to the race too.
    bool FitSkinToRace(RE::Actor* a_actor, std::string_view a_why);

    // What a preset brings for the body: the skin of the NPC it was saved from (body model + textures) and that skin's extra
    // pieces (armor addons: horns...), which go on the NPC's own skin where the whole skin can't be used.
    struct BodySkin
    {
        RE::TESObjectARMO*              skin = nullptr;    // the NPC's own skin (WNAM)
        bool                            raceSkin = false;  // it had none: the race's skin
        RE::FormID                      race = 0;          // the skin is used on this race only (0: the race it is set on)
        std::vector<RE::TESObjectARMA*> pieces;

        bool Empty() const { return !skin && !raceSkin && pieces.empty(); }
    };

    // What a_actor's body shows now - for a preset saved from it.
    BodySkin ShownSkin(RE::Actor* a_actor);

    // What a_npc got from a preset (on it or waiting for a race it fits).
    BodySkin PresetSkin(RE::TESNPC* a_npc);

    // Main thread: a_skin instead of what it got before (empty: its own skin). Only this NPC gets it. True if its skin
    // changed (its 3D must be rebuilt).
    bool SetPresetSkin(RE::TESNPC* a_npc, RE::TESRace* a_race, const BodySkin& a_skin, std::string_view a_why);

    // A game load / new game: every NPC's own skin back (the looks of that game put their pieces on again).
    void ForgetPresetSkins();

    // The record height (NAM6, multiplied with the race's height) a_npc got from a preset, none if it has its own.
    std::optional<float> PresetHeight(RE::TESNPC* a_npc);

    // Main thread: that record height on the NPC, its loaded 3D resized (none: its own height back).
    void SetPresetHeight(RE::Actor* a_actor, std::optional<float> a_height, std::string_view a_why);

    // A game load / new game: every NPC's own height back (the looks of that game put theirs on again).
    void ForgetHeights();

    // a_race is a sibling of a_npc's plugin race - its name
    // is the plugin race's name, alone or + more ("Breton" -> "Breton DZ"; vampire races share the name) and the NPC's own skin (WNAM) has a body piece for it.
    // There it keeps its own skin (FitSkinToRace). Any thread. (0.5.50-0.5.51 also kept its head / face / colours there -
    // removed in 0.5.52, user: warped face.)
    bool IsSiblingRace(RE::TESNPC* a_npc, RE::TESRace* a_race);

    // Every body morph value of a_actor under key a_key (name, value),
    // and replacing them all (old names under a_key cleared first; no mesh update - these keys are a script's value store).
    // Main thread / VM thread. SetKeyMorphs false: skee's interface missing.
    std::vector<std::pair<std::string, float>> KeyMorphs(RE::Actor* a_actor, const char* a_key);
    bool SetKeyMorphs(RE::Actor* a_actor, const char* a_key, const std::vector<std::pair<std::string, float>>& a_values);

    // TNG re-checks the NPC a_ms from now (its cover item under clothes for the NPC's sex then). Any thread.
    void TngRecheck(RE::Actor* a_actor, int a_ms, std::string_view a_why);

    // kDataLoaded: hooks the menu's ChangeRace / ChangeSex handlers (bytes checked) and watches the menu close.
    void Install();

    // kDataLoaded - deletes every SRMNPC_Switch_*.jslot and
    // SRMNPC_Undo_*.jslot (temporary looks of an open menu; a game closed / crashed with RaceMenu open left them).
    void DeleteLeftoverFiles();
}
