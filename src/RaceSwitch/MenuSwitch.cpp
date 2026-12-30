// MenuSwitch - a race or sex picked by this mod through RaceMenu's own list, one step after the other, and Leave and undo: back to
// how the actor was when the menu opened, then the menu closes.

#include "Internal.h"

namespace RaceSwitch
{
    bool ChangedThisMenu()
    {
        std::lock_guard lock(g_lock);
        return !g_saved.empty();
    }

    // Calls a game callback of RaceMenu's panel the way its swf does (gfx.io.GameDelegate.call(name, params)),
    // e.g. ChangeRace / ChangeSex / ChangeName. UI thread. False if the menu / delegate is not there.
    bool CallMenu(const char* a_name, std::initializer_list<RE::GFxValue> a_params)
    {
        auto ui = RE::UI::GetSingleton();
        auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        auto movie = menu ? menu->uiMovie.get() : nullptr;
        RE::GFxValue delegate;
        if (!movie || !movie->GetVariable(&delegate, "_global.gfx.io.GameDelegate") || !delegate.IsObject()) {
            logger::warn("RaceSwitch: Leave and undo - RaceMenu's GameDelegate not found ({} not sent)", a_name);
            return false;
        }
        RE::GFxValue args[2];
        args[0] = a_name;
        movie->CreateArray(&args[1]);
        for (const auto& p : a_params) {
            args[1].PushBack(p);
        }
        const RealMenu::OwnMenuCall own;
        return delegate.Invoke("call", nullptr, args, 2);
    }

    namespace
    {
        // The menu's race list index of a_race for its current sex (menu +0x198 sex, +0x140 BSTArray of
        // RaceComponent {TESRace*, ...} 0x28 per sex - re-notes "RaceSexMenu"); -1 if not in it.
        int MenuRaceIndex(RE::FormID a_race)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            if (!menu) {
                return -1;
            }
            const auto base = reinterpret_cast<std::uintptr_t>(menu.get());
            const auto sex = *reinterpret_cast<std::uint32_t*>(base + 0x198);
            if (sex > 1) {
                return -1;
            }
            const auto list = base + 0x140 + sex * 0x18;
            const auto data = *reinterpret_cast<std::uintptr_t*>(list);
            const auto size = *reinterpret_cast<std::uint32_t*>(list + 0x10);
            for (std::uint32_t i = 0; data && i < size && i < 512; ++i) {
                auto race = *reinterpret_cast<RE::TESRace**>(data + i * 0x28);
                if (race && race->GetFormID() == a_race) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        // UI thread: the race list's arrow on the race with this list index. The panel moves it itself on a click, before it
        // asks the game for the change; the game only sends the race's name for the bottom bar.
        void MarkRaceInList(int a_index)
        {
            auto         ui = RE::UI::GetSingleton();
            auto         menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto         movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue panels, list, state, entries;
            if (!movie || !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("itemList", &list) || !list.IsObject() || !list.GetMember("listState", &state) || !state.IsObject() ||
                !list.Invoke("__get__entryList", &entries) || !entries.IsArray()) {
                return;
            }
            const auto size = entries.GetArraySize();
            for (std::uint32_t i = 0; i < size; ++i) {
                RE::GFxValue entry, id;
                if (entries.GetElement(i, &entry) && entry.IsObject() && entry.GetMember("raceID", &id) && id.IsNumber() &&
                    static_cast<int>(id.GetNumber()) == a_index) {
                    state.SetMember("activeEntry", entry);
                    list.Invoke("requestUpdate");
                    return;
                }
            }
        }
    }

    // 0.4.277 (user 2026-12-03, Hilde, video 15-36-50: Leave / Undo / Redo did nothing - log 'ElderRace not in the menu's
    // race list'): the menu lists only playable races, an NPC's own race may not be there. The game's ChangeRace
    // (952130) reads the race from list[sex][index] (+0, at 9521BD / 9521E5) while it runs, so for a race not in the
    // list entry 0's race is that race for the one call, then put back. UI thread. False = no menu / list.
    bool ChangeRaceThroughMenu(RE::FormID a_race, std::string_view a_why)
    {
        if (MenuRaceIndex(a_race) < 0) {
            RaceList::Add(RE::TESForm::LookupByID<RE::TESRace>(a_race));  // a preset's: its NPC mod's own race
        }
        if (const int index = MenuRaceIndex(a_race); index >= 0) {
            logger::info("RaceSwitch: {} - race back to {:08X} (list index {})", a_why, a_race, index);
            MarkRaceInList(index);
            return CallMenu("ChangeRace", { RE::GFxValue(static_cast<double>(index)), RE::GFxValue(-1.0) });
        }
        auto ui = RE::UI::GetSingleton();
        auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        auto race = RE::TESForm::LookupByID<RE::TESRace>(a_race);
        if (!menu || !race) {
            return false;
        }
        const auto base = reinterpret_cast<std::uintptr_t>(menu.get());
        const auto sex = *reinterpret_cast<std::uint32_t*>(base + 0x198);
        if (sex > 1) {
            return false;
        }
        const auto list = base + 0x140 + sex * 0x18;
        const auto data = *reinterpret_cast<std::uintptr_t*>(list);
        const auto size = *reinterpret_cast<std::uint32_t*>(list + 0x10);
        if (!data || size == 0) {
            return false;
        }
        auto       slot = reinterpret_cast<RE::TESRace**>(data);  // entry 0's race
        auto const kept = *slot;
        *slot = race;
        const bool called = CallMenu("ChangeRace", { RE::GFxValue(0.0), RE::GFxValue(-1.0) });
        *slot = kept;
        logger::info("RaceSwitch: {} - race back to {} [{:08X}] (not in the menu's race list: through list entry 0 for one call){}",
            a_why, race->GetFormEditorID(), a_race, called ? "" : " - call FAILED");
        return called;
    }

    namespace
    {
        // a_ms later, a_step on the UI thread if RaceMenu is still open and nothing else changed the step.
        void UndoStepLater(int a_ms, int a_undo, std::function<void()> a_step);
        std::atomic<int> g_undoRun{ 0 };  // one Leave and undo at a time (a new press starts over)

        // UI thread: RaceMenu closed like Done, with the actor's own name and no name box. a_what: log text.
        bool CloseByName(std::string_view a_what)
        {
            const RealMenu::NameToClose close(Target().get());
            const std::string&          name = close.name;
            if (name.empty()) {
                logger::warn("RaceSwitch: {} - no name to close the menu with", a_what);
                return false;
            }
            RealMenu::LeaveEnhancerPanel();
            if (!CallMenu("ChangeName", { RE::GFxValue(name.c_str()) })) {
                return false;
            }
            logger::info("RaceSwitch: {} - menu closed (name '{}' kept)", a_what, name);
            return true;
        }

        // Leave and undo, one step: sex back -> race back -> the start look -> close (the game's ChangeName with the
        // actor's own name = the end of Done without the name box). Each step waits for the one before.
        void UndoStep(int a_undo)
        {
            constexpr const char* what = "Leave and undo";
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            std::optional<Key> open;
            {
                std::lock_guard lock(g_lock);
                open = g_openKey;
            }
            if (!actor || !now || !open || now->ref != open->ref) {
                logger::warn("RaceSwitch: {} stopped - the menu's actor changed", what);
                return;
            }
            if (now->female != open->female || now->race != open->race) {
                const bool sex = now->female != open->female;
                const bool last = !sex || now->race == open->race;  // this change lands on the start's race + sex
                if (last) {
                    std::lock_guard lock(g_lock);
                    g_resetTo = *open;  // AfterChange puts the start look on right at the change
                }
                bool called = true;
                if (sex) {
                    logger::info("RaceSwitch: {} - sex back to {}", what, open->female ? "female" : "male");
                    CallMenu("ChangeSex", { RE::GFxValue(open->female ? 1.0 : 0.0) });
                } else {
                    called = ChangeRaceThroughMenu(open->race, what);  // also a race not in the list
                }
                bool onItsWay = false;
                {
                    std::lock_guard lock(g_lock);
                    onItsWay = last && !g_resetTo;  // taken by AfterChange
                    g_resetTo.reset();
                }
                if (!called) {
                    logger::warn("RaceSwitch: {} stopped - {}: the menu's race change could not be called", what, KeyText(*open));
                    RE::DebugNotification("ShowRaceMenu NPC: couldn't switch back to the first race");
                    return;
                }
                if (!onItsWay) {
                    // the race change after a sex change (the player: before the sex change's own look load starts), or a try that did nothing
                    UndoStepLater(!last && actor->IsPlayerRef() ? 200 : 1500, a_undo, [a_undo]() { UndoStep(a_undo); });
                } else {
                    UndoStepLater(2300, a_undo, [a_undo]() {  // its look load (0.3 s) and what follows it
                        g_undoing = true;
                        if (!CloseByName("Leave and undo")) {
                            g_undoing = false;
                        }
                    });
                }
                return;
            }
            // same race + sex as at the start: its start look, then close
            ResetRaceLook();
            UndoStepLater(2000, a_undo, [a_undo]() {
                g_undoing = true;
                if (!CloseByName("Leave and undo")) {
                    g_undoing = false;
                }
            });
        }

        void UndoStepLater(int a_ms, int a_undo, std::function<void()> a_step)
        {
            std::thread([a_ms, a_undo, a_step = std::move(a_step)]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddUITask([a_undo, a_step]() {
                    auto ui = RE::UI::GetSingleton();
                    if (a_undo != g_undoRun.load() || !ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                        return;
                    }
                    a_step();
                });
            }).detach();
        }
    }

    bool LookOnItsWay()
    {
        std::lock_guard lock(g_lock);
        return g_pending.has_value();
    }

    bool TakeLeftByUndo()
    {
        return g_leftByUndo.exchange(false);
    }

    namespace
    {
        // One step of SwitchThen: what is still different is changed, then the next step looks again.
        // a_ref: the actor it started on - the menu opened on another one meanwhile stops it.
        void SwitchStep(int a_run, RE::FormID a_ref, RE::FormID a_race, bool a_female, int a_tries, Pace a_pace, std::function<void(bool)> a_done, int a_waits = 0)
        {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            if (!now || now->ref != a_ref) {
                logger::info("RaceSwitch: switch for a preset stopped - the menu's actor changed");
                return;
            }
            const bool sex = now->female != a_female;
            const bool race = now->race != a_race;
            if (!sex && !race) {
                // The panel sends a loaded look's colours 0.5 s after it, and drops those of a look loaded before that is through: the
                // look of the race change has to be on and through first, or the preset's hair colour never comes
                if ((LookOnItsWay() || RealMenu::PanelReloading()) && a_waits < 50) {  // 5 s
                    UndoStepLater(100, a_run, [a_run, a_ref, a_race, a_female, a_tries, a_pace, a_waits, a_done = std::move(a_done)]() {
                        SwitchStep(a_run, a_ref, a_race, a_female, a_tries, a_pace, a_done, a_waits + 1);
                    });
                    return;
                }
                if (a_waits > 0) {
                    logger::info("RaceSwitch: switch for a preset - waited {} more ms for the look of the race change{}", a_waits * 100,
                        a_waits >= 50 ? ", it is still not through" : "");
                }
                a_done(true);
                return;
            }
            if (a_tries <= 0) {
                logger::warn("RaceSwitch: switch for a preset stopped - still {}", KeyText(*now));
                a_done(false);
                return;
            }
            if (sex) {
                logger::info("RaceSwitch: switch for a preset - sex to {}", a_female ? "female" : "male");
                CallMenu("ChangeSex", { RE::GFxValue(a_female ? 1.0 : 0.0) });
            } else if (!ChangeRaceThroughMenu(a_race, "switch for a preset")) {
                a_done(false);
                return;
            }
            // the last change settles (its clean look 0.3 s, reload 0.8 s, scales 1.3 s; kFull: + its start look 2 s) before the preset
            // goes on. kFast: the race change comes before the sex change's clean look, which then never starts
            const int wait = sex && race ? (a_pace == Pace::kFast ? 200 : 1500) : (a_pace == Pace::kFull ? 2500 : 1500);
            UndoStepLater(wait, a_run, [a_run, a_ref, a_race, a_female, a_tries, a_pace, a_done = std::move(a_done)]() {
                SwitchStep(a_run, a_ref, a_race, a_female, a_tries - 1, a_pace, a_done);
            });
        }
    }

    void SwitchThen(RE::FormID a_race, bool a_female, std::function<void(bool)> a_done, Pace a_pace)
    {
        if (const auto actor = Target()) {
            SwitchStep(++g_undoRun, actor->GetFormID(), a_race, a_female, 4, a_pace, std::move(a_done));
        }
    }

    void WhenLookIsOn(std::function<void(bool)> a_done)
    {
        const auto actor = Target();
        if (const auto now = KeyOf(actor.get())) {
            SwitchStep(++g_undoRun, now->ref, now->race, now->female, 4, Pace::kShort, std::move(a_done));  // nothing to switch: it only waits
        }
    }

    void CloseMenu(std::string_view a_what)
    {
        CloseByName(a_what);
    }

    void StartFromNow()
    {
        std::vector<UndoEntry> old;
        int                    ticket = 0;
        {
            std::lock_guard lock(g_lock);
            ticket = ++g_ticket;
            old.swap(g_undo);
            g_undoAt = 0;
            g_undoOpen.reset();
            ++g_editTick;
            g_saved.clear();
            g_pending.reset();
            g_startSaved.clear();
            g_startScales.clear();
            g_startPositions.clear();
            g_startHeads.clear();
            g_startErin.clear();
            g_resetTo.reset();
            g_openKey.reset();
        }
        for (const auto& entry : old) {
            DropFiles(entry);
        }
        StartLookLater(std::nullopt, ticket, 300, "after Reset Player");
    }

    bool CloseWithoutSaving()
    {
        ++g_undoRun;  // a switch or undo still on its way stops
        g_undoing = true;
        if (!CloseByName("Reset in RaceMenu")) {
            g_undoing = false;
            return false;
        }
        return true;
    }

    bool LeaveAndUndo()
    {
        auto ui = RE::UI::GetSingleton();
        if (!ui || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return false;
        }
        bool ready = false;
        {
            std::lock_guard lock(g_lock);
            ready = g_openKey && g_startSaved.contains(*g_openKey);
        }
        if (!ready) {
            logger::info("RaceSwitch: Leave and undo - no start look yet (wait 2 s after opening)");
            RE::DebugNotification("ShowRaceMenu NPC: nothing to undo yet");
            return false;
        }
        const int undo = ++g_undoRun;
        logger::info("RaceSwitch: Leave and undo started");
        UndoStep(undo);
        return true;
    }
}
