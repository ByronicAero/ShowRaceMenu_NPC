// LookHold - RaceMenu waits while a look goes on. A race / sex change or a preset takes several steps over one to a few seconds; a
// slider moved in between was lost again, and Done in between saved the half-way look and the rest never came. While it is held:
//   - clicks above the bottom bar and the arrow keys do not reach RaceMenu's panel (the camera is the game's own and still works)
//   - the panel's "Change..." calls to the game are dropped (what the bottom bar and other keys can still do)
//   - Done is kept and sent again once the look is on
//   - a race picked in the list is kept too and changed to then; of several the last one
// The menu Reset Player opens is held the whole time. This plugin's own calls (OwnMenuCall) go through. The hold ends by itself:
// when the last step is through, after kLongest at the latest.

#include "Internal.h"

namespace RealMenu
{
    namespace
    {
        constexpr std::int64_t kLongest = 12000;  // ms from the start of a hold

        std::atomic<std::int64_t> g_heldFrom{ 0 };         // util::NowMs of the hold's start
        std::atomic<std::int64_t> g_heldUntil{ 0 };        // ... and of its end, as known now
        std::atomic<bool>         g_presetOnItsWay{ false };  // the race / sex for a preset is being changed, the preset comes after it
        std::atomic<bool>         g_doneWaits{ false };    // Done was pressed meanwhile
        std::atomic<std::int64_t> g_lastFrame{ 0 };        // MenuHoldFrame ran
        std::atomic<std::int64_t> g_toldAt{ 0 };
        std::atomic<int>          g_ownCalls{ 0 };
        std::atomic<int>          g_nextRace{ -1 };        // the race picked meanwhile: its place in the menu's race list, -1 = none
        std::atomic<bool>         g_nextMarked{ false };   // the panel has its arrow on it already (picked with a key)
        std::atomic<bool>         g_raceOnItsWay{ false }; // it is being sent

        // UI thread: the panel, its list and the entries in it. False: not RaceMenu's own panel.
        bool PanelList(RE::GFxValue& a_panel, RE::GFxValue& a_list, RE::GFxValue& a_entries)
        {
            const auto ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            const auto movie = menu ? menu->uiMovie : nullptr;
            return movie && movie->GetVariable(&a_panel, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") && a_panel.IsObject() &&
                   a_panel.GetMember("itemList", &a_list) && a_list.IsObject() && a_list.Invoke("__get__entryList", &a_entries) && a_entries.IsArray();
        }

        // The place in the race list of the race a_entry is for; -1: it is no race.
        int RaceOf(RE::GFxValue& a_entry)
        {
            RE::GFxValue id;
            return a_entry.IsObject() && a_entry.GetMember("raceID", &id) && id.IsNumber() ? static_cast<int>(id.GetNumber()) : -1;
        }

        // Where the race a_race is in the panel's list; -1: not there.
        int EntryOf(RE::GFxValue& a_entries, int a_race, RE::GFxValue& a_entry)
        {
            for (std::uint32_t i = 0; i < a_entries.GetArraySize(); ++i) {
                if (a_entries.GetElement(i, &a_entry) && RaceOf(a_entry) == a_race) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        // UI thread: a_race is changed to once the look is on.
        void KeepRace(int a_race, bool a_marked)
        {
            if (a_race < 0 || g_doneWaits.load()) {
                return;
            }
            g_nextMarked = a_marked || g_nextMarked.load();
            if (g_nextRace.exchange(a_race) == a_race) {
                return;
            }
            RE::GFxValue panel, list, entries, entry, text;
            const bool   found = PanelList(panel, list, entries) && EntryOf(entries, a_race, entry) >= 0 && entry.GetMember("text", &text) && text.IsString();
            const std::string name = found ? text.GetString() : "The race";
            logger::info("RealMenu: race '{}' picked while a look goes on - it comes next", name);
            g_toldAt = util::NowMs();
            SKSE::GetTaskInterface()->AddUITask([line = name + " is next, please wait..."]() { PresetStatus(line.c_str()); });
        }

        // UI thread: the race under the mouse in the panel's list, -1: none.
        int RaceUnderMouse()
        {
            RE::GFxValue panel, list, entries, entry, clip, x, y, hit;
            if (!PanelList(panel, list, entries) || !list.Invoke("__get__selectedEntry", &entry)) {
                return -1;
            }
            const int race = RaceOf(entry);
            const auto movie = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME)->uiMovie;
            if (race < 0 || !list.Invoke("__get__selectedClip", &clip) || !clip.IsObject() || !movie->GetVariable(&x, "_root._xmouse") ||
                !movie->GetVariable(&y, "_root._ymouse")) {
                return -1;
            }
            const RE::GFxValue at[2]{ x, y };  // the row stays selected when the mouse has left the list
            return clip.Invoke("hitTest", &hit, at, 2) && hit.IsBool() && hit.GetBool() ? race : -1;
        }

        // UI thread: the race kept, as if it was clicked now (so Undo has it too).
        void SendRace(int a_race, bool a_marked)
        {
            RE::GFxValue panel, list, entries, entry, state, active;
            if (!PanelList(panel, list, entries) || !list.GetMember("listState", &state) || !state.IsObject()) {
                return;
            }
            const int place = EntryOf(entries, a_race, entry);
            if (place < 0 || (!a_marked && state.GetMember("activeEntry", &active) && RaceOf(active) == a_race)) {
                return;  // the race it has already
            }
            if (a_marked) {
                state.SetMember("activeEntry", RE::GFxValue(nullptr));  // the panel does nothing for the entry with the arrow
            }
            const auto   movie = RE::UI::GetSingleton()->GetMenu(RE::RaceSexMenu::MENU_NAME)->uiMovie;
            RE::GFxValue event;
            movie->CreateObject(&event);
            event.SetMember("index", RE::GFxValue(static_cast<double>(place)));
            logger::info("RealMenu: the race picked while a look went on (list index {}) - changed to now", a_race);
            panel.Invoke("onItemPress", nullptr, &event, 1);
        }

        // A click or key that must not get to the panel now.
        bool Stops(const RE::GFxEvent& a_event)
        {
            using Type = RE::GFxEvent::EventType;
            if (a_event.type == Type::kMouseDown) {
                if (PlayerResetting()) {
                    return true;  // that menu opens and closes by itself
                }
                const auto cursor = RE::MenuCursor::GetSingleton();
                return !cursor || cursor->screenWidthY <= 0.0f || cursor->cursorPosY < cursor->screenWidthY * 0.88f;  // below: Done, Search, Zoom
            }
            if (a_event.type == Type::kKeyDown) {
                const auto key = static_cast<int>(static_cast<const RE::GFxKeyEvent&>(a_event).keyCode);
                return key >= VK_LEFT && key <= VK_DOWN;
            }
            return false;
        }

        // The menu's ProcessMessage (its vtable, slot 4): mouse and keys on their way to the panel.
        struct MenuMessage
        {
            static RE::UI_MESSAGE_RESULTS Thunk(RE::IMenu* a_menu, RE::UIMessage& a_message)
            {
                if (a_message.type == RE::UI_MESSAGE_TYPE::kScaleformEvent && a_message.data && MenuHeld()) {
                    const auto event = static_cast<RE::BSUIScaleformData*>(a_message.data)->scaleformEvent;
                    if (event && Stops(*event)) {
                        const bool left = event->type == RE::GFxEvent::EventType::kMouseDown && static_cast<const RE::GFxMouseEvent*>(event)->button == 0;
                        if (const int race = left && !PlayerResetting() ? RaceUnderMouse() : -1; race >= 0) {
                            KeepRace(race, false);
                        } else {
                            TellWaiting();
                        }
                        return RE::UI_MESSAGE_RESULTS::kHandled;
                    }
                }
                return Original(a_menu, a_message);
            }
            static inline RE::UI_MESSAGE_RESULTS (*Original)(RE::IMenu*, RE::UIMessage&) = nullptr;
        };

        // UI thread: Done, as the panel sends it.
        void SendDone()
        {
            const auto   ui = RE::UI::GetSingleton();
            const auto   menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            const auto   movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue delegate;
            if (!movie || !movie->GetVariable(&delegate, "_global.gfx.io.GameDelegate") || !delegate.IsObject()) {
                return;
            }
            RE::GFxValue args[2];
            args[0] = "ConfirmDone";
            movie->CreateArray(&args[1]);
            const OwnMenuCall own;
            delegate.Invoke("call", nullptr, args, 2);
            logger::info("RealMenu: Done was pressed while a look went on - sent now that it is on");
        }
    }

    OwnMenuCall::OwnMenuCall() { ++g_ownCalls; }

    OwnMenuCall::~OwnMenuCall() { --g_ownCalls; }

    bool PanelReloading()
    {
        const auto   ui = RE::UI::GetSingleton();
        const auto   menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        RE::GFxValue timer;
        return menu && menu->uiMovie &&
               menu->uiMovie->GetVariable(&timer, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance._reloadInterval") && timer.IsNumber() && timer.GetNumber() > 0.0;
    }

    void TellWaiting()
    {
        const auto now = util::NowMs();
        if (now - g_toldAt.load() < 1500) {  // not for every click
            return;
        }
        g_toldAt = now;
        SKSE::GetTaskInterface()->AddUITask([]() { PresetStatus("Please wait, the look is still being put on..."); });
    }

    void HoldMenu(int a_ms, std::string_view a_why)
    {
        if (!Probe::RaceMenuOpen()) {
            return;
        }
        const auto now = util::NowMs();
        if (!MenuHeld()) {
            g_heldFrom = now;
            logger::info("RealMenu: RaceMenu waits while a look goes on ({})", a_why);
        }
        g_heldUntil = std::max(g_heldUntil.load(), now + a_ms);
    }

    void HoldMenuForPreset(bool a_onItsWay)
    {
        if (a_onItsWay) {
            HoldMenu(1000, "race / sex of a preset, then the preset");
        }
        g_presetOnItsWay = a_onItsWay;
    }

    bool MenuHeld()
    {
        if (PlayerResetting()) {
            return true;  // Reset Player has time limits of its own
        }
        const auto now = util::NowMs();
        const auto from = g_heldFrom.load();
        return from != 0 && now - from < kLongest && (now < g_heldUntil.load() || g_presetOnItsWay.load() || RaceSwitch::LookOnItsWay());
    }

    bool HoldsBack(std::string_view a_method, const RE::GFxValue* a_args, std::uint32_t a_argCount)
    {
        if (g_ownCalls.load() > 0 || !MenuHeld()) {
            return false;
        }
        const bool done = a_method == "ConfirmDone";
        if (done) {
            if (util::NowMs() - g_lastFrame.load() > 1000) {
                return false;  // nothing would send it again
            }
            g_doneWaits = true;
        } else if (!a_method.starts_with("Change") || a_method == "ChangeName") {
            return false;
        }
        // (request number, place in the race list, -1)
        if (a_method == "ChangeRace" && !PlayerResetting() && a_args && a_argCount > 1 && a_args[1].IsNumber() &&
            util::NowMs() - g_lastFrame.load() <= 1000) {
            KeepRace(static_cast<int>(a_args[1].GetNumber()), true);
            return true;
        }
        logger::info("RealMenu: {} {}", a_method, done ? "waits for the look" : "ignored - a look is still going on");
        TellWaiting();
        return true;
    }

    void MenuHoldFrame()
    {
        g_lastFrame = util::NowMs();
        if (MenuHeld() || g_raceOnItsWay.load() || (g_heldFrom.load() == 0 && !g_doneWaits.load() && g_nextRace.load() < 0)) {
            return;
        }
        if (g_heldFrom.load() != 0 && util::NowMs() - g_heldFrom.load() >= kLongest) {
            logger::warn("RealMenu: a look took over {} s - RaceMenu no longer waits for it", kLongest / 1000);
        }
        g_heldFrom = 0;
        g_presetOnItsWay = false;
        if (const int race = g_nextRace.exchange(-1); race >= 0) {  // before Done: that waits for this look too
            g_raceOnItsWay = true;
            SKSE::GetTaskInterface()->AddUITask([race, marked = g_nextMarked.exchange(false)]() {
                SendRace(race, marked);
                g_raceOnItsWay = false;
            });
            return;
        }
        if (g_doneWaits.exchange(false)) {
            SKSE::GetTaskInterface()->AddUITask([]() { SendDone(); });
        }
    }

    void MenuHoldOpened(RE::IMenu* a_menu)
    {
        g_heldFrom = 0;
        g_heldUntil = 0;
        g_presetOnItsWay = false;
        g_doneWaits = false;
        g_nextRace = -1;
        g_nextMarked = false;
        g_raceOnItsWay = false;
        if (a_menu && !MenuMessage::Original) {
            const auto slot = *reinterpret_cast<std::uintptr_t*>(a_menu) + 4 * sizeof(std::uintptr_t);
            MenuMessage::Original = *reinterpret_cast<decltype(MenuMessage::Original)*>(slot);
            REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(&MenuMessage::Thunk));
            logger::info("RealMenu: RaceMenu's clicks can be held while a look goes on");
        }
    }
}
