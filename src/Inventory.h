#pragma once

// Inventory - 0.4.279 (user: "add the inventory system, checkbox / hotkey from Lazy Followers NG"): the Open Inventory
// hotkey (the NPC under the crosshair: its inventory as a trade window, take / give) and the Full Inventory Player / NPC
// options (every item listed, also non-playable and outfit items). Ported from Lazy Followers NG (LF.cpp).

namespace Inventory
{
    // Main thread: opens a_actor's inventory (the player = the normal inventory). An inventory this opened that is
    // still up is closed instead when it is the same actor, else closed and the new one opened.
    void Open(RE::Actor* a_actor);

    // Main thread: an inventory opened by Open is up -> closed, true.
    bool CloseOpened();

    // kDataLoaded (after RealMenu::Install, which makes the trampoline): the ContainerMenu / InventoryMenu item hooks
    // (game 1.6.1170 only) + the menu-closed sink.
    void Install();
}
