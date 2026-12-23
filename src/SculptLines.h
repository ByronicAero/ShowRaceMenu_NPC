#pragma once

// SculptLines - RaceMenu's Sculpt tab: the coloured lines on the preview head keep one width (no flicker).
namespace SculptLines
{
    // At RaceMenu's opening (its own and an NPC's): hooks the menu's draw function, once.
    void Install(RE::IMenu* a_menu);
}
