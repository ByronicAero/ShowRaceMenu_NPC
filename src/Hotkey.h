#pragma once

// Hotkey - the page's hotkeys (0.4.36, user): open RaceMenu on the player, open the real RaceMenu on the NPC under the
// crosshair (else the picked target), Reset Lazy Follower (her original skin / preset), Reset NPC (0.4.71), and
// (0.4.166) Reset race look and (0.4.167) Leave and undo inside the menu; (0.4.279) Open Inventory. Read from Windows on their own thread
// like Lazy Followers NG's hotkeys; stored in Data\SKSE\Plugins\ShowRaceMenuNPC\ShowRaceMenuNPC.json (0.4.206).

namespace Hotkey
{
    enum class Key
    {
        kPlayerMenu,
        kNpcMenu,
        kRestore,   // "Reset Lazy Follower"
        kResetNpc,  // "Reset NPC" (0.4.71). The resets also work in RaceMenu, on the actor it is open on (RealMenu::ResetInMenu)
        kLeaveUndo,  // "Leave and undo" (0.4.167): while RaceMenu is open only
        kUndo,          // "RaceMenu Undo" (0.4.191): while RaceMenu is open only
        kRedo,          // "RaceMenu Redo" (0.4.191): while RaceMenu is open only
        kOpenWindow,    // "Open Window" (0.4.217): opens / closes the mod's own window (Menu::ToggleWindow)
        kOpenInventory,  // "Open NPC Inventory" (0.4.279; 0.5.121 renamed, from Lazy Followers NG): the crosshair NPC's inventory (Inventory::Open)
        kEquipKey,       // "Inventory Equip Toggle" (0.5.7; 0.5.121 renamed): held while clicking in an NPC's trade window (Inventory.cpp); never fires
                         // on its own; Ctrl / Shift / Alt alone allowed; Ctrl by default, (none) = off
        kStopQueue,      // "Stop RaceMenu Queue" (0.5.8, user): drops the actors still waiting in the RaceMenu queue (Edit::StopQueue);
                         // in Poll, so it also works while RaceMenu is open
        kFreeze,         // "Freeze NPC Toggle" (0.5.39, user; 0.5.40 renamed): the NPC under the crosshair (else the nearest one in front) held on its spot
        kOutfit,         // "RaceMenu Outfit Toggle" (0.5.39, user; 0.5.40 renamed): while RaceMenu is open only - its actor's worn armor off / back on
        kHelmet,         // "RaceMenu Helmet Toggle" (0.5.45, user; 0.5.55 renamed): while RaceMenu is open only - its actor's helmet / hood / circlet off / back on
        kResetPlayer,    // "Reset Player": an NPC's preset off your own character, the own look back (RealMenu::ResetPlayer)
        kSafeMode        // "Safe Mode": held while a save starts to load = Safe Mode for that load (SafeModeHeld); never fires on its own; Alt + F by default
    };

    // On / off options kept in the same settings file (Logging page checkboxes). All off on a fresh install (user
    // 2026-12-17); a settings file keeps each one as the user set it.
    enum class Option
    {
        kConfirmPresets,  // Yes / No box before a Presets-tab Load / Save Preset and a Sculpt-tab Import / Export Head
        kKeepLooksNewGame,  // edited NPCs' look files used in a new game (off: set aside at kNewGame)
        kFullInvPlayer,     // your inventory lists every item
        kFullInvNpc,        // the NPC's side of Open Inventory lists every item
        kSafetyMode,        // on: saved NPC looks are NOT put on by themselves at 3D load / game load (LookGuard.cpp)
        kDetailedLog,       // the long diagnostic log lines (Skin / Skin3D / HEAD / HeadCheck / menu dumps)
        kPresetRaceSex,     // a preset loaded in RaceMenu (NPC or player): switched to the preset's race + sex first
        kHairFit,           // normal hairs fitted to heads of another size (HairFit.cpp)
        kUnisexHair,        // the other sex's parts in RaceMenu's Hair / Facial Hair / Scars slider (RealMenu\UnisexParts.cpp)
        kUnisexFacialHair,
        kUnisexScars
    };

    // A key: Windows virtual key + Ctrl / Shift / Alt (kModCtrl...). vk 0 = none.
    struct Binding
    {
        std::uint32_t vk = 0;
        std::uint32_t mods = 0;
        bool          IsSet() const { return vk != 0; }
    };
    constexpr std::uint32_t kModCtrl = 1;
    constexpr std::uint32_t kModShift = 2;
    constexpr std::uint32_t kModAlt = 4;

    void        Start();                        // kPostLoad: loads the settings file, starts the key reader thread
    Binding     Get(Key a_key);                 // any thread
    Binding     Default(Key a_key);             // the key it has on a fresh install, most have none
    void        Set(Key a_key, Binding a_binding); // saves the settings file; the key leaves any other hotkey
    void        BeginCapture(Key a_key);        // a key button: the next key pressed is bound to a_key
    void        CancelCapture();
    bool        Capturing(Key a_key);           // waiting for a key for a_key
    bool        CapturingAny();                 // waiting for a key for any hotkey
    bool        SafeModeHeld();                 // any thread: the Safe Mode key is held, or was in the last 1.5 s
    std::string Name(const Binding& a_binding); // "Ctrl + F7", "(none)"
    bool        GetOption(Option a_option);       // any thread
    void        SetOption(Option a_option, bool a_on);  // saves the settings file
    // a UI setting kept as text (settings file "ui" section; "" = not set). Any thread; Set saves the file.
    std::string GetText(const std::string& a_id);
    void        SetText(const std::string& a_id, const std::string& a_text);
}
