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
    // The player's own RaceMenu (Game.ShowRaceMenu) once the window closes. OpenPending: either one.
    void RequestOpenPlayer();
    bool OpenPending();

    // Several actors (Actors right-click "Open RaceMenu (N)"), in order. The first becomes the target and
    // opens when the window closes; each next one opens ~2 s after RaceMenu on the one before has closed (waits while a
    // SKSE Menu Framework window is open). Main thread.
    void RequestOpenQueue(const std::vector<RE::FormID>& a_refs);
    // Any thread: names still waiting in the queue (first = next) / drop them all.
    std::vector<std::string> QueueNames();
    void                     StopQueue();

    // SKSE Menu Framework closed: runs a pending RequestOpen.
    void OnFrameworkClosed();

    // Once the window closes a_ref is brought to you
    // (Teleport::BringThen), RaceMenu opens on her, and she is sent back when it closes. Main thread.
    // a_ref can be an NPC record with no actor in the game: a copy is placed for it and taken out again.
    void RequestOpenFar(RE::FormID a_ref);
}
