#pragma once

#include "RaceMenuOverlayOptionsCore.h"

// RaceMenuOverlayOptions - how many body, hand, feet and face paints RaceMenu has room for, picked with the
// sliders at the top of its paint tabs (RealMenu\PaintSlotSliders.cpp). RaceMenu reads these numbers from
// its settings file once, at the game start. Here they are changed in the running game, and everyone near who has paint slots gets the new
// ones at once. Nothing is written into RaceMenu's files or the save: without this mod RaceMenu's own numbers are back.
namespace RaceMenuOverlayOptions
{
    // Once, all plugins loaded and the settings read: the picked numbers in place before anything uses them.
    void Start();

    // The numbers can be changed with this RaceMenu.
    bool Available();

    // Main thread: RaceMenu makes a_actor's paint shapes again, all in one go. Only while Available().
    void BuildAgain(RE::Actor* a_actor);

    // Any thread. As picked (or RaceMenu's own), and RaceMenu's own.
    Numbers Shown();
    Numbers Own();

    // Any thread: a_number slots for a_part (0 - 3) from now on. Goes on once no other change came for a moment.
    void Pick(std::size_t a_part, int a_number);

}
