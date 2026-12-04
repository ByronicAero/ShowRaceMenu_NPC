#pragma once

// Menu - the "ShowRaceMenu NPC" page in SKSE Menu Framework (pick the NPC, open RaceMenu's panel on it).

namespace Menu
{
    // Adds the page and listens for the framework window closing. Call at kPostLoad.
    void Register();

    // UI thread (0.4.217, Open Window hotkey): our window closed if open, else opened when a_mayOpen.
    void ToggleWindow(bool a_mayOpen);
}
