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

#include "Edit.h"

#include "RealMenu.h"

namespace Edit
{
    namespace
    {
        std::mutex          g_lock;
        RE::ObjectRefHandle g_crosshair;  // last reference under the crosshair
        RE::ActorHandle     g_target;     // the NPC to edit
        std::string         g_targetText;
        std::atomic<bool>   g_openPending{ false };
        std::atomic<RE::FormID> g_lastConsoleActor{ 0 };  // 0.4.91: the last actor (not the player) selected in the console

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

    bool OpenPending()
    {
        return g_openPending.load();
    }

    void OnFrameworkClosed()
    {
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
