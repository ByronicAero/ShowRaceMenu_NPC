#pragma once

// Hotkey - the page's hotkeys (0.4.36, user): open RaceMenu on the player, open the real RaceMenu on the NPC under the
// crosshair (else the picked target), Reset Lazy Follower (her original skin / preset), Reset NPC (0.4.71), and
// (0.4.166) Reset race look and (0.4.167) Leave and undo inside the menu. Read from Windows on their own thread
// like Lazy Followers NG's hotkeys; stored in Data\SKSE\Plugins\ShowRaceMenuNPC.json.

namespace Hotkey
{
    enum class Key
    {
        kPlayerMenu,
        kNpcMenu,
        kRestore,   // "Reset Lazy Follower"
        kResetNpc,  // "Reset NPC" (0.4.71)
        kRaceReset,  // "Reset race look" (0.4.166): while RaceMenu is open only
        kLeaveUndo   // "Leave and undo" (0.4.167): while RaceMenu is open only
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
    void        Set(Key a_key, Binding a_binding); // saves the settings file; the key leaves any other hotkey
    void        BeginCapture(Key a_key);        // a key button: the next key pressed is bound to a_key
    void        CancelCapture();
    bool        Capturing(Key a_key);           // waiting for a key for a_key
    std::string Name(const Binding& a_binding); // "Ctrl + F7", "(none)"
}
