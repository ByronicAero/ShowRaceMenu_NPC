// Edit - picks the NPC to edit (crosshair / console / Logging row / hotkey) and opens the real RaceMenu on her
// (RealMenu) once the SKSE Menu Framework window has closed.
// 0.4.147: the old cosmetic-panel path (UIExtensions' UICosmeticMenu with RaceMenu's panel, 0.3.x) is removed.
// 0.4.91: "Console selection" did not work (user): a console click often selects a non-actor (light beam, dust, a
//         marker in front of her) or the selection is gone by the time the menu button runs. Like Lazy Followers NG:
//         the last ACTOR selected in the console is remembered (checked every time the console closes) and used then.
// 0.4.91 log: the selection read "none" every time - CommonLib's Console::SelectedRef ID (AE 405935) is not in the
//         1.6.1170 Address Library. 0.4.92: own read of the handle Console::SetSelectedRef (ID 51093, 8F5950) writes:
//         ID 504099 = RVA 31ACD74 (SE 519394 as in CommonLib).
// 0.4.93: "Crosshair target" / "Console selection" (user video 10-51-27: they only set the target) also open the real
//         RaceMenu on her when the menu window closes, like the hotkey does for the crosshair NPC.
// 0.4.212 (user): "Open RaceMenu" button - the player's own RaceMenu (Game.ShowRaceMenu) once the window closes.
// 0.4.227 (user): RaceMenu queue - several selected actors open one after the other (RequestOpenQueue, StopQueue).

#include "Edit.h"


#include "Papyrus.h"
#include "RealMenu.h"
#include "SKSEMenuFramework.h"
#include "Teleport.h"

#include <deque>

namespace Edit
{
    namespace
    {
        std::mutex          g_lock;
        RE::ObjectRefHandle g_crosshair;  // last reference under the crosshair
        RE::ActorHandle     g_target;     // the NPC to edit
        std::string         g_targetText;
        std::atomic<bool>   g_openPending{ false };
        std::atomic<RE::FormID> g_openFar{ 0 };  // 0.4.272 (0.4.263): an actor not near you - brought here, then RaceMenu on her
        std::atomic<bool>   g_openPlayerPending{ false };  // 0.4.212: the player's own RaceMenu
        std::atomic<RE::FormID> g_lastConsoleActor{ 0 };  // 0.4.91: the last actor (not the player) selected in the console
        // 0.4.227: actors waiting for their RaceMenu (first = next) and whether the waiter thread runs
        std::mutex                                     g_queueLock;
        std::deque<std::pair<RE::FormID, std::string>> g_queue;
        std::atomic<bool>                              g_queueRunning{ false };
        void                                           RunQueue();

        // Main thread (0.4.92): the reference selected in the console (CommonLib's ID is missing on 1.6.1170).
        RE::NiPointer<RE::TESObjectREFR> ConsoleSelection()
        {
            REL::Relocation<RE::ObjectRefHandle*> selected{ REL::RelocationID(519394, 504099) };
            return selected->get();
        }

        // Main thread: the console's selection when it is an actor (not the player) - remembered (0.4.91).
        RE::Actor* ConsoleActorNow()
        {
            auto ref = ConsoleSelection();
            auto actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (actor && !actor->IsPlayerRef()) {
                g_lastConsoleActor = actor->GetFormID();
                return actor;
            }
            return nullptr;
        }

        // Console closed: its selection checked (an actor is remembered for "Console selection").
        class ConsoleSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && a_event->menuName == RE::Console::MENU_NAME) {
                    SKSE::GetTaskInterface()->AddTask([]() { ConsoleActorNow(); });
                }
                if (a_event && !a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                    RunQueue();  // 0.4.227: the next queued actor
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // "Name [form ID]" of a reference.
        std::string Describe(RE::Actor* a_actor)
        {
            const char* n = a_actor->GetDisplayFullName();
            return std::format("{} [{:08X}]", n && *n ? n : "(no name)", a_actor->GetFormID());
        }

        // Makes a_actor the target (main thread). The player is refused: RaceMenu itself edits the player. False = refused.
        bool SetTarget(RE::Actor* a_actor, std::string_view a_from)
        {
            if (!a_actor) {
                logger::info("Target ({}): no actor there", a_from);
                RE::DebugNotification("ShowRaceMenu NPC: no actor there");
                return false;
            }
            if (a_actor->IsPlayerRef()) {
                logger::info("Target ({}): the player - use RaceMenu itself", a_from);
                RE::DebugNotification("ShowRaceMenu NPC: that is you - use RaceMenu itself");
                return false;
            }
            std::lock_guard lock(g_lock);
            g_target = a_actor->GetHandle();
            g_targetText = Describe(a_actor);
            logger::info("Target ({}): {}", a_from, g_targetText);
            return true;
        }

        // 0.4.227, main thread: the next queued actor that is loaded becomes the target and her RaceMenu opens. False = none
        // opened (queue empty / every one left was not loaded - those are dropped with a log line).
        bool OpenNextQueued()
        {
            while (true) {
                std::pair<RE::FormID, std::string> next;
                std::size_t                        left = 0;
                {
                    std::lock_guard lock(g_queueLock);
                    if (g_queue.empty()) {
                        return false;
                    }
                    next = g_queue.front();
                    g_queue.pop_front();
                    left = g_queue.size();
                }
                auto actor = RE::TESForm::LookupByID<RE::Actor>(next.first);
                if (!actor || !actor->Is3DLoaded()) {
                    logger::info("RaceMenu queue: {} not loaded - skipped", next.second);
                    continue;
                }
                if (!SetTarget(actor, "RaceMenu queue")) {
                    continue;
                }
                logger::info("RaceMenu queue: opening on {} ({} more waiting)", next.second, left);
                const auto note = left ? std::format("ShowRaceMenu NPC: RaceMenu on {} ({} more queued - open this mod's window to stop)", next.second, left) :
                                         std::format("ShowRaceMenu NPC: RaceMenu on {} (last in the queue)", next.second);
                RE::DebugNotification(note.c_str());
                RealMenu::Open(actor);
                return true;
            }
        }

        // 0.4.227, any thread: waits until RaceMenu (and the session's Done work) is over and no SKSE Menu Framework
        // window is open, then opens the next queued actor; if her menu did not open, the one after her.
        void RunQueue()
        {
            {
                std::lock_guard lock(g_queueLock);
                if (g_queue.empty()) {
                    return;
                }
            }
            if (g_queueRunning.exchange(true)) {
                return;
            }
            std::thread([]() {
                std::this_thread::sleep_for(std::chrono::seconds(2));  // Done's saves / rebuild on the one before
                const auto menuUp = []() {
                    auto ui = RE::UI::GetSingleton();
                    return RealMenu::Active() || (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME));
                };
                while (true) {
                    {
                        std::lock_guard lock(g_queueLock);
                        if (g_queue.empty()) {
                            break;
                        }
                    }
                    if (menuUp() || SKSEMenuFramework::IsAnyBlockingWindowOpened() || g_openPending.load() || g_openPlayerPending.load()) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(250));
                        continue;
                    }
                    SKSE::GetTaskInterface()->AddTask([]() { OpenNextQueued(); });
                    std::this_thread::sleep_for(std::chrono::seconds(3));
                    if (menuUp()) {
                        break;  // her menu is open - its close runs the queue again
                    }
                }
                g_queueRunning = false;
                if (!menuUp()) {  // her menu closed again before this thread ended
                    RunQueue();
                }
            }).detach();
        }

        // Crosshair event sink: keeps the last reference under the crosshair (none when it leaves).
        class CrosshairSink : public RE::BSTEventSink<SKSE::CrosshairRefEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const SKSE::CrosshairRefEvent* a_event, RE::BSTEventSource<SKSE::CrosshairRefEvent>*) override
            {
                std::lock_guard lock(g_lock);
                g_crosshair = a_event && a_event->crosshairRef ? a_event->crosshairRef->GetHandle() : RE::ObjectRefHandle{};
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static CrosshairSink sink;
        if (auto src = SKSE::GetCrosshairRefEventSource()) {
            src->AddEventSink(&sink);
        }
        static ConsoleSink consoleSink;  // 0.4.91
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&consoleSink);
        }
    }

    void UseCrosshair()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            RE::NiPointer<RE::TESObjectREFR> ref;
            {
                std::lock_guard lock(g_lock);
                ref = g_crosshair.get();
            }
            if (SetTarget(ref ? ref->As<RE::Actor>() : nullptr, "crosshair")) {
                RequestOpen();  // 0.4.93: opens on her when the menu window closes
            }
        });
    }

    // The actor under the crosshair now (main thread).
    RE::Actor* CrosshairActor()
    {
        RE::NiPointer<RE::TESObjectREFR> ref;
        {
            std::lock_guard lock(g_lock);
            ref = g_crosshair.get();
        }
        return ref ? ref->As<RE::Actor>() : nullptr;
    }

    // Makes a_actor the target now (main thread).
    void SetTargetNow(RE::Actor* a_actor, std::string_view a_from)
    {
        SetTarget(a_actor, a_from);
    }

    void UseConsole()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            auto actor = ConsoleActorNow();  // 0.4.91: else the last actor selected there
            if (!actor) {
                const auto last = g_lastConsoleActor.load();
                actor = last ? RE::TESForm::LookupByID<RE::Actor>(last) : nullptr;
                auto ref = ConsoleSelection();
                logger::info("Target (console): selection now {} - last actor selected there {:08X}",
                    ref ? std::format("{:08X} (not an actor / the player)", ref->GetFormID()) : std::string("none"), last);
            }
            if (SetTarget(actor, "console")) {
                RequestOpen();  // 0.4.93: opens on her when the menu window closes
            }
        });
    }

    std::string TargetText()
    {
        std::lock_guard lock(g_lock);
        return g_target.get() ? g_targetText : std::string{};
    }

    RE::Actor* Target()
    {
        std::lock_guard lock(g_lock);
        return g_target.get().get();
    }

    void RequestOpen()
    {
        g_openPending = true;
        logger::info("Open requested - waits for the SKSE Menu Framework window to close");
    }

    // 0.4.212: the player's own RaceMenu once the window closes.
    void RequestOpenPlayer()
    {
        g_openPlayerPending = true;
        logger::info("Open RaceMenu (player) requested - waits for the SKSE Menu Framework window to close");
    }

    void RequestOpenQueue(const std::vector<RE::FormID>& a_refs)
    {
        std::vector<std::pair<RE::FormID, std::string>> list;
        for (const auto id : a_refs) {
            auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (actor && !actor->IsPlayerRef() && actor->Is3DLoaded()) {
                list.emplace_back(id, Describe(actor));
            }
        }
        if (list.empty()) {
            logger::info("RaceMenu queue: none of the {} selected actor(s) is loaded - nothing done", a_refs.size());
            return;
        }
        if (!SetTarget(RE::TESForm::LookupByID<RE::Actor>(list.front().first), "Actors right-click")) {
            return;
        }
        {
            std::lock_guard lock(g_queueLock);
            g_queue.assign(list.begin() + 1, list.end());
        }
        if (list.size() > 1) {
            logger::info("RaceMenu queue: {} first, {} queued after it", list.front().second, list.size() - 1);
        }
        RequestOpen();
    }

    std::vector<std::string> QueueNames()
    {
        std::lock_guard          lock(g_queueLock);
        std::vector<std::string> out;
        for (const auto& entry : g_queue) {
            out.push_back(entry.second);
        }
        return out;
    }

    void StopQueue()
    {
        std::size_t dropped = 0;
        {
            std::lock_guard lock(g_queueLock);
            dropped = g_queue.size();
            g_queue.clear();
        }
        logger::info("RaceMenu queue: stopped by the user - {} actor(s) dropped", dropped);
    }

    bool OpenPending()
    {
        return g_openPending.load() || g_openPlayerPending.load() || g_openFar.load() != 0;
    }

    void RequestOpenFar(RE::FormID a_ref)
    {
        g_openFar = a_ref;
        logger::info("Open requested on {:08X} (not near you) - brought here once the SKSE Menu Framework window closes", a_ref);
    }

    void OnFrameworkClosed()
    {
        if (const auto notNear = g_openFar.exchange(0); notNear != 0) {  // 0.4.272 (0.4.263)
            g_openPending = false;
            // 0.5.53: not brought here at all when RaceMenu would refuse it
            if (auto away = RE::TESForm::LookupByID<RE::Actor>(notNear);
                away && (!RealMenu::UnsupportedLook(away).empty() || RealMenu::MadeWhilePlaying(away))) {  // 0.5.73
                SKSE::GetTaskInterface()->AddTask([notNear]() {
                    if (auto a = RE::TESForm::LookupByID<RE::Actor>(notNear)) {
                        RealMenu::Open(a);  // only says why (not supported) and returns
                    }
                });
                return;
            }
            Teleport::BringThen(
                notNear,
                [](RE::Actor* a_actor) {
                    SetTargetNow(a_actor, "Actors right-click (not near you)");
                    RealMenu::Open(a_actor);
                },
                -1, "RaceMenu");
            return;
        }
        if (g_openPlayerPending.exchange(false)) {
            g_openPending = false;
            logger::info("Open RaceMenu (player)");
            SKSE::GetTaskInterface()->AddTask([]() { Papyrus::CallStatic("Game", "ShowRaceMenu", [](const Papyrus::Variable&) {}); });
            return;
        }
        if (!g_openPending.exchange(false)) {
            return;
        }
        SKSE::GetTaskInterface()->AddTask([]() {
            RE::Actor* actor = nullptr;
            {
                std::lock_guard lock(g_lock);
                actor = g_target.get().get();
            }
            RealMenu::Open(actor);
        });
    }
}
