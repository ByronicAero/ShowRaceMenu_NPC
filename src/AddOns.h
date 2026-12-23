#pragma once

// AddOns - RaceMenu add-ons with an editor of their own that always edits the player (it asks the game for the player instead of
// going through RaceMenu). They can't follow an NPC session, so they are paused while one runs. So are EVG Conditional Idles'
// NPC animations (hands over a naked body, cold, tired...), which hide what is edited.
namespace AddOns
{
    // Main thread, before RaceMenu opens on an NPC: the add-ons hear no menu and no key / mouse events until Resume, so their
    // panel stays closed and RaceMenu's own shows.
    void Pause();

    // Main thread, once the session is over: they hear everything again, in the order they did before.
    void Resume();
}
