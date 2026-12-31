// Undo - RaceMenu Undo / Redo: the menu session's history. One entry per finished change: a slider's value, a Sculpt step, or the
// whole look before and after.

#include "Internal.h"

namespace RaceSwitch
{
    namespace
    {
        // 0.4.191 / 0.4.194 (user 2026-11-26: RaceMenu Undo / Redo, race + sex too; 0.4.194: per slider move and smooth,
        // like Lifecast's - its idea, GPLv3, none of its code): the menu session's history, one entry per finished gesture.
        // A slider entry keeps the slider's value before / after the gesture (undo = the panel's own slider call with that
        // value: no reload, no rebuild). Any other change (race, sex, preset load, colour picker, makeup, paint, Reset race
        // look) keeps her whole look just before and just after it ("SRMNPC_Undo_<ref>_<n>" files + drawn scales / CME
        // positions; undo = RaceMenu's preset load of it, like Reset race look). Under g_lock (the atomics: any thread).
        constexpr std::size_t kUndoSteps = 100;  // was 25
    }

    std::vector<UndoEntry>   g_undo;           // entries [0, g_undoAt) are done, the rest can be redone
    int                      g_undoAt = 0;

    namespace
    {
        int                      g_undoSerial = 0;
    }

    std::optional<UndoEntry> g_undoOpen;       // the gesture still going on (not in g_undo yet)
    std::atomic<int>         g_editTick{ 0 };  // newest change (an entry closes when it stays the newest)
    std::atomic<bool>        g_undoApplying{ false };  // our own slider call / look load: not recorded
    std::atomic<bool>        g_undoBusy{ false };      // an undo / redo look load runs
    std::atomic<int>         g_undoGo{ 0 };            // the running look load (a new one or menu close stops the old)
    std::atomic<int>         g_undoQueue{ 0 };         // presses during a look load (-1 Undo, +1 Redo each)

    namespace
    {
        void                     MoveUndo(int a_step);

        // RaceMenu open (any thread).
        bool RaceMenuOpen()
        {
            auto ui = RE::UI::GetSingleton();
            return ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
        }

        // 0.4.194, UI thread: the panel's slider list entry (racesex_menu.swf RaceMenu.itemList, entry {type, callbackName,
        // sliderID, position ...} from SetSliders) for a slider callback + id; a_list: the list (for a redraw).
        bool SliderEntry(const std::string& a_callback, double a_id, RE::GFxValue& a_entry, RE::GFxValue* a_list)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue panels, list, entries;
            if (!movie || !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("itemList", &list) || !list.IsObject() || !list.Invoke("__get__entryList", &entries) || !entries.IsArray()) {
                return false;
            }
            const auto size = entries.GetArraySize();
            for (std::uint32_t i = 0; i < size; ++i) {
                RE::GFxValue entry, name, id;
                if (!entries.GetElement(i, &entry) || !entry.IsObject() || !entry.GetMember("callbackName", &name) || !name.IsString() ||
                    !entry.GetMember("sliderID", &id) || !id.IsNumber()) {
                    continue;
                }
                // this plugin's own sliders: there is one of each, and it can get another ID when the panel is filled again
                if (a_callback == name.GetString() && (id.GetNumber() == a_id || a_callback.starts_with("SRMNPC_"))) {
                    a_entry = entry;
                    if (a_list) {
                        *a_list = list;
                    }
                    return true;
                }
            }
            return false;
        }

        // UI thread: her whole look now as an undo look file (null: not saved).
        std::optional<UndoLook> SnapLook()
        {
            auto       actor = Target();
            const auto key = KeyOf(actor.get());
            if (!actor || !key) {
                return std::nullopt;
            }
            int serial = 0;
            {
                std::lock_guard lock(g_lock);
                serial = ++g_undoSerial;
            }
            const auto name = std::format("SRMNPC_Undo_{:08X}_{}", key->ref, serial);
            if (!RealMenu::SaveSwitchPreset(actor.get(), name)) {
                return std::nullopt;
            }
            {
                std::lock_guard lock(g_lock);
                g_files.insert(name);
            }
            return UndoLook{ *key, name, ScalesOf(actor.get()), PositionsOf(actor.get()) };
        }
    }

    // An entry's look files deleted (it left the history).
    void DropFiles(const UndoEntry& a_entry)
    {
        for (const auto* look : { &a_entry.lookBefore, &a_entry.lookAfter }) {
            if (look->file.empty()) {
                continue;
            }
            {
                std::lock_guard lock(g_lock);
                g_files.erase(look->file);
            }
            std::error_code ec;
            std::filesystem::remove(JslotPath(look->file), ec);
        }
    }

    namespace
    {
        // Log text of an entry.
        std::string EntryText(const UndoEntry& a_entry)
        {
            if (a_entry.slider) {
                return std::format("slider {} #{} {:.2f} -> {:.2f}", a_entry.callback, a_entry.sliderId, a_entry.before, a_entry.after);
            }
            if (a_entry.sculpt) {
                return std::format("sculpt action #{}", a_entry.sculptId);
            }
            if (!a_entry.sliders.empty()) {
                std::string out = std::format("{} slider(s) at once:", a_entry.sliders.size());
                for (const auto& s : a_entry.sliders) {
                    out += std::format(" #{} {:.2f} -> {:.2f}", s.sliderId, s.before, s.after);
                }
                return out;
            }
            return std::format("look change ({})", KeyText(a_entry.lookAfter.file.empty() ? a_entry.lookBefore.key : a_entry.lookAfter.key));
        }

        // A finished entry into the history (redo entries after the current one go; the oldest past kUndoSteps).
        void PushUndo(UndoEntry a_entry)
        {
            std::vector<UndoEntry> drop;
            std::size_t            count = 0;
            const auto             text = EntryText(a_entry);
            {
                std::lock_guard lock(g_lock);
                while (static_cast<int>(g_undo.size()) > g_undoAt) {
                    drop.push_back(std::move(g_undo.back()));
                    g_undo.pop_back();
                }
                g_undo.push_back(std::move(a_entry));
                while (g_undo.size() > kUndoSteps) {
                    drop.push_back(std::move(g_undo.front()));
                    g_undo.erase(g_undo.begin());
                }
                g_undoAt = static_cast<int>(g_undo.size());
                count = g_undo.size();
            }
            for (const auto& e : drop) {
                DropFiles(e);
            }
            logger::info("RaceSwitch: undo step {} kept: {}{}", count, text,
                drop.empty() ? "" : std::format(" ({} older / redo step(s) dropped)", drop.size()));
        }

        // UI thread: the gesture still going on becomes an entry (a look change: her look after it is saved now). A
        // slider that ended where it started is no entry.
        void CloseGesture()
        {
            std::optional<UndoEntry> entry;
            {
                std::lock_guard lock(g_lock);
                entry.swap(g_undoOpen);
            }
            if (!entry) {
                return;
            }
            if (entry->slider) {
                if (std::abs(entry->after - entry->before) > 1e-6) {
                    PushUndo(std::move(*entry));
                }
                return;
            }
            auto after = SnapLook();
            if (!after) {
                DropFiles(*entry);
                return;
            }
            entry->lookAfter = std::move(*after);
            PushUndo(std::move(*entry));
        }

        // a_ms later (UI thread): the gesture closes if nothing changed since, no look load runs, the left mouse button is
        // up if a_waitMouse (a look change being dragged: 0.2 s more) and no race / sex look is still being put back (1 s
        // more). 0.4.195 (user: a step per value paused on): a slider closes on a pause even with the button held.
        void CloseLater(int a_ms, bool a_waitMouse = true)
        {
            const int tick = ++g_editTick;
            std::thread([tick, a_ms, a_waitMouse]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddUITask([tick, a_waitMouse]() {
                    if (tick != g_editTick.load() || g_undoBusy.load() || !RaceMenuOpen()) {
                        return;
                    }
                    if (a_waitMouse && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
                        CloseLater(200, a_waitMouse);
                        return;
                    }
                    bool pending = false;
                    {
                        std::lock_guard lock(g_lock);
                        pending = g_pending.has_value();
                    }
                    if (pending) {
                        CloseLater(1000, a_waitMouse);
                        return;
                    }
                    CloseGesture();
                });
            }).detach();
        }
    }

    // UI thread: a change that is not a slider - her look before it is saved at its first call (once per gesture).
    void NoteLookChange(std::string_view a_what, int a_quietMs)
    {
        if (g_undoApplying.load() || g_undoBusy.load() || !RaceMenuOpen()) {
            return;
        }
        bool open = false;
        bool slider = false;
        {
            std::lock_guard lock(g_lock);
            open = g_undoOpen.has_value();
            slider = open && g_undoOpen->slider;
        }
        if (!open || slider) {
            if (slider) {
                CloseGesture();
            }
            auto before = SnapLook();
            if (!before) {
                return;
            }
            UndoEntry entry;
            entry.lookBefore = std::move(*before);
            std::lock_guard lock(g_lock);
            g_undoOpen = std::move(entry);
            logger::info("RaceSwitch: undo - look change starts ({})", a_what);
        }
        CloseLater(a_quietMs);
    }

    namespace
    {
        // UI thread: a slider moved (the panel's GameDelegate call, before the game handles it): its entry still holds the
        // value from before. One entry per gesture on one slider.
        void NoteSlider(const std::string& a_callback, double a_id, double a_value)
        {
            bool same = false;
            bool other = false;
            bool wholeLook = false;  // this slider's gesture is kept as a look change
            {
                std::lock_guard lock(g_lock);
                wholeLook = g_undoOpen && !g_undoOpen->slider && g_undoOpen->callback == a_callback;
                if (g_undoOpen && g_undoOpen->slider && g_undoOpen->callback == a_callback && g_undoOpen->sliderId == a_id) {
                    g_undoOpen->after = a_value;
                    same = true;
                } else {
                    other = g_undoOpen.has_value();
                }
            }
            if (!same) {
                RE::GFxValue entry, position;
                if (!SliderEntry(a_callback, a_id, entry, nullptr) || !entry.GetMember("position", &position) || !position.IsNumber()) {
                    NoteLookChange(a_callback, 600);  // not in the slider list: kept as a look change
                    return;
                }
                if (wholeLook) {
                    NoteLookChange(a_callback, 600);  // still the same move
                    return;
                }
                if (other) {
                    CloseGesture();
                }
                if (a_callback == "ChangeHairColorPreset" && !RealMenu::HairColourOnSlider(position.GetNumber())) {
                    // A picked colour, or a preset's: the slider stands at 0 and would bring the race's first one back
                    NoteLookChange(a_callback, 600);
                    std::lock_guard lock(g_lock);
                    if (g_undoOpen && !g_undoOpen->slider) {
                        g_undoOpen->callback = a_callback;
                    }
                    return;
                }
                UndoEntry e;
                e.slider = true;
                e.callback = a_callback;
                e.sliderId = a_id;
                e.before = position.GetNumber();
                e.after = a_value;
                std::lock_guard lock(g_lock);
                g_undoOpen = std::move(e);
            }
            CloseLater(250, false);  // each value the slider rests on 0.25 s is a step (also mid-drag)
        }

        // UI thread: a slider set to a_value the way the panel's own slider does it (racesex_menu.swf setSlider's
        // changedCallback): GameDelegate.call(callbackName, [value, sliderID]), skse.SendModEvent("RSM_SliderChange",
        // callbackName, value) for RaceMenu's script sliders, the entry's position, then the list redrawn.
        // UI thread - skee's sculpt history goes to action a_index (-1 = before the first), the way the Sculpt tab's
        // History list does it (CharGen.GoToAction, then the list's historyIndex + requestUpdate). False: no Sculpt tab.
        bool ApplySculpt(int a_index)
        {
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie : nullptr;
            RE::GFxValue charGen, panels, editor, list;
            if (!movie || !movie->GetVariable(&charGen, "_global.skse.plugins.CharGen") || !charGen.IsObject() ||
                !movie->GetVariable(&panels, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance") || !panels.IsObject() ||
                !panels.GetMember("vertexEditor", &editor) || !editor.IsObject()) {
                return false;
            }
            RE::GFxValue arg(static_cast<double>(a_index)), result;
            g_undoApplying = true;
            charGen.Invoke("GoToAction", &result, &arg, 1);
            if (editor.GetMember("historyList", &list) && list.IsObject()) {
                list.SetMember("historyIndex", result.IsNumber() ? result : arg);
                list.Invoke("requestUpdate");
            }
            g_undoApplying = false;
            return true;
        }

        bool ApplySlider(const UndoEntry& a_entry, double a_value)
        {
            RE::GFxValue entry, list;
            if (!SliderEntry(a_entry.callback, a_entry.sliderId, entry, &list)) {
                return false;
            }
            auto ui = RE::UI::GetSingleton();
            auto menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
            auto movie = menu ? menu->uiMovie : nullptr;
            g_undoApplying = true;
            const bool called = CallMenu(a_entry.callback.c_str(), { RE::GFxValue(a_value), RE::GFxValue(a_entry.sliderId) });
            RE::GFxValue skse;
            if (movie && movie->GetVariable(&skse, "_global.skse") && skse.IsObject()) {
                RE::GFxValue args[3];
                args[0] = "RSM_SliderChange";
                args[1] = a_entry.callback.c_str();
                args[2] = a_value;
                skse.Invoke("SendModEvent", nullptr, args, 3);
            }
            entry.SetMember("position", a_value);
            list.Invoke("InvalidateData");
            g_undoApplying = false;
            return called;
        }
        void ApplyLook(std::shared_ptr<UndoLook> a_look, int a_go, int a_tries);

        // a_ms later (UI thread): the next part of the same look load, if nothing stopped it.
        void ApplyLookLater(int a_ms, std::shared_ptr<UndoLook> a_look, int a_go, int a_tries)
        {
            std::thread([a_ms, a_look, a_go, a_tries]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddUITask([a_look, a_go, a_tries]() {
                    if (a_go != g_undoGo.load()) {
                        return;
                    }
                    if (!RaceMenuOpen()) {
                        g_undoBusy = false;
                        return;
                    }
                    ApplyLook(a_look, a_go, a_tries);
                });
            }).detach();
        }

        // The look load is over: busy off, a press made meanwhile runs (one step of the queue).
        void LookLoadDone()
        {
            g_undoBusy = false;
            const int queued = g_undoQueue.load();
            if (queued != 0) {
                const int step = queued < 0 ? -1 : 1;
                g_undoQueue -= step;
                SKSE::GetTaskInterface()->AddUITask([step]() { MoveUndo(step); });
            }
        }

        // UI thread: an undo look back on her - sex, then race through the menu's own calls (one per try, 2.5 s apart,
        // like Leave and undo), then the look like Reset race look loads it (body sliders / transforms off, the file
        // through RaceMenu's preset load, drawn scales 1 s later).
        void ApplyLook(std::shared_ptr<UndoLook> a_look, int a_go, int a_tries)
        {
            const auto& look = *a_look;
            auto        actor = Target();
            const auto  now = KeyOf(actor.get());
            if (!actor || !now || now->ref != look.key.ref) {
                logger::warn("RaceSwitch: undo / redo stopped - the menu's actor changed");
                g_undoBusy = false;
                return;
            }
            if (a_tries >= 4) {
                logger::warn("RaceSwitch: undo / redo stopped - could not get back to {}", KeyText(look.key));
                RE::DebugNotification("ShowRaceMenu NPC: couldn't undo that race or sex change");
                g_undoBusy = false;
                return;
            }
            g_undoApplying = true;  // the menu calls below are no new entry
            if (now->female != look.key.female) {
                logger::info("RaceSwitch: undo / redo - sex back to {}", look.key.female ? "female" : "male");
                CallMenu("ChangeSex", { RE::GFxValue(look.key.female ? 1.0 : 0.0) });
                g_undoApplying = false;
                ApplyLookLater(2500, a_look, a_go, a_tries + 1);
                return;
            }
            if (now->race != look.key.race) {
                if (!ChangeRaceThroughMenu(look.key.race, "undo / redo")) {  // also a race not in the list
                    g_undoApplying = false;
                    logger::warn("RaceSwitch: undo / redo stopped - {}: the menu's race change could not be called", KeyText(look.key));
                    RE::DebugNotification("ShowRaceMenu NPC: couldn't undo that race change");
                    g_undoBusy = false;
                    return;
                }
                g_undoApplying = false;
                ApplyLookLater(2500, a_look, a_go, a_tries + 1);
                return;
            }
            int ticket = 0;
            {
                std::lock_guard lock(g_lock);
                ticket = ++g_ticket;  // a pending put-back / clean step of the switch is dropped
                g_pending.reset();
            }
            if (g_bodyMorph) {
                g_bodyMorph->ClearMorphs(actor.get());
            }
            if (g_transform) {
                g_transform->RemoveAllReferenceTransforms(actor.get());
            } else if (const auto base = actor->GetActorBase()) {
                TakeOffTransforms(actor.get(), base->IsFemale(), RaceMenuTransformKey);  // RaceMenu 0.4.16
            }
            if (!actor->IsPlayerRef()) {
                DropWrongHeadTexture(actor.get(), look.file);
                RealMenu::TintsToRaceDefaults("undo / redo");  // NPC session only (0.4.168: Makeup textures matched right)
            }
            const bool loaded = LoadThroughMenu(look.file);
            g_undoApplying = false;
            if (!loaded) {
                g_undoBusy = false;
                return;
            }
            RealMenu::GuardPlayerReloads(2500);
            logger::info("RaceSwitch: undo / redo - look back on ({}, {})", KeyText(look.key), FileTints(look.file));
            PendScales(look.key, look.scales, look.positions);
            InOneSecond([key = look.key, ticket, scales = look.scales, positions = look.positions]() {
                ApplyScales(key, ticket, scales, positions, "1 s after undo / redo");
            });
            ErinPresetLater(look.key, ticket, true);  // an Erin Lazy Follower: her Erin skin (only) again
            // the menu's slider reload after the load (0.5 s) and the scales (1 s) are no new entry; busy goes after them
            std::thread([a_go]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                if (a_go != g_undoGo.load()) {
                    return;
                }
                ++g_editTick;
                {
                    std::lock_guard lock(g_lock);
                    g_undoOpen.reset();  // anything the load itself sent
                }
                LookLoadDone();
            }).detach();
        }

        // UI thread: undo (a_step -1) / redo (+1). The gesture still going on is closed first.
        void MoveUndo(int a_step)
        {
            const char* what = a_step < 0 ? "Undo" : "Redo";
            if (!RaceMenuOpen()) {
                return;
            }
            if (g_undoBusy.load()) {
                // Kept, run one after another
                g_undoQueue += a_step;
                logger::info("RaceSwitch: RaceMenu {} pressed during an undo / redo - queued ({} waiting)", what, std::abs(g_undoQueue.load()));
                return;
            }
            bool pending = false;
            {
                std::lock_guard lock(g_lock);
                pending = g_pending.has_value();
            }
            if (pending) {
                logger::info("RaceSwitch: {} - a race / sex look is still being put back, try again in a moment", what);
                RE::DebugNotification("ShowRaceMenu NPC: wait a moment, the race or sex change is still loading");
                return;
            }
            ++g_editTick;  // a close still waiting is done here
            CloseGesture();
            UndoEntry entry;
            int       index = -1;
            int       count = 0;
            {
                std::lock_guard lock(g_lock);
                count = static_cast<int>(g_undo.size());
                index = a_step < 0 ? g_undoAt - 1 : g_undoAt;
                if (index >= 0 && index < count) {
                    entry = g_undo[index];
                    g_undoAt += a_step;
                } else {
                    index = -1;
                }
            }
            if (index < 0) {
                g_undoQueue = 0;
                logger::info("RaceSwitch: RaceMenu {} - nothing to {}", what, a_step < 0 ? "undo" : "redo");
                RE::DebugNotification(a_step < 0 ? "ShowRaceMenu NPC: nothing to undo" : "ShowRaceMenu NPC: nothing to redo");
                return;
            }
            logger::info("RaceSwitch: RaceMenu {} - step {} of {}: {}", what, index + 1, count, EntryText(entry));
            if (entry.sculpt) {
                if (!ApplySculpt(a_step < 0 ? entry.sculptId - 1 : entry.sculptId)) {
                    logger::warn("RaceSwitch: RaceMenu {} - the Sculpt tab's history not found - skipped", what);
                }
                return;
            }
            if (entry.slider) {
                if (!ApplySlider(entry, a_step < 0 ? entry.before : entry.after)) {
                    logger::warn("RaceSwitch: RaceMenu {} - slider {} #{} not in the menu's list now - skipped", what, entry.callback, entry.sliderId);
                }
                return;
            }
            if (!entry.sliders.empty()) {
                for (const auto& s : entry.sliders) {
                    if (!ApplySlider(s, a_step < 0 ? s.before : s.after)) {
                        logger::warn("RaceSwitch: RaceMenu {} - slider {} #{} not in the menu's list now - skipped", what, s.callback, s.sliderId);
                    }
                }
                return;
            }
            auto look = std::make_shared<UndoLook>(a_step < 0 ? entry.lookBefore : entry.lookAfter);
            g_undoBusy = true;
            const int go = ++g_undoGo;
            ApplyLook(look, go, 0);
        }
    }

    void NoteMenuCall(const char* a_method, const RE::GFxValue* a_args, std::uint32_t a_argCount)
    {
        if (!a_method || g_undoApplying.load() || g_undoBusy.load() || !RaceMenuOpen() ||
            std::strcmp(a_method, RealMenu::kResetExpressions) == 0) {  // what it does is the step (SlidersToZero)
            return;
        }
        const std::string_view method(a_method);
        if (method == "ChangeRace" || method == "ChangeSex") {
            NoteLookChange(method, 3500);  // its own look put-back runs ~2 s after it (ChangeRace sends [index, -1])
            return;
        }
        // a slider: GameDelegate.call(callbackName, [position, sliderID]) -> args [request, position, sliderID]
        if (a_args && a_argCount == 3 && a_args[1].IsNumber() && a_args[2].IsNumber()) {
            NoteSlider(a_method, a_args[2].GetNumber(), a_args[1].GetNumber());
            return;
        }
        if (method.starts_with("Change") && method != "ChangeName") {
            NoteLookChange(method, 600);
        }
    }

    void NoteSculptAction(int a_id)
    {
        if (g_undoApplying.load() || g_undoBusy.load() || !RaceMenuOpen()) {
            return;
        }
        ++g_editTick;  // a gesture still open closes first (its step comes before this one)
        CloseGesture();
        UndoEntry entry;
        entry.sculpt = true;
        entry.sculptId = a_id;
        PushUndo(std::move(entry));
    }

    int SlidersToZero(int a_tab)
    {
        const auto   ui = RE::UI::GetSingleton();
        const auto   menu = ui ? ui->GetMenu(RE::RaceSexMenu::MENU_NAME) : nullptr;
        const auto   movie = menu ? menu->uiMovie : nullptr;
        RE::GFxValue list, entries;
        if (g_undoApplying.load() || g_undoBusy.load() || !movie ||
            !movie->GetVariable(&list, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance.itemList") || !list.IsObject() ||
            !list.GetMember("entryList", &entries) || !entries.IsArray()) {
            return 0;
        }
        UndoEntry step;
        for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
            RE::GFxValue entry, tab, name, id, position, low, high;
            if (!entries.GetElement(i, &entry) || !entry.IsObject() || !entry.GetMember("filterFlag", &tab) || !tab.IsNumber() ||
                static_cast<int>(tab.GetNumber()) != a_tab || !entry.GetMember("callbackName", &name) || !name.IsString() ||
                std::strcmp(name.GetString(), "ChangeDoubleMorph") != 0 || !entry.GetMember("sliderID", &id) || !id.IsNumber() ||
                !entry.GetMember("position", &position) || !position.IsNumber()) {
                continue;
            }
            double zero = 0.0;
            if (entry.GetMember("sliderMin", &low) && low.IsNumber() && entry.GetMember("sliderMax", &high) && high.IsNumber() && low.GetNumber() <= high.GetNumber()) {
                zero = std::clamp(0.0, low.GetNumber(), high.GetNumber());
            }
            if (std::abs(position.GetNumber() - zero) > 1e-4) {
                UndoEntry move;
                move.slider = true;
                move.callback = name.GetString();
                move.sliderId = id.GetNumber();
                move.before = position.GetNumber();
                move.after = zero;
                step.sliders.push_back(std::move(move));
            }
        }
        if (step.sliders.empty()) {
            return 0;
        }
        ++g_editTick;  // a gesture still open closes first (its step comes before this one)
        CloseGesture();
        int count = 0;
        for (const auto& move : step.sliders) {
            count += ApplySlider(move, move.after) ? 1 : 0;
        }
        PushUndo(std::move(step));  // just the sliders: a whole look loaded back would leave the Expressions out
        return count;
    }

    void NoteUndoEdit(std::string_view a_what)
    {
        if (a_what == "RSM_SliderChange") {
            return;  // the slider's own GameDelegate call is its entry (NoteMenuCall)
        }
        NoteLookChange(a_what, a_what == "preset loaded" ? 2500 : 600);  // a preset load: RaceMenu's reload 0.5 s later
    }

    namespace
    {
        // One node's skee transform keys on the third-person skeleton - RaceMenu's own slider keys (scale /
        // position, the sum of their position offsets) and whether another mod's key is on it too (0.4.200).
        struct NodeKeys
        {
            bool                   scale = false;
            bool                   position = false;
            bool                   other = false;
            INiTransform::Position offset{ 0.0f, 0.0f, 0.0f };
        };

        // Collects every node's keys. 0.4.200 (user video 2026-11-26 15-40-37: player's breasts broken after a preset
        // load - 0.4.198 took 97 MuSE / SOFTBODY position keys off: Soft_*, mouth, anus bones; MuSE's keys are the whole
        // bone position and MuSE puts them back itself): only RaceMenu's own keys count, any other key marks the node.
        class NodeKeysCollector : public INiTransform::NodeVisitor
        {
        public:
            bool VisitPosition(const char* a_node, const char* a_key, INiTransform::Position& a_position) override
            {
                if (a_node && a_key) {
                    auto& n = nodes[a_node];
                    if (!RaceMenuTransformKey(a_key)) {
                        n.other = true;
                        return false;
                    }
                    n.position = true;
                    n.offset.x += a_position.x;
                    n.offset.y += a_position.y;
                    n.offset.z += a_position.z;
                }
                return false;
            }
            bool VisitRotation(const char* a_node, const char* a_key, INiTransform::Rotation&) override
            {
                if (a_node && a_key && !RaceMenuTransformKey(a_key)) {
                    nodes[a_node].other = true;
                }
                return false;
            }
            bool VisitScale(const char* a_node, const char* a_key, float) override
            {
                if (a_node && a_key) {
                    if (RaceMenuTransformKey(a_key)) {
                        nodes[a_node].scale = true;
                    } else {
                        nodes[a_node].other = true;
                    }
                }
                return false;
            }
            bool VisitScaleMode(const char*, const char*, std::uint32_t) override { return false; }
            std::map<std::string, NodeKeys> nodes;
        };

        // The actor's keys per node now (third person, her sex).
        std::map<std::string, NodeKeys> NodeKeysOf(RE::Actor* a_actor, bool a_female)
        {
            NodeKeysCollector collector;
            if (g_transform && a_actor) {
                g_transform->VisitNodes(a_actor, false, a_female, collector);
            }
            return std::move(collector.nodes);
        }

        // BeforePresetLoad with RaceMenu 0.4.16: the bones RaceMenu's sliders hold now; 1 s after the load (after RaceMenu's reload) the
        // ones the preset has nothing for are drawn again, from the skeleton and what other mods hold on them.
        void OldBonesAfterPreset(RE::Actor* a_actor, const Key& a_key)
        {
            const auto held = [](RE::Actor* a_of, bool a_female) {
                std::set<std::string> nodes;
                for (const bool first : { false, true }) {
                    for (const auto& [node, name] : OldTransformKeys(a_of, first, a_female, RaceMenuTransformKey)) {
                        nodes.insert(node);
                    }
                }
                return nodes;
            };
            auto before = held(a_actor, a_key.female);
            if (before.empty()) {
                return;
            }
            InOneSecond([a_key, held, ticket = g_ticket.load(), before = std::move(before)]() {
                auto       actor = Target();
                const auto now = KeyOf(actor.get());
                if (ticket != g_ticket.load() || !now || *now != a_key) {
                    return;  // another race / sex or another look since: that one looks after its bones
                }
                auto nodes = before;
                for (const auto& node : held(actor.get(), a_key.female)) {
                    nodes.erase(node);
                }
                RedrawMovedNodes(a_key, ticket, nodes, "1 s after a preset load");
            });
        }
    }

    void BeforePresetLoad(std::string_view a_path)
    {
        if (RealMenu::IsTempLookFile(a_path)) {  // own looks are SRMNPC_ too now
            return;  // this plugin's own loads put their bones back themselves
        }
        auto       actor = Target();
        const auto key = KeyOf(actor.get());
        auto       root = actor ? actor->Get3D(false) : nullptr;
        if (!actor || !key || !root) {
            return;
        }
        SettleScales(actor.get(), *key);
        if (!g_transform) {
            OldBonesAfterPreset(actor.get(), *key);
            return;
        }
        // 0.4.198 (user video 2026-11-26 15-05-36: after a preset load genital / body-scale bones kept their old size until
        // that slider was touched): skee's preset load removes every transform key and adds the preset's, but leaves a
        // bone without keys as it is drawn (skee source, Race Change Fix 0.3.6). 1 s after the load (after RaceMenu's
        // reload) a bone that had a scale / position key before and has none now goes back: scale 1, its old offsets
        // taken off - only if it is still drawn as before the load (nothing else moved it).
        auto before = NodeKeysOf(actor.get(), key->female);
        if (before.empty()) {
            return;
        }
        std::map<std::string, std::pair<float, RE::NiPoint3>> drawn;
        for (const auto& [node, keys] : before) {
            if (auto obj = root->GetObjectByName(node)) {
                drawn.emplace(node, std::make_pair(obj->local.scale, obj->local.translate));
            }
        }
        const int ticket = g_ticket.load();
        InOneSecond([key = *key, ticket, before = std::move(before), drawn = std::move(drawn)]() {
            auto       actor = Target();
            const auto now = KeyOf(actor.get());
            auto       root = actor ? actor->Get3D(false) : nullptr;
            if (ticket != g_ticket.load() || !now || *now != key || !root) {
                return;
            }
            const auto  after = NodeKeysOf(actor.get(), key.female);
            int         scales = 0;
            int         moved = 0;
            std::string log;
            for (const auto& [node, keys] : before) {
                auto       obj = root->GetObjectByName(node);
                auto       old = drawn.find(node);
                const auto it = after.find(node);
                // a bone another mod keys too (MuSE, SOFTBODY) before or after the load is left alone
                if (!obj || old == drawn.end() || keys.other || (it != after.end() && it->second.other)) {
                    continue;
                }
                if (keys.scale && (it == after.end() || !it->second.scale) && std::abs(obj->local.scale - old->second.first) < 1e-4f &&
                    std::abs(obj->local.scale - 1.0f) > 1e-4f) {
                    log += std::format(" '{}' scale {:.3f} -> 1;", node, obj->local.scale);
                    obj->local.scale = 1.0f;
                    ++scales;
                }
                const auto& p = obj->local.translate;
                const auto& q = old->second.second;
                if (keys.position && (it == after.end() || !it->second.position) && std::abs(p.x - q.x) < 1e-4f && std::abs(p.y - q.y) < 1e-4f &&
                    std::abs(p.z - q.z) < 1e-4f && (keys.offset.x != 0.0f || keys.offset.y != 0.0f || keys.offset.z != 0.0f)) {
                    log += std::format(" '{}' position offset ({:.2f}, {:.2f}, {:.2f}) taken off;", node, keys.offset.x, keys.offset.y, keys.offset.z);
                    obj->local.translate.x -= keys.offset.x;
                    obj->local.translate.y -= keys.offset.y;
                    obj->local.translate.z -= keys.offset.z;
                    ++moved;
                }
            }
            if (scales || moved) {
                RE::NiUpdateData data;
                root->Update(data);
            }
            logger::info("RaceSwitch: {} 1 s after a preset load: {} bone scale(s) / {} bone position(s) without keys now set back{}",
                KeyText(key), scales, moved, log);
        });
    }

    void Undo()
    {
        MoveUndo(-1);
    }

    void Redo()
    {
        MoveUndo(1);
    }

    bool UndoRunning()
    {
        return g_undoBusy.load();
    }
}
