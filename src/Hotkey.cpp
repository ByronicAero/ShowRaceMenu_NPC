// Hotkey - the page's hotkeys (0.4.36, user): "Show RaceMenu" (the player's own), "Show RaceMenu on NPC" (the real
// RaceMenu on the NPC under the crosshair; 0.4.170: only that, no fallback to the picked target), "Reset Lazy Follower" (was "Restore Original
// Skin / Preset") and "Reset NPC" (0.4.71; an NPC with no Lazy Followers preset) for that NPC. 0.4.166: "Reset race
// look" - only while RaceMenu is open (on an NPC; 0.4.167 the player's own too): the look for the race on now back to
// the menu's start. 0.4.167: "Leave and undo" - race / sex / look back to the menu's start, then the menu closes.

#include "Hotkey.h"

#include "Edit.h"
#include "Inventory.h"
#include "Menu.h"
#include "Papyrus.h"
#include "Probe.h"
#include "RaceSwitch.h"
#include "RealMenu.h"

namespace Hotkey
{
    namespace
    {
        // Was Data/SKSE/Plugins/ShowRaceMenuNPC.json (moved on load).
        constexpr const char* kSettingsFile = "Data/SKSE/Plugins/ShowRaceMenuNPC/ShowRaceMenuNPC.json";
        constexpr const char* kOldSettingsFile = "Data/SKSE/Plugins/ShowRaceMenuNPC.json";

        // Every hotkey: its settings name and log name.
        struct Entry
        {
            Key         key;
            const char* id;
            const char* name;
        };
        constexpr Entry kEntries[] = {
            { Key::kPlayerMenu, "showRaceMenu", "ShowRaceMenu Player" },  // 0.5.121 names renamed (user; ids kept)
            { Key::kNpcMenu, "showRaceMenuNpc", "ShowRaceMenu NPC" },
            { Key::kRestore, "restoreOriginal", "Reset NPC" },  // one reset for both (was "Reset Lazy Follower")
            { Key::kResetNpc, "resetNpc", "Reset NPC (old key)" },
            { Key::kLeaveUndo, "leaveUndo", "RaceMenu Leave" },
            { Key::kUndo, "raceMenuUndo", "RaceMenu Undo" },
            { Key::kRedo, "raceMenuRedo", "RaceMenu Redo" },
            { Key::kOpenWindow, "openWindow", "Open Window" },
            { Key::kOpenInventory, "openInventory", "Open NPC Inventory" },
            { Key::kEquipKey, "equipKey", "Inventory Equip Toggle" },
            { Key::kStopQueue, "stopRaceMenuQueue", "Stop RaceMenu Queue" },
            { Key::kFreeze, "freezeNpc", "Freeze NPC Toggle" },
            { Key::kOutfit, "raceMenuOutfit", "RaceMenu Outfit Toggle" },
            { Key::kHelmet, "raceMenuHelmet", "RaceMenu Helmet Toggle" },
            { Key::kResetPlayer, "resetPlayer", "Reset Player" },
            { Key::kSafeMode, "safeMode", "Safe Mode" },
        };

        std::array<std::atomic<std::uint64_t>, 16> g_keys{};  // vk | mods << 32, per Key
        std::atomic<std::int64_t>                  g_safeHeldAt{ 0 };  // when the Safe Mode key was last seen held (util::NowMs)
        std::array<std::atomic<bool>, 11>         g_options{ false, false, false, false, false, false, false, true, true, true, true };  // per Option, until the settings file says otherwise
        constexpr const char*                     kOptionIds[11] = { "confirmPresets", "keepLooksInNewGame",
            "fullInventoryPlayer", "fullInventoryNpc", "safetyMode", "detailedLog", "presetRaceSex", "hairFit",
            "unisexHair", "unisexFacialHair", "unisexScars" };
        constexpr bool                            kOldDefaults[11] = { true, true, true, true, false, false, false, true, true, true, true };  // before 0.5.150
        std::atomic<bool>                         g_capturing{ false };
        std::atomic<Key>                          g_captureFor{ Key::kPlayerMenu };
        std::atomic<bool>                         g_capturePrimed{ false };  // first read of a capture done
        std::array<bool, 256>                     g_prev{};                  // poll thread only: last poll's key states
        std::mutex                                g_textLock;                // guards g_texts
        std::map<std::string, std::string>        g_texts;                   // UI settings as text ("ui")

        // Binding <-> one atomic value.
        std::uint64_t Pack(Binding a_b) { return static_cast<std::uint64_t>(a_b.vk) | static_cast<std::uint64_t>(a_b.mods) << 32; }
        Binding       Unpack(std::uint64_t a_v) { return { static_cast<std::uint32_t>(a_v), static_cast<std::uint32_t>(a_v >> 32) }; }

        // Writes every hotkey to the settings file.
        void Save()
        {
            try {
                nlohmann::json root;
                for (const auto& e : kEntries) {
                    const auto b = Get(e.key);
                    root["hotkeys"][e.id] = { { "vk", b.vk }, { "mods", b.mods } };
                }
                for (std::size_t i = 0; i < g_options.size(); ++i) {
                    root["options"][kOptionIds[i]] = g_options[i].load();
                }
                {
                    std::lock_guard lock(g_textLock);
                    for (const auto& [id, text] : g_texts) {
                        root["ui"][id] = text;
                    }
                }
                std::filesystem::create_directories(std::filesystem::path(kSettingsFile).parent_path());
                std::ofstream out(kSettingsFile, std::ios::trunc);
                out << root.dump(2);
            } catch (const std::exception& e) {
                logger::warn("Hotkey: settings not saved - {}", e.what());
            }
        }

        // The settings file from before 0.4.206 moved into the mod's folder (only when the new one is missing).
        void MoveOldSettings()
        {
            std::error_code ec;
            if (std::filesystem::exists(kSettingsFile, ec) || !std::filesystem::exists(kOldSettingsFile, ec)) {
                return;
            }
            std::filesystem::create_directories(std::filesystem::path(kSettingsFile).parent_path(), ec);
            if (std::filesystem::copy_file(kOldSettingsFile, kSettingsFile, ec) && !ec) {
                std::filesystem::remove(kOldSettingsFile, ec);
                logger::info("Hotkey: settings moved from {} to {}", kOldSettingsFile, kSettingsFile);
            } else {
                logger::warn("Hotkey: settings not moved to {} ({}) - the old file is read", kSettingsFile, ec.message());
            }
        }

        // Plain Enter (the numpad's too) on a key that works inside RaceMenu: RaceMenu uses Enter itself (naming the character), so
        // the hotkey went off with it. Ctrl / Shift / Alt + Enter is fine.
        bool ClashesWithRaceMenu(Key a_key, const Binding& a_binding)
        {
            if (a_binding.vk != VK_RETURN || a_binding.mods != 0) {
                return false;
            }
            switch (a_key) {
            case Key::kRestore:
            case Key::kResetNpc:
            case Key::kResetPlayer:
            case Key::kLeaveUndo:
            case Key::kUndo:
            case Key::kRedo:
            case Key::kOutfit:
            case Key::kHelmet:
                return true;
            default:
                return false;
            }
        }

        // Reads the hotkeys from the settings file (missing = none).
        void Load()
        {
            try {
                MoveOldSettings();
                std::ifstream in(kSettingsFile);
                if (!in) {
                    in.open(kOldSettingsFile);  // the move failed
                }
                if (!in) {
                    return;
                }
                const auto root = nlohmann::json::parse(in, nullptr, false);
                // A settings file from an older version: an option it doesn't have yet keeps that version's default
                // (all on but Logging) - only a fresh install starts with everything off.
                for (std::size_t i = 0; i < g_options.size(); ++i) {
                    g_options[i] = kOldDefaults[i];
                }
                if (root.is_object() && root.contains("options") && root["options"].is_object()) {
                    const auto& o = root["options"];
                    for (std::size_t i = 0; i < g_options.size(); ++i) {
                        if (o.contains(kOptionIds[i]) && o[kOptionIds[i]].is_boolean()) {
                            g_options[i] = o[kOptionIds[i]].get<bool>();
                        }
                    }
                    // The Sculpt tab's own box is one with the Presets tab's now: on if either was
                    if (o.contains("confirmSculpt") && o["confirmSculpt"].is_boolean() && o["confirmSculpt"].get<bool>()) {
                        g_options[static_cast<std::size_t>(Option::kConfirmPresets)] = true;
                    }
                    // 'Put Saved Looks on NPCs' (before 0.5.152) is Safe Mode the other way round
                    if (!o.contains("safetyMode") && o.contains("putSavedLooksOn") && o["putSavedLooksOn"].is_boolean()) {
                        g_options[static_cast<std::size_t>(Option::kSafetyMode)] = !o["putSavedLooksOn"].get<bool>();
                    }
                }
                if (root.is_object() && root.contains("ui") && root["ui"].is_object()) {
                    std::lock_guard lock(g_textLock);
                    for (const auto& [id, text] : root["ui"].items()) {
                        if (text.is_string()) {
                            g_texts[id] = text.get<std::string>();
                        }
                    }
                }
                if (!root.is_object() || !root.contains("hotkeys") || !root["hotkeys"].is_object()) {
                    return;
                }
                for (const auto& e : kEntries) {
                    const auto& k = root["hotkeys"];
                    if (k.contains(e.id) && k[e.id].is_object()) {
                        const Binding b{ k[e.id].value("vk", 0u), k[e.id].value("mods", 0u) };
                        if (ClashesWithRaceMenu(e.key, b)) {
                            logger::info("Hotkey: {} was set to Enter - ignored, RaceMenu uses that key itself", e.name);
                            continue;
                        }
                        g_keys[static_cast<std::size_t>(e.key)] = Pack(b);
                    }
                }
            } catch (const std::exception& e) {
                logger::warn("Hotkey: settings not read - {}", e.what());
            }
        }

        // Skyrim is the foreground window (no hotkeys while alt-tabbed).
        bool GameHasFocus()
        {
            HWND fg = GetForegroundWindow();
            if (!fg) {
                return false;
            }
            DWORD pid = 0;
            GetWindowThreadProcessId(fg, &pid);
            return pid == GetCurrentProcessId();
        }

        bool IsModifierVk(int a_vk)
        {
            switch (a_vk) {
            case VK_SHIFT:
            case VK_CONTROL:
            case VK_MENU:
            case VK_LSHIFT:
            case VK_RSHIFT:
            case VK_LCONTROL:
            case VK_RCONTROL:
            case VK_LMENU:
            case VK_RMENU:
            case VK_LWIN:
            case VK_RWIN:
                return true;
            default:
                return false;
            }
        }

        // Keys that can be bound: not mouse buttons, Esc, lock keys or Ctrl / Shift / Alt / Win on their own.
        bool Bindable(int a_vk)
        {
            return a_vk > VK_XBUTTON2 && a_vk != VK_ESCAPE && !IsModifierVk(a_vk) && a_vk != VK_CAPITAL && a_vk != VK_NUMLOCK && a_vk != VK_SCROLL;
        }

        // Ctrl / Shift / Alt held now.
        std::uint32_t HeldMods(const std::array<bool, 256>& a_now)
        {
            return (a_now[VK_CONTROL] ? kModCtrl : 0u) | (a_now[VK_SHIFT] ? kModShift : 0u) | (a_now[VK_MENU] ? kModAlt : 0u);
        }

        // Main thread: a hotkey may fire: in game, not paused (no menu, console or SKSE Menu Framework window open).
        bool Allowed()
        {
            auto ui = RE::UI::GetSingleton();
            if (!ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                return false;
            }
            return !SKSEMenuFramework::IsAnyBlockingWindowOpened();
        }

        std::atomic<std::int64_t> g_typedAt{ 0 };  // when a text box of RaceMenu was last seen open (util::NowMs)

        // UI thread: a text box is open in RaceMenu - the name box, or any field that has the typing focus (search, preset name, colour code).
        bool TypingInRaceMenu()
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie.get() : nullptr;
            if (!movie) {
                return false;
            }
            RE::GFxValue name;
            if (movie->GetVariable(&name, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance.textEntry._visible") && name.IsBool() && name.GetBool()) {
                return true;
            }
            RE::GFxValue selection, focus, type;
            if (!movie->GetVariable(&selection, "_global.Selection") || !selection.IsObject() || !selection.Invoke("getFocus", &focus) || !focus.IsString()) {
                return false;
            }
            const std::string path = focus.GetString();
            return !path.empty() && movie->GetVariable(&type, (path + ".type").c_str()) && type.IsString() && std::string_view(type.GetString()) == "input";
        }

        // Poll thread, every poll: notes ten times a second whether a text box is open in RaceMenu. The key that closes one (Enter) is still
        // down when its hotkey is looked at, the box is gone by then.
        void WatchTyping()
        {
            static int polls = 0;
            if (!Probe::RaceMenuOpen() || ++polls < 10) {
                return;
            }
            polls = 0;
            SKSE::GetTaskInterface()->AddUITask([]() {
                if (TypingInRaceMenu()) {
                    g_typedAt = util::NowMs();
                }
            });
        }

        // A binding the poll can read.
        bool Usable(const Binding& a_b) { return a_b.IsSet() && a_b.vk < 256; }

        // Main thread: the NPC without a name you look at. The game never puts one under the crosshair (nothing to show there), so
        // it is found with the camera: near you, and the middle of the screen on its body.
        RE::Actor* NamelessNpc()
        {
            const auto player = RE::PlayerCharacter::GetSingleton();
            const auto lists = RE::ProcessLists::GetSingleton();
            const auto camera = RE::PlayerCamera::GetSingleton();
            const auto root = camera ? camera->cameraRoot.get() : nullptr;
            if (!player || !lists || !root) {
                return nullptr;
            }
            const auto& from = root->world.translate;
            float       fx = root->world.rotate.entry[0][1], fy = root->world.rotate.entry[1][1];  // where it looks, on the ground
            const float length = std::sqrt(fx * fx + fy * fy);
            if (length < 0.1f) {
                return nullptr;  // straight up or down
            }
            fx /= length;
            fy /= length;
            constexpr float kNear = 250.0f, kBody = 40.0f;  // game units: about 3.5 m away, half a body wide
            RE::Actor*      best = nullptr;
            float           bestAhead = 0.0f;
            for (auto& handle : lists->highActorHandles) {
                const auto  actor = handle.get();
                const char* name = actor ? actor->GetDisplayFullName() : nullptr;
                if (!actor || actor->IsPlayerRef() || (name && name[0]) || actor->IsDisabled() || !actor->Is3DLoaded() ||
                    actor->GetPosition().GetDistance(player->GetPosition()) > kNear) {
                    continue;
                }
                const auto  to = actor->GetPosition() - from;
                const float ahead = to.x * fx + to.y * fy;
                if (ahead > 0.0f && std::abs(to.x * fy - to.y * fx) < kBody && (!best || ahead < bestAhead)) {
                    best = actor.get();
                    bestAhead = ahead;
                }
            }
            return best;
        }

        // Main thread: the NPC a hotkey acts on - the actor under the crosshair (becomes the target). 0.4.170 (user: the
        // hotkey opened the menu on an earlier target nowhere in sight): no NPC under the crosshair = nothing happens
        // (the Logging page's buttons still use the picked target).
        RE::Actor* HotkeyNpc()
        {
            if (auto actor = Edit::CrosshairActor(); actor && !actor->IsPlayerRef()) {
                Edit::SetTargetNow(actor, "hotkey crosshair");
                return actor;
            }
            if (auto actor = Edit::CrosshairActor() ? nullptr : NamelessNpc()) {
                logger::info("Hotkey: the NPC in front has no name, so it is never under the crosshair - {:08X} taken", actor->GetFormID());
                Edit::SetTargetNow(actor, "hotkey, no name");
                return actor;
            }
            logger::info("Hotkey: no NPC under the crosshair - nothing done");  // shows the key reached this plugin
            RE::DebugNotification("ShowRaceMenu NPC: look at an NPC first");
            return nullptr;
        }

        // The NPC under the crosshair, else the nearest living NPC in front of
        // you (within 6 m, inside a 60 degree cone). Main thread; null = none.
        RE::Actor* FreezeNpc()
        {
            if (auto actor = Edit::CrosshairActor(); actor && !actor->IsPlayerRef()) {
                return actor;
            }
            auto player = RE::PlayerCharacter::GetSingleton();
            auto lists = RE::ProcessLists::GetSingleton();
            if (!player || !lists) {
                return nullptr;
            }
            const auto  from = player->GetPosition();
            const float heading = player->GetAngleZ();
            const float fx = std::sin(heading), fy = std::cos(heading);
            RE::Actor*  best = nullptr;
            float       bestDist = 6.0f * 70.0f;  // ~6 m in game units
            for (auto& handle : lists->highActorHandles) {
                auto actor = handle.get();
                if (!actor || actor->IsDead() || actor->IsDisabled() || !actor->Is3DLoaded()) {
                    continue;
                }
                const auto  to = actor->GetPosition() - from;
                const float dist = std::sqrt(to.x * to.x + to.y * to.y);
                if (dist < 1.0f || dist >= bestDist || (to.x * fx + to.y * fy) / dist < 0.866f) {
                    continue;
                }
                best = actor.get();
                bestDist = dist;
            }
            return best;
        }

        // Main thread: the hotkey's action.
        void Run(Key a_key)
        {
            if (RealMenu::Active() || RealMenu::ResettingInMenu()) {
                return;
            }
            switch (a_key) {
            case Key::kPlayerMenu:
                logger::info("Hotkey: Show RaceMenu (player)");
                Papyrus::CallStatic("Game", "ShowRaceMenu", [](const Papyrus::Variable&) {});
                break;
            case Key::kNpcMenu:
                if (auto npc = HotkeyNpc()) {
                    logger::info("Hotkey: ShowRaceMenu NPC");
                    RealMenu::Open(npc);
                }
                break;
            case Key::kRestore:
            case Key::kResetNpc:  // one reset - RestoreErinSkin picks Lazy Follower or any NPC
                if (auto npc = HotkeyNpc()) {
                    logger::info("Hotkey: Reset NPC");
                    RealMenu::RestoreErinSkin(npc);
                }
                break;
            case Key::kResetPlayer:
                logger::info("Hotkey: Reset Player");
                RealMenu::ResetPlayer();
                break;
            case Key::kLeaveUndo:  // inside the menu only (Poll)
            case Key::kUndo:
            case Key::kRedo:
            case Key::kOpenWindow:  // in Poll (it also closes the window)
            case Key::kEquipKey:    // read by Inventory.cpp while clicking
            case Key::kSafeMode:    // asked when a save starts to load (SafeModeHeld)
            case Key::kStopQueue:   // in Poll (also while RaceMenu is open)
            case Key::kOutfit:      // in Poll (RaceMenu open only)
            case Key::kHelmet:      // in Poll (RaceMenu open only)
                break;
            case Key::kFreeze:
                if (auto npc = FreezeNpc()) {
                    const bool frozen = RealMenu::ToggleFreeze(npc);
                    RE::DebugNotification(std::format("ShowRaceMenu NPC: {} {}", npc->GetDisplayFullName(), frozen ? "frozen" : "unfrozen").c_str());
                } else {
                    logger::info("Hotkey: Freeze NPC Toggle - no NPC under the crosshair or in front");
                    RE::DebugNotification("ShowRaceMenu NPC: no NPC to freeze in front of you");
                }
                break;
            case Key::kOpenInventory:  // the NPC under the crosshair (Poll closes an inventory it opened)
                if (auto npc = HotkeyNpc()) {
                    logger::info("Hotkey: Open NPC Inventory");
                    Inventory::Open(npc);
                }
                break;
            }
        }

        void RunFired(const std::vector<Key>& a_fired);  // below

        // One poll: binding capture while a key button waits for a key, else the hotkeys.
        void Poll()
        {
            if (!GameHasFocus()) {
                g_prev.fill(false);
                return;
            }
            std::array<bool, 256> now{};
            const bool            capturing = g_capturing.load();
            WatchTyping();
            if (capturing) {
                for (int vk = 1; vk < 256; ++vk) {
                    now[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
                }
                if (!g_capturePrimed.exchange(true)) {
                    g_prev = now;  // keys held when the button was clicked don't count
                    return;
                }
                for (int vk = 1; vk < 256; ++vk) {
                    if (!now[vk] || g_prev[vk]) {
                        continue;
                    }
                    if (vk == VK_ESCAPE) {
                        g_capturing = false;
                        break;
                    }
                    // The Equip / Unequip Key may be Ctrl / Shift / Alt alone (the generic keys come before L / R ones)
                    const bool modAlone = g_captureFor.load() == Key::kEquipKey && (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU);
                    if (modAlone) {
                        Set(g_captureFor.load(), { static_cast<std::uint32_t>(vk), 0u });
                        g_capturing = false;
                        break;
                    }
                    const Binding pressed{ static_cast<std::uint32_t>(vk), HeldMods(now) };
                    if (Bindable(vk) && !ClashesWithRaceMenu(g_captureFor.load(), pressed)) {  // else it waits for another key
                        Set(g_captureFor.load(), pressed);
                        g_capturing = false;
                        break;
                    }
                }
                g_prev = now;
                if (!g_capturing.load()) {
                    g_prev.fill(true);  // capture over: the key just bound must be released before it can fire
                }
                return;
            }
            bool any = false;
            for (const auto& e : kEntries) {
                any = any || Usable(Get(e.key));
            }
            if (!any) {
                g_prev.fill(false);
                return;
            }
            for (int vk : { VK_CONTROL, VK_SHIFT, VK_MENU }) {
                now[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
            }
            for (const auto& e : kEntries) {
                if (const auto b = Get(e.key); Usable(b)) {
                    now[b.vk] = (GetAsyncKeyState(static_cast<int>(b.vk)) & 0x8000) != 0;
                }
            }
            if (const auto b = Get(Key::kSafeMode); Usable(b) && now[b.vk] && HeldMods(now) == b.mods) {
                g_safeHeldAt = util::NowMs();
            }
            std::vector<Key> fired;
            for (const auto& e : kEntries) {
                const auto b = Get(e.key);
                if (e.key != Key::kEquipKey && e.key != Key::kSafeMode && Usable(b) && now[b.vk] && !g_prev[b.vk] && HeldMods(now) == b.mods) {  // held key only
                    fired.push_back(e.key);
                }
            }
            g_prev = now;
            if (fired.empty()) {
                return;
            }
            if (!Probe::RaceMenuOpen()) {
                SKSE::GetTaskInterface()->AddTask([fired = std::move(fired)]() { RunFired(fired); });
                return;
            }
            SKSE::GetTaskInterface()->AddUITask([fired = std::move(fired)]() {
                const auto typed = g_typedAt.load();
                if (TypingInRaceMenu() || (typed != 0 && util::NowMs() - typed < 400)) {
                    logger::info("Hotkey: key ignored - a text box is open in RaceMenu");
                    return;
                }
                SKSE::GetTaskInterface()->AddTask([fired]() { RunFired(fired); });
            });
        }

        // Main thread: the hotkeys whose key was just pressed (the menu / pause check is made here, the poll thread does not read the UI).
        void RunFired(const std::vector<Key>& a_fired)
        {
            auto ui = RE::UI::GetSingleton();
            if (RealMenu::MenuHeld()) {  // a look is still going on; Leave still works, and undo presses during an undo wait in line
                const auto waits = [](Key a_key) {
                    return a_key == Key::kRestore || a_key == Key::kResetNpc || a_key == Key::kResetPlayer || a_key == Key::kOutfit || a_key == Key::kHelmet ||
                           (a_key == Key::kLeaveUndo && RealMenu::PlayerResetting()) ||
                           ((a_key == Key::kUndo || a_key == Key::kRedo) && !RaceSwitch::UndoRunning());
                };
                auto fired = a_fired;
                if (std::erase_if(fired, waits) > 0) {
                    logger::info("Hotkey: RaceMenu key ignored - a look is still going on");
                    RealMenu::TellWaiting();
                    if (!fired.empty()) {
                        RunFired(fired);
                    }
                    return;
                }
            }
            // The resets for the actor RaceMenu is open on
            if (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME) && !ui->IsMenuOpen(RE::Console::MENU_NAME) &&
                !ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME)) {
                const auto pressed = [&a_fired](Key a_key) { return std::ranges::find(a_fired, a_key) != a_fired.end(); };
                if (pressed(Key::kRestore) || pressed(Key::kResetNpc) || pressed(Key::kResetPlayer)) {
                    const bool player = pressed(Key::kResetPlayer);
                    logger::info("Hotkey: {} in RaceMenu", player ? "Reset Player" : "Reset NPC");
                    RealMenu::ResetInMenu(player);
                }
            }
            if (std::ranges::find(a_fired, Key::kLeaveUndo) != a_fired.end() && ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                logger::info("Hotkey: RaceMenu Leave");
                SKSE::GetTaskInterface()->AddUITask([]() {
                    RealMenu::HornsAsAtOpen();
                    RaceSwitch::LeaveAndUndo();
                });
            }
            if (std::ranges::find(a_fired, Key::kUndo) != a_fired.end() && ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                logger::info("Hotkey: RaceMenu Undo");
                SKSE::GetTaskInterface()->AddUITask([]() { RaceSwitch::Undo(); });
            }
            if (std::ranges::find(a_fired, Key::kRedo) != a_fired.end() && ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                logger::info("Hotkey: RaceMenu Redo");
                SKSE::GetTaskInterface()->AddUITask([]() { RaceSwitch::Redo(); });
            }
            // Outfit Toggle - RaceMenu open only (yours or on an NPC), not over the console
            if (std::ranges::find(a_fired, Key::kOutfit) != a_fired.end() && ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME) &&
                !ui->IsMenuOpen(RE::Console::MENU_NAME)) {
                logger::info("Hotkey: RaceMenu Outfit Toggle");
                RealMenu::ToggleOutfit();
            }
            // Helmet Toggle - RaceMenu open only, not over the console
            if (std::ranges::find(a_fired, Key::kHelmet) != a_fired.end() && ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME) &&
                !ui->IsMenuOpen(RE::Console::MENU_NAME)) {
                logger::info("Hotkey: RaceMenu Helmet Toggle");
                RealMenu::ToggleHelmet();
            }
            // Open Window closes our window any time, opens it only when hotkeys may fire
            // It opens in
            // RaceMenu too (the game is paused there, so Allowed() is false) - not over the console / a blocking window
            if (std::ranges::find(a_fired, Key::kOpenWindow) != a_fired.end()) {
                const bool inRaceMenu = ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME) && !ui->IsMenuOpen(RE::Console::MENU_NAME) &&
                                        !SKSEMenuFramework::IsAnyBlockingWindowOpened();
                const bool mayOpen = Allowed() || inRaceMenu;
                SKSE::GetTaskInterface()->AddUITask([mayOpen]() { Menu::ToggleWindow(mayOpen); });
            }
            // Stop RaceMenu Queue - any time but over the console (the queue runs between RaceMenu sessions)
            if (std::ranges::find(a_fired, Key::kStopQueue) != a_fired.end() && !(ui && ui->IsMenuOpen(RE::Console::MENU_NAME))) {
                logger::info("Hotkey: Stop RaceMenu Queue");
                SKSE::GetTaskInterface()->AddTask([]() {
                    const auto waiting = Edit::QueueNames().size();
                    Edit::StopQueue();
                    RE::DebugNotification(waiting ? "ShowRaceMenu NPC: RaceMenu queue stopped" : "ShowRaceMenu NPC: no RaceMenu queue to stop");
                });
            }
            // Open Inventory again while the inventory it opened is up (the game is paused then) closes it
            if (std::ranges::find(a_fired, Key::kOpenInventory) != a_fired.end() && Inventory::CloseOpened()) {
                logger::info("Hotkey: Open NPC Inventory - closed the inventory it opened");
                return;
            }
            if (!Allowed()) {
                return;
            }
            for (const auto key : a_fired) {
                Run(key);
            }
        }
    }

    // Loads the settings file and starts the key reader thread (once).
    void Start()
    {
        static std::atomic<bool> started{ false };
        if (started.exchange(true)) {
            return;
        }
        for (const auto& e : kEntries) {
            g_keys[static_cast<std::size_t>(e.key)] = Pack(Default(e.key));  // the file may change it
        }
        Load();
        std::thread([]() {
            for (;;) {
                std::this_thread::sleep_for(10ms);
                try {
                    Poll();
                } catch (...) {
                }
            }
        }).detach();
        logger::info("Hotkey: Inventory Equip Toggle: {}, Reset Player: {}, Safe Mode: {}", Name(Get(Key::kEquipKey)), Name(Get(Key::kResetPlayer)),
            Name(Get(Key::kSafeMode)));
        logger::info("Hotkey reader started (Open Window: {}, Open NPC Inventory: {}, ShowRaceMenu Player: {}, ShowRaceMenu NPC: {}, Reset NPC: {}, Reset NPC old key: {}, RaceMenu Leave: {}, RaceMenu Undo: {}, RaceMenu Redo: {}, Stop RaceMenu Queue: {}, Freeze NPC Toggle: {}, RaceMenu Outfit Toggle: {}, RaceMenu Helmet Toggle: {}; confirm presets and sculpts: {}; full inventory: player {}, NPC {})",
            Name(Get(Key::kOpenWindow)), Name(Get(Key::kOpenInventory)), Name(Get(Key::kPlayerMenu)), Name(Get(Key::kNpcMenu)), Name(Get(Key::kRestore)), Name(Get(Key::kResetNpc)),
            Name(Get(Key::kLeaveUndo)), Name(Get(Key::kUndo)), Name(Get(Key::kRedo)), Name(Get(Key::kStopQueue)), Name(Get(Key::kFreeze)), Name(Get(Key::kOutfit)), Name(Get(Key::kHelmet)), GetOption(Option::kConfirmPresets) ? "on" : "off",
            GetOption(Option::kFullInvPlayer) ? "on" : "off", GetOption(Option::kFullInvNpc) ? "on" : "off");
    }

    // The key bound to a hotkey.
    Binding Get(Key a_key)
    {
        return Unpack(g_keys[static_cast<std::size_t>(a_key)].load());
    }

    // Binds a key (taken away from any other hotkey) and saves the settings file.
    void Set(Key a_key, Binding a_binding)
    {
        for (const auto& e : kEntries) {
            const auto other = Get(e.key);
            if (e.key != a_key && a_binding.IsSet() && other.vk == a_binding.vk && other.mods == a_binding.mods) {
                g_keys[static_cast<std::size_t>(e.key)] = 0;  // one key per hotkey
                logger::info("Hotkey: {} removed from {}", Name(a_binding), e.name);
            }
        }
        g_keys[static_cast<std::size_t>(a_key)] = Pack(a_binding);
        for (const auto& e : kEntries) {
            if (e.key == a_key) {
                logger::info("Hotkey: {} = {}", e.name, Name(a_binding));
            }
        }
        Save();
    }

    // The next key pressed is bound to a_key.
    void BeginCapture(Key a_key)
    {
        g_captureFor = a_key;
        g_capturePrimed = false;
        g_capturing = true;
    }

    // Stops waiting for a key.
    void CancelCapture() { g_capturing = false; }

    // Waiting for a key for a_key.
    bool Capturing(Key a_key) { return g_capturing.load() && g_captureFor.load() == a_key; }

    // The key's name from Windows (its scan code's key name), with Ctrl / Shift / Alt in front.
    std::string Name(const Binding& a_binding)
    {
        if (!a_binding.IsSet()) {
            return "(none)";
        }
        std::string out;
        if (a_binding.mods & kModCtrl) {
            out += "Ctrl + ";
        }
        if (a_binding.mods & kModShift) {
            out += "Shift + ";
        }
        if (a_binding.mods & kModAlt) {
            out += "Alt + ";
        }
        LONG scan = static_cast<LONG>(MapVirtualKeyA(a_binding.vk, MAPVK_VK_TO_VSC));
        switch (a_binding.vk) {  // keys whose scan code needs the "extended" bit for the right name
        case VK_INSERT:
        case VK_DELETE:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN:
        case VK_DIVIDE:
        case VK_APPS:
            scan |= 0x100;
            break;
        default:
            break;
        }
        char name[64]{};
        if (scan && GetKeyNameTextA(scan << 16, name, sizeof(name)) > 0) {
            out += name;
        } else {
            out += std::format("Key 0x{:02X}", a_binding.vk);
        }
        return out;
    }

    // a key button waits for a key (our window's Esc must not close it then).
    bool CapturingAny()
    {
        return g_capturing.load();
    }

    // An on / off option (Logging page checkbox).
    bool GetOption(Option a_option)
    {
        return g_options[static_cast<std::size_t>(a_option)].load();
    }

    // Sets an option and saves the settings file.
    void SetOption(Option a_option, bool a_on)
    {
        g_options[static_cast<std::size_t>(a_option)] = a_on;
        Save();
        logger::info("Hotkey: option {} {}", kOptionIds[static_cast<std::size_t>(a_option)], a_on ? "on" : "off");
    }

    Binding Default(Key a_key)
    {
        switch (a_key) {
        case Key::kEquipKey:
            return { VK_CONTROL, 0u };
        case Key::kSafeMode:
            return { static_cast<std::uint32_t>('F'), kModAlt };
        default:
            return {};
        }
    }

    bool SafeModeHeld()
    {
        const auto at = g_safeHeldAt.load();
        return at != 0 && util::NowMs() - at < 1500;
    }

    std::string GetText(const std::string& a_id)
    {
        std::lock_guard lock(g_textLock);
        const auto      it = g_texts.find(a_id);
        return it != g_texts.end() ? it->second : std::string();
    }

    void SetText(const std::string& a_id, const std::string& a_text)
    {
        {
            std::lock_guard lock(g_textLock);
            g_texts[a_id] = a_text;
        }
        Save();
    }
}
