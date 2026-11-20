#pragma once

// RaceSwitch - 0.4.119: a race / sex change in RaceMenu (the player's own menu or a RaceMenu NPC session) keeps each
// race + sex its own look for the menu session: the look is saved before the change and put back when that race + sex
// is picked again. 0.4.130: kept after the menu closes too, in the save (SKSE co-save; user 2026-11-19).

namespace RaceSwitch
{
    // Plugin load (0.4.130): the co-save callbacks for the kept race / sex looks.
    void InstallSave();

    // kPostPostLoad (0.4.132): MuErinRace's interface (for an Erin LF follower's Erin preset after a switch to Erin).
    void InitErin();

    // 0.4.162: 1.5 s later (main thread), if she is still an Erin race with 3D, only the Erin skin (SkinID) of her Erin
    // preset .ini (file name in Data/SKSE/Plugins/ErinRace/Preset) is loaded through MuErinRace's interface - ErinRace
    // drops her skin while she is on another race and Reset Lazy Follower brought nothing back.
    // 0.4.172: the last game load had no preset file list (a save from before 0.4.171). Any thread.
    bool LoadedOldSave();

    // 0.4.172: the races an actor has a kept look of (from the save). Main thread.
    std::vector<RE::FormID> KeptRacesOf(RE::FormID a_ref);

    void LoadErinSkinLater(RE::Actor* a_actor, const std::string& a_preset, std::string_view a_why);

    // 0.4.131: the kept race / sex looks of one actor (ref form ID) dropped - Reset NPC / Reset Lazy Follower. a_why: log.
    void ForgetActor(RE::FormID a_ref, std::string_view a_why);

    // 0.4.166 (user: undo a wrong preset inside the menu), UI thread, while RaceMenu is open (NPC session; 0.4.167 the
    // player's own too): the look for the race + sex now goes back to what it was when the menu opened on it / first
    // got to it (hotkey).
    void ResetRaceLook();

    // 0.4.167 (user: a hotkey to leave the menu and undo everything), UI thread, while RaceMenu is open (player or NPC):
    // sex and race back to the ones the menu opened on, their start look, then the menu closes like Done (no name box)
    // and this session's race / sex looks are not kept. Steps ~2.5 s apart.
    void LeaveAndUndo();

    // 0.4.149: Reset NPC - every skee body slider value and node transform on the actor taken off (a preset load in a
    // session leaves them: RaceMenu, OBody, MuSE keys; mods that set their own put them back on her next 3D load).
    // Main thread. Returns the number of body slider values taken off.
    std::size_t ClearBody(RE::Actor* a_actor);

    // kDataLoaded: hooks the menu's ChangeRace / ChangeSex handlers (bytes checked) and watches the menu close.
    void Install();
}
