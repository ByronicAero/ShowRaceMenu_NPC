// Inventory - 0.4.279 (user: "add the inventory system, checkbox / hotkey from Lazy Followers NG"). Ported from Lazy
// Followers NG (LF.cpp OpenInventory / InstallInventoryHook, RE in its Docs/game-inventory-menu-re.md):
//  - Open: an NPC's inventory opens like a follower's trade window (Papyrus Actor.OpenInventory(true) - any living,
//    loaded NPC, take / give); the player = the normal InventoryMenu. Pressed again on the same actor: closes it.
//  - The game's ContainerMenu lists only what its item filter (ID 51171) accepts: it hides non-playable / nameless items
//    (item test ID 51818) and, in NPC mode, the NPC's outfit items. Hooked at its 2 calls (51156+0xA6 build, 51157+0xA8
//    refresh): for a ContainerMenu opened by Open, the NPC's side (option Full Inventory NPC) and your side (Full
//    Inventory Player) show every item. Other containers / trades / looting stay vanilla.
//  - Your InventoryMenu (Tab / I): the item test's 5 calls (51866+0xD6, 51867+0xB3, 51868+0x125, 51873+0xA3,
//    51874+0xA5) hooked: Full Inventory Player shows every item there too.
//  - Lazy Followers NG hooks the same calls: a call another plugin already hooked is chained (ours calls theirs), so
//    both mods work side by side; a call that is not a plain call any more is left alone (warning).
// Game 1.6.1170 only (offsets inside the functions).

#include "Inventory.h"

#include "Hotkey.h"
#include "Papyrus.h"

namespace Inventory
{
    namespace
    {
        std::atomic<RE::FormID> g_invActor{ 0 };     // whose inventory Open opened last (0x14 = the player's)
        std::atomic<bool>       g_showAll{ false };  // the open ContainerMenu was opened by Open (every item shown)

        // The menu Open uses for a_ref: the player's own inventory, else the container (trade) menu.
        std::string_view MenuFor(RE::FormID a_ref) { return a_ref == 0x14 ? RE::InventoryMenu::MENU_NAME : RE::ContainerMenu::MENU_NAME; }

        // Main thread: the actor whose inventory Open opened, while that menu is up (0 = none).
        RE::FormID OpenFor()
        {
            auto       ui = RE::UI::GetSingleton();
            const auto who = g_invActor.load();
            return ui && who && ui->IsMenuOpen(MenuFor(who)) ? who : 0;
        }

        // a_fn on the main thread after a_ms.
        void After(int a_ms, std::function<void()> a_fn)
        {
            std::thread([a_ms, fn = std::move(a_fn)]() mutable {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddTask(std::move(fn));
            }).detach();
        }

        // The NPC's inventory did not open (2 s after the request): "every item" ends, so a trade opened another way later
        // shows the game's normal list.
        void ClearShowAllIfNotOpen()
        {
            auto ui = RE::UI::GetSingleton();
            if (g_showAll.load() && !(ui && ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME))) {
                g_showAll = false;
                logger::info("Inventory: the NPC's inventory did not open - every-item list switched off again");
            }
        }

        // Main thread: Open's work; a_tries counts the waits for an open inventory to close (0.1 s each, 2 s at most).
        void OpenRef(RE::FormID a_ref, int a_tries)
        {
            auto       ui = RE::UI::GetSingleton();
            const bool containerUp = ui && ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME);
            const bool inventoryUp = ui && ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME);
            if (containerUp || inventoryUp) {
                if (a_tries == 0) {
                    auto q = RE::UIMessageQueue::GetSingleton();
                    if (a_ref == OpenFor()) {  // the same actor again: close (no reopen)
                        if (q) {
                            q->AddMessage(MenuFor(a_ref), RE::UI_MESSAGE_TYPE::kHide, nullptr);
                        }
                        return;
                    }
                    if (q) {
                        q->AddMessage(containerUp ? RE::ContainerMenu::MENU_NAME : RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                    }
                }
                if (a_tries < 20) {
                    After(100, [a_ref, a_tries]() { OpenRef(a_ref, a_tries + 1); });
                }
                return;
            }
            auto actor = a_ref ? RE::TESForm::LookupByID<RE::Actor>(a_ref) : nullptr;
            if (actor && actor->IsPlayerRef()) {
                logger::info("Inventory: opening your inventory");
                g_invActor = 0x14;
                if (auto q = RE::UIMessageQueue::GetSingleton()) {
                    q->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                }
                return;
            }
            const char* why = nullptr;
            if (!actor) {
                why = "ShowRaceMenu NPC: look at an NPC first";
            } else if (actor->IsDead()) {
                why = "ShowRaceMenu NPC: that NPC is dead - loot the body instead";
            } else if (!actor->Is3DLoaded()) {
                why = "ShowRaceMenu NPC: that NPC is not nearby";
            }
            if (why) {
                RE::DebugNotification(why);
                return;
            }
            logger::info("Inventory: opening {} [{:08X}]'s inventory", actor->GetDisplayFullName(), actor->GetFormID());
            g_invActor = actor->GetFormID();
            g_showAll = true;
            Papyrus::CallMethod(actor, "Actor", "OpenInventory", {}, true);
            After(2000, []() { ClearShowAllIfNotOpen(); });
        }

        // A ContainerMenu closed ends Open's "show every item".
        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && !a_event->opening && a_event->menuName == RE::ContainerMenu::MENU_NAME) {
                    g_showAll = false;
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MenuSink g_menuSink;

        // The context ContainerMenu 51144 / 51146 builds for the filter (Lazy Followers NG RE).
        struct ContainerFilter
        {
            RE::TESObjectREFR* target;         // 00 the container / NPC
            std::uint32_t      mode;           // 08 ContainerMode: 2 = steal, 3 = NPC mode (the outfit part)
            std::int32_t       unk0C;          // 0C
            bool               containerSide;  // 10 true = the target's list, false = the player's
            bool               ownedOnly;      // 11
        };
        static_assert(offsetof(ContainerFilter, containerSide) == 0x10);

        using FilterFn = bool (*)(ContainerFilter*, RE::InventoryEntryData*);
        using ItemTestFn = bool (*)(RE::InventoryEntryData*);
        FilterFn   g_filter[2] = {};               // what each filter call went to (the game's 51171, or another plugin's hook)
        ItemTestFn g_itemTest = nullptr;           // the game's item test (51818): false = hidden (non-playable, no name ...)
        ItemTestFn g_invTest[5] = {};              // what each InventoryMenu item test call went to

        // An entry the item test rejected that is still a real item (its form exists, not gold - the menus show gold apart).
        bool ShowAnyway(RE::InventoryEntryData* a_entry)
        {
            auto obj = a_entry ? a_entry->object : nullptr;
            return obj && obj->GetFormID() != 0xF && RE::TESForm::LookupByID(obj->GetFormID()) && !g_itemTest(a_entry);
        }

        // The filter calls, hooked (one thunk per call, each chains to its own target): both lists of a ContainerMenu
        // opened by Open show every item (per option).
        template <std::size_t I>
        bool ContainerFilterHook(ContainerFilter* a_ctx, RE::InventoryEntryData* a_entry)
        {
            if (!a_ctx || !a_ctx->target || !g_showAll.load() || a_ctx->target->GetFormID() != g_invActor.load()) {
                return g_filter[I](a_ctx, a_entry);
            }
            const auto option = a_ctx->containerSide ? Hotkey::Option::kFullInvNpc : Hotkey::Option::kFullInvPlayer;
            if (!Hotkey::GetOption(option)) {
                return g_filter[I](a_ctx, a_entry);
            }
            ContainerFilter ctx = *a_ctx;
            ctx.mode = 0;  // the filter only reads it: not 3 = no outfit subtraction, not 2 = no steal checks
            if (g_filter[I](&ctx, a_entry)) {
                return true;
            }
            return ShowAnyway(a_entry);  // hidden by the item test only -> shown
        }

        // The item test calls in your InventoryMenu's list builders, one thunk per call (each chains to its own target).
        template <std::size_t I>
        bool InventoryItemTestHook(RE::InventoryEntryData* a_entry)
        {
            return g_invTest[I](a_entry) || (Hotkey::GetOption(Hotkey::Option::kFullInvPlayer) && ShowAnyway(a_entry));
        }

        // The target of the rel32 call at a_at, 0 when it is not an E8 call.
        std::uintptr_t CallTarget(std::uintptr_t a_at)
        {
            const auto* b = reinterpret_cast<const std::uint8_t*>(a_at);
            if (b[0] != 0xE8) {
                return 0;
            }
            std::int32_t rel;
            std::memcpy(&rel, b + 1, sizeof(rel));
            return a_at + 5 + static_cast<std::intptr_t>(rel);
        }

        // "the game's" / "another plugin's hook (chained)" for the log.
        const char* Whose(std::uintptr_t a_target, std::uintptr_t a_game) { return a_target == a_game ? "the game's" : "another plugin's hook (chained)"; }
    }

    void Open(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return;
        }
        OpenRef(a_actor->GetFormID(), 0);
    }

    bool CloseOpened()
    {
        const auto who = OpenFor();
        if (!who) {
            return false;
        }
        if (auto q = RE::UIMessageQueue::GetSingleton()) {
            q->AddMessage(MenuFor(who), RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
        return true;
    }

    void Install()
    {
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menuSink);
        }
        const auto runtime = REL::Module::get().version();
        if (runtime != REL::Version(1, 6, 1170, 0)) {
            logger::info("Inventory: game {} is not 1.6.1170 - Full Inventory off (the game's normal lists)", runtime.string("."sv));
            return;
        }
        const auto base = REL::Module::get().base();
        g_itemTest = reinterpret_cast<ItemTestFn>(REL::ID(51818).address());

        const auto           filter = REL::ID(51171).address();
        const std::uintptr_t sites[] = { REL::ID(51156).address() + 0xA6, REL::ID(51157).address() + 0xA8 };
        bool                 ok = true;
        for (auto at : sites) {
            if (!CallTarget(at)) {
                logger::warn("Inventory: the ContainerMenu item filter call at {:X} is not a plain call (another mod?) - Full Inventory NPC off", at - base);
                ok = false;
            }
        }
        if (ok) {
            const auto first = CallTarget(sites[0]);
            g_filter[0] = reinterpret_cast<FilterFn>(SKSE::GetTrampoline().write_call<5>(sites[0], ContainerFilterHook<0>));
            g_filter[1] = reinterpret_cast<FilterFn>(SKSE::GetTrampoline().write_call<5>(sites[1], ContainerFilterHook<1>));
            logger::info("Inventory: hooked the ContainerMenu item filter (2 calls, first was {}) - Open Inventory shows every item", Whose(first, filter));
        }

        const std::uintptr_t invSites[] = { REL::ID(51866).address() + 0xD6, REL::ID(51867).address() + 0xB3, REL::ID(51868).address() + 0x125,
            REL::ID(51873).address() + 0xA3, REL::ID(51874).address() + 0xA5 };
        for (auto at : invSites) {
            if (!CallTarget(at)) {
                logger::warn("Inventory: the InventoryMenu item test call at {:X} is not a plain call (another mod?) - Full Inventory Player off for your own inventory", at - base);
                return;
            }
        }
        const auto first = CallTarget(invSites[0]);
        g_invTest[0] = reinterpret_cast<ItemTestFn>(SKSE::GetTrampoline().write_call<5>(invSites[0], InventoryItemTestHook<0>));
        g_invTest[1] = reinterpret_cast<ItemTestFn>(SKSE::GetTrampoline().write_call<5>(invSites[1], InventoryItemTestHook<1>));
        g_invTest[2] = reinterpret_cast<ItemTestFn>(SKSE::GetTrampoline().write_call<5>(invSites[2], InventoryItemTestHook<2>));
        g_invTest[3] = reinterpret_cast<ItemTestFn>(SKSE::GetTrampoline().write_call<5>(invSites[3], InventoryItemTestHook<3>));
        g_invTest[4] = reinterpret_cast<ItemTestFn>(SKSE::GetTrampoline().write_call<5>(invSites[4], InventoryItemTestHook<4>));
        logger::info("Inventory: hooked the InventoryMenu item test (5 calls, first was {}) - your own inventory shows every item",
            Whose(first, reinterpret_cast<std::uintptr_t>(g_itemTest)));
    }
}
