#pragma once

// Edit - the NPC being edited (crosshair / console pick) and opening the real RaceMenu on her (RealMenu).

namespace Edit
{
    // Crosshair tracking (SKSE crosshair event). Call once at kDataLoaded.
    void Install();

    // Pick the target: the actor under the crosshair / the console's selected reference. Safe from any thread
    // (the work is queued to the main thread). 0.4.93: also opens the real RaceMenu on her when the menu window closes.
    void UseCrosshair();
    void UseConsole();

    // Main thread (0.4.36, hotkeys): the actor under the crosshair now (nullptr = none) / make a_actor the target.
    RE::Actor* CrosshairActor();
    void       SetTargetNow(RE::Actor* a_actor, std::string_view a_from);

    // "Name [form ID]" of the target, or "" when none. For the menu (any thread).
    std::string TargetText();

    // The target actor, nullptr when none / gone (any thread; use it on the main or UI thread).
    RE::Actor* Target();

    // Open the real RaceMenu on the target once the SKSE Menu Framework window closes (its own menu would sit
    // on top otherwise). Called by the menu's buttons.
    void RequestOpen();
    bool OpenPending();

    // SKSE Menu Framework closed: runs a pending RequestOpen.
    void OnFrameworkClosed();
}
