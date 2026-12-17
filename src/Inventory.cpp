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
//  - 0.5.3 (user: "this mod's Full Inventory decides"): a hook that lives in LazyFollowersNG.dll is skipped (ours calls
//    the game's function), so LF NG's Full Inventory boxes do nothing; ours apply to every NPC trade window
//    (ContainerMenu NPC mode on a living actor: our Open, LF NG's Open Inventory, a follower's trade).
//  - 0.5.4 (user, idea from Follower Equip Control - GPLv3, no code copied): in an NPC's trade window, Ctrl (0.5.6;
//    was Shift) + click / Take / Give on a weapon, armor, ammo or torch: the NPC's side = equip / unequip it on
//    the NPC (no transfer), your side = give it and equip it on the NPC. Hook: the ContainerMenu transfer (ID 51141).
//    Just equips - the NPC's AI / outfit may put its own gear back later (user: "just equip").
//  - 0.5.16 (user): a child actor's side of a trade window always shows the game's normal list.
//  - 0.5.111 (SE port, user 2026-12-16): Skyrim SE 1.5.97 too. Its twins (matched in the two game dumps): list update
//    856A50, transfer 85EBC0, item test 88B3F0, filter 861560 (calls 8606C6 / 860806, same context layout), and the
//    InventoryMenu item test at 2 calls (88FEDA / 890018) - AE has 3 + 2 copies of those list builders, SE one of each.
// 0.5.124 (user 2026-12-17): every game build the plugin supports - 1.6.1170 / 1.7.104 / SE 1.5.97 hand-checked; on another
// 1.6 build each call site must call the expected game function (SiteOk), else that part stays off (warning).

#include "Inventory.h"

#include "Addr.h"
#include "Hotkey.h"
#include "Papyrus.h"
#include "RealMenu.h"

#include <MinHook.h>
#include <Windows.h>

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
        // 0.5.111: a game address by AE ID (1.6.x, Address Library) or its 1.5.97 RVA (SE).
        // 0.5.124: 0 when this build has no such ID (another 1.6 build) - the feature using it stays off.
        std::uintptr_t GameAt(std::uint64_t a_idAE, std::uintptr_t a_rvaSE)
        {
            return Addr::IsSE() ? Addr::Here(a_rvaSE) : Addr::ById(a_idAE);
        }

        // 0.5.124: a call site = the function's address + an offset checked on 1.6.1170 / 1.7.104; 0 when the ID is missing.
        std::uintptr_t SiteAt(std::uint64_t a_idAE, std::uintptr_t a_offset)
        {
            const auto fn = Addr::ById(a_idAE);
            return fn ? fn + a_offset : 0;
        }

        // 0.5.124: game builds whose call sites were checked by hand (1.6.1170, 1.7.104, SE 1.5.97). On another 1.6 build
        // a site must call exactly the expected game function (or another mod's hook on it) - else that part stays off.
        bool g_checked = true;

        FilterFn   g_filter[2] = {};               // what each filter call went to (the game's 51171, or another plugin's hook)
        ItemTestFn g_itemTest = nullptr;           // the game's item test (51818): false = hidden (non-playable, no name ...)
        ItemTestFn g_invTest[5] = {};              // what each InventoryMenu item test call went to

        // An entry the item test rejected that is still a real item (its form exists, not gold - the menus show gold apart).
        bool ShowAnyway(RE::InventoryEntryData* a_entry)
        {
            auto obj = a_entry ? a_entry->object : nullptr;
            return obj && obj->GetFormID() != 0xF && RE::TESForm::LookupByID(obj->GetFormID()) && !g_itemTest(a_entry);
        }

        // A ContainerMenu that is an NPC's inventory: opened by our Open, or (0.5.3) NPC mode on a living actor
        // (LF NG's Open Inventory, a follower's trade). Pickpocketing (mode 2), bodies and containers are not.
        bool IsNpcInventory(const ContainerFilter* a_ctx)
        {
            if (g_showAll.load() && a_ctx->target->GetFormID() == g_invActor.load()) {
                return true;
            }
            auto actor = a_ctx->target->As<RE::Actor>();
            return a_ctx->mode == 3 && actor && !actor->IsDead();
        }

        // 0.5.4 Ctrl + click equip. The transfer's item: InventoryEntryData-like (object first).
        using TransferFn = bool (*)(RE::ContainerMenu*, RE::TESBoundObject**, std::uint16_t, std::uint8_t);
        TransferFn g_transfer = nullptr;  // the game's ContainerMenu transfer (51141); a_mode 0 = yours -> NPC, 1 = NPC -> yours
        using ListUpdateFn = std::uint64_t (*)(RE::ItemList*, RE::Actor*);

        // Weapons, armor, ammo, torches: what Ctrl + click equips.
        bool Equippable(RE::TESBoundObject* a_obj)
        {
            return a_obj && (a_obj->IsWeapon() || a_obj->IsArmor() || a_obj->IsAmmo() || a_obj->GetFormType() == RE::FormType::Light);
        }

        // The Equip / Unequip Key held (0.5.7: Hotkeys page, Ctrl by default, (none) = off; 0.5.6 Ctrl; 0.5.4 Shift). Keyboard only.
        bool EquipKeyDown(RE::ContainerMenu* a_menu)
        {
            auto&        root = a_menu->GetRuntimeData().root;
            RE::GFxValue v;
            if (root.IsObject() && root.GetMember("_platform", &v) && v.IsNumber() && v.GetNumber() != 0.0) {
                return false;  // gamepad
            }
            const auto b = Hotkey::Get(Hotkey::Key::kEquipKey);
            const auto down = [](int a_vk) { return (GetAsyncKeyState(a_vk) & 0x8000) != 0; };
            return b.IsSet() && b.vk < 256 && down(static_cast<int>(b.vk)) && (!(b.mods & Hotkey::kModCtrl) || down(VK_CONTROL)) &&
                   (!(b.mods & Hotkey::kModShift) || down(VK_SHIFT)) && (!(b.mods & Hotkey::kModAlt) || down(VK_MENU));
        }

        // The living NPC whose trade window a_menu is (NPC mode or our Open), else null.
        RE::Actor* TradeActor(RE::ContainerMenu* a_menu)
        {
            auto ref = RE::TESObjectREFR::LookupByHandle(RE::ContainerMenu::GetTargetRefHandle());
            auto actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (!actor || actor->IsPlayerRef() || actor->IsDead()) {
                return nullptr;
            }
            const bool ours = g_showAll.load() && actor->GetFormID() == g_invActor.load();
            return ours || a_menu->GetContainerMode() == RE::ContainerMenu::ContainerMode::kNPCMode ? actor : nullptr;
        }

        // True when a_actor wears a_obj (any instance, either hand).
        bool Wears(RE::Actor* a_actor, RE::TESBoundObject* a_obj)
        {
            const auto inv = a_actor->GetInventory([a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
            const auto it = inv.find(a_obj);
            return it != inv.end() && it->second.second && it->second.second->IsWorn();
        }

        // True when a_actor has at least one a_obj.
        bool Has(RE::Actor* a_actor, RE::TESBoundObject* a_obj)
        {
            const auto inv = a_actor->GetInventory([a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
            const auto it = inv.find(a_obj);
            return it != inv.end() && it->second.first > 0;
        }

        // Next frame: both lists of the open trade window rebuilt (worn marks).
        void RefreshTradeLists(RE::FormID a_actor)
        {
            SKSE::GetTaskInterface()->AddTask([a_actor]() {
                auto ui = RE::UI::GetSingleton();
                auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : nullptr;
                auto list = menu ? menu->GetRuntimeData().itemList : nullptr;
                auto actor = RE::TESForm::LookupByID<RE::Actor>(a_actor);
                if (!list || !actor) {
                    return;
                }
                static const auto update = reinterpret_cast<ListUpdateFn>(GameAt(51031, 0x856A50));
                if (!update) {
                    return;  // 0.5.124: another 1.6 build without this ID
                }
                update(list, actor);
                update(list, RE::PlayerCharacter::GetSingleton());
            });
        }

        // The transfer, hooked: Ctrl + click on an equippable item in an NPC's trade window equips it on the NPC.
        bool TransferHook(RE::ContainerMenu* a_menu, RE::TESBoundObject** a_item, std::uint16_t a_count, std::uint8_t a_mode)
        {
            auto obj = a_item ? *a_item : nullptr;
            auto actor = a_menu && a_count && Equippable(obj) && EquipKeyDown(a_menu) ? TradeActor(a_menu) : nullptr;
            if (!actor || a_mode > 1) {
                return g_transfer(a_menu, a_item, a_count, a_mode);
            }
            auto eq = RE::ActorEquipManager::GetSingleton();
            if (a_mode == 1) {  // the NPC's side: toggle, no transfer
                if (Wears(actor, obj)) {
                    eq->UnequipObject(actor, obj, nullptr, 1, nullptr, false, false, true, true);
                    logger::info("Inventory: Ctrl + click - {} [{:08X}] took off {}", actor->GetDisplayFullName(), actor->GetFormID(), obj->GetName());
                } else {
                    eq->EquipObject(actor, obj, nullptr, 1, nullptr, false, false, true, true);
                    logger::info("Inventory: Ctrl + click - {} [{:08X}] put on {}", actor->GetDisplayFullName(), actor->GetFormID(), obj->GetName());
                }
                RefreshTradeLists(actor->GetFormID());
                return false;
            }
            const bool given = g_transfer(a_menu, a_item, a_count, a_mode);  // your side: give it, then equip it
            if (Has(actor, obj)) {
                eq->EquipObject(actor, obj, nullptr, 1, nullptr, false, false, true, true);
                logger::info("Inventory: Ctrl + click - gave {} to {} [{:08X}] and equipped it", obj->GetName(), actor->GetDisplayFullName(), actor->GetFormID());
                RefreshTradeLists(actor->GetFormID());
            }
            return given;
        }

        // The filter calls, hooked (one thunk per call, each chains to its own target): both lists of an NPC's
        // inventory show every item (per option).
        template <std::size_t I>
        bool ContainerFilterHook(ContainerFilter* a_ctx, RE::InventoryEntryData* a_entry)
        {
            if (!a_ctx || !a_ctx->target || !IsNpcInventory(a_ctx)) {
                return g_filter[I](a_ctx, a_entry);
            }
            const auto option = a_ctx->containerSide ? Hotkey::Option::kFullInvNpc : Hotkey::Option::kFullInvPlayer;
            if (!Hotkey::GetOption(option)) {
                return g_filter[I](a_ctx, a_entry);
            }
            // 0.5.16 (user): a child's side always shows the game's normal list (Full Inventory NPC skipped for children)
            if (a_ctx->containerSide) {
                if (auto actor = a_ctx->target->As<RE::Actor>(); actor && RealMenu::IsChildActor(actor)) {
                    return g_filter[I](a_ctx, a_entry);
                }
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

        // 0.5.5: where a_addr really goes - through hook jumps (E9 rel32, FF 25 = SKSE trampoline / detour stubs).
        std::uintptr_t JumpEnd(std::uintptr_t a_addr)
        {
            for (int i = 0; i < 6 && a_addr; ++i) {
                const auto* b = reinterpret_cast<const std::uint8_t*>(a_addr);
                std::int32_t rel;
                if (b[0] == 0xE9) {
                    std::memcpy(&rel, b + 1, sizeof(rel));
                    a_addr = a_addr + 5 + static_cast<std::intptr_t>(rel);
                } else if (b[0] == 0xFF && b[1] == 0x25) {
                    std::memcpy(&rel, b + 2, sizeof(rel));
                    std::memcpy(&a_addr, reinterpret_cast<const void*>(a_addr + 6 + static_cast<std::intptr_t>(rel)), sizeof(a_addr));
                } else {
                    break;
                }
            }
            return a_addr;
        }

        // The file name of the DLL / exe holding a_addr (after its jumps), "" when none (0.5.5).
        std::string ModuleOf(std::uintptr_t a_addr)
        {
            HMODULE mod = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(JumpEnd(a_addr)), &mod) || !mod) {
                return {};
            }
            char path[MAX_PATH]{};
            GetModuleFileNameA(mod, path, MAX_PATH);
            return PathText(PathOf(path).filename());
        }

        // True when a_addr leads into LazyFollowersNG.dll (0.5.3; 0.5.5 through its trampoline stub).
        bool InLazyFollowers(std::uintptr_t a_addr) { return _stricmp(ModuleOf(a_addr).c_str(), "LazyFollowersNG.dll") == 0; }

        // 0.5.124: a_at is a plain call usable here. On a hand-checked build: any plain call (as before). On another 1.6
        // build: it calls a_expected, or leads out of SkyrimSE.exe (another mod's hook on it) - a wrong offset in that
        // build's code calls some other game function and is refused.
        bool SiteOk(std::uintptr_t a_at, std::uintptr_t a_expected)
        {
            const auto target = a_at ? CallTarget(a_at) : 0;
            if (!target) {
                return false;
            }
            if (g_checked) {
                return true;
            }
            if (!a_expected) {
                return false;
            }
            if (target == a_expected) {
                return true;
            }
            const auto end = JumpEnd(target);
            if (end == a_expected) {
                return true;
            }
            HMODULE mod = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(end), &mod);
            return mod && mod != GetModuleHandleW(nullptr);  // another DLL = another mod's hook
        }

        // What a hooked call goes on to (0.5.3): LF NG's hook is skipped (the game's function), any other target kept.
        std::uintptr_t Next(std::uintptr_t a_prev, std::uintptr_t a_game) { return InLazyFollowers(a_prev) ? a_game : a_prev; }

        // "the game's" / "Lazy Followers NG's hook (skipped ...)" / "<dll>'s hook (chained)" for the log.
        std::string Whose(std::uintptr_t a_target, std::uintptr_t a_game)
        {
            if (a_target == a_game) {
                return "the game's";
            }
            if (InLazyFollowers(a_target)) {
                return "Lazy Followers NG's hook (skipped - this mod's Full Inventory decides)";
            }
            const auto dll = ModuleOf(a_target);
            return (dll.empty() ? std::string("another plugin") : dll) + "'s hook (chained)";
        }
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

    // 0.5.4: Ctrl + click equip (the ContainerMenu transfer, MinHook; its first bytes checked - another mod's hook = off).
    void InstallEquipClick()
    {
        const auto          at = GameAt(51141, 0x85EBC0);
        if (!at) {
            logger::warn("Inventory: this game build has no ContainerMenu transfer ID (51141) - Ctrl + click equip off");
            return;
        }
        const std::uint8_t want[] = { 0x48, 0x8B, 0xC4, 0x44, 0x88, 0x48, 0x20 };  // mov rax, rsp; mov [rax+20h], r9b
        const auto*        b = reinterpret_cast<const std::uint8_t*>(at);
        const bool         hooked = b[0] == 0xE9 || (b[0] == 0xFF && b[1] == 0x25);  // 0.5.5: another mod's hook (Follower Equip Control)
        if (!hooked && std::memcmp(b, want, sizeof(want)) != 0) {
            logger::warn("Inventory: the ContainerMenu transfer at {:X} is not as expected - Ctrl + click equip off", at - REL::Module::get().base());
            return;
        }
        const auto init = MH_Initialize();  // already done by Probe -> MH_ERROR_ALREADY_INITIALIZED
        if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(reinterpret_cast<void*>(at), reinterpret_cast<void*>(&TransferHook), reinterpret_cast<void**>(&g_transfer)) != MH_OK ||
            MH_EnableHook(reinterpret_cast<void*>(at)) != MH_OK) {
            logger::warn("Inventory: could not hook the ContainerMenu transfer - Ctrl + click equip off");
            return;
        }
        logger::info("Inventory: hooked the ContainerMenu transfer{} - Ctrl + click equips on the NPC in its trade window",
            hooked ? std::format(" (on top of {}'s hook - ours goes first)", ModuleOf(at)) : std::string());
    }

    void Install()
    {
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menuSink);
        }
        const auto runtime = REL::Module::get().version();
        const bool se = Addr::IsSE();  // 0.5.111: 1.5.97 twins
        // 0.5.115: 1.7.104 too - the AE IDs, every call site at the same offset (checked: Tools\ae1704, ae-1704-structure.md)
        // 0.5.124 (user 2026-12-17: 'NPC Inventory on other versions'): every game build the plugin runs on (Addr) - on an
        // unchecked 1.6 build each call site must call the expected game function (SiteOk), else that part stays off.
        if (!Addr::Supported()) {
            logger::info("Inventory: game {} not supported - Full Inventory off (the game's normal lists)", runtime.string("."sv));
            return;
        }
        g_checked = se || runtime == REL::Version(1, 6, 1170, 0) || runtime == REL::Version(1, 7, 104, 0);
        if (!g_checked) {
            logger::info("Inventory: game {} - its call sites are checked one by one (not one of the hand-checked builds)", runtime.string("."sv));
        }
        InstallEquipClick();
        const auto base = REL::Module::get().base();
        g_itemTest = reinterpret_cast<ItemTestFn>(GameAt(51818, 0x88B3F0));
        if (!g_itemTest) {
            logger::warn("Inventory: this game build has no item test ID (51818) - Full Inventory off");
            return;
        }

        const auto           filter = GameAt(51171, 0x861560);
        const std::uintptr_t sites[] = { se ? Addr::Here(0x8606C6) : SiteAt(51156, 0xA6), se ? Addr::Here(0x860806) : SiteAt(51157, 0xA8) };
        bool                 ok = true;
        for (auto at : sites) {
            if (!SiteOk(at, filter)) {
                logger::warn("Inventory: the ContainerMenu item filter call at {:X} is not the expected plain call (another mod / other game code?) - Full Inventory NPC off",
                    at ? at - base : 0);
                ok = false;
            }
        }
        if (ok) {
            const auto first = CallTarget(sites[0]);
            g_filter[0] = reinterpret_cast<FilterFn>(Next(SKSE::GetTrampoline().write_call<5>(sites[0], ContainerFilterHook<0>), filter));
            g_filter[1] = reinterpret_cast<FilterFn>(Next(SKSE::GetTrampoline().write_call<5>(sites[1], ContainerFilterHook<1>), filter));
            logger::info("Inventory: hooked the ContainerMenu item filter (2 calls, first was {}) - an NPC's inventory shows every item", Whose(first, filter));
        }

        std::vector<std::uintptr_t> invSites;
        if (se) {  // 0.5.111: SE has one copy of each list builder (AE 51866 / 51867 / 51873 -> 88FE30, 51868 / 51874 -> 88FF70)
            invSites = { Addr::Here(0x88FEDA), Addr::Here(0x890018) };
        } else {
            invSites = { SiteAt(51866, 0xD6), SiteAt(51867, 0xB3), SiteAt(51868, 0x125), SiteAt(51873, 0xA3), SiteAt(51874, 0xA5) };
        }
        for (auto at : invSites) {
            if (!SiteOk(at, reinterpret_cast<std::uintptr_t>(g_itemTest))) {
                logger::warn("Inventory: the InventoryMenu item test call at {:X} is not the expected plain call (another mod / other game code?) - Full Inventory Player off for your own inventory",
                    at ? at - base : 0);
                return;
            }
        }
        const auto first = CallTarget(invSites[0]);
        const auto game = reinterpret_cast<std::uintptr_t>(g_itemTest);
        g_invTest[0] = reinterpret_cast<ItemTestFn>(Next(SKSE::GetTrampoline().write_call<5>(invSites[0], InventoryItemTestHook<0>), game));
        g_invTest[1] = reinterpret_cast<ItemTestFn>(Next(SKSE::GetTrampoline().write_call<5>(invSites[1], InventoryItemTestHook<1>), game));
        if (!se) {
            g_invTest[2] = reinterpret_cast<ItemTestFn>(Next(SKSE::GetTrampoline().write_call<5>(invSites[2], InventoryItemTestHook<2>), game));
            g_invTest[3] = reinterpret_cast<ItemTestFn>(Next(SKSE::GetTrampoline().write_call<5>(invSites[3], InventoryItemTestHook<3>), game));
            g_invTest[4] = reinterpret_cast<ItemTestFn>(Next(SKSE::GetTrampoline().write_call<5>(invSites[4], InventoryItemTestHook<4>), game));
        }
        logger::info("Inventory: hooked the InventoryMenu item test ({} calls, first was {}) - your own inventory shows every item",
            invSites.size(), Whose(first, reinterpret_cast<std::uintptr_t>(g_itemTest)));
    }
}
