// CleanSave - the game save Clean Everything makes at its end (CleanSave.h). It waits until RaceMenu, its queue, Reset Player and
// every menu that pauses the game are done, then asks for a normal save (Papyrus Game.RequestSave); when none is seen within
// 8 s it asks once more. SKSE's kSaveGame message tells when the save is made.

#include "CleanSave.h"

#include "Edit.h"
#include "Logging.h"
#include "Papyrus.h"
#include "RealMenu.h"
#include "Teleport.h"
#include "Util.h"

namespace CleanSave
{
    namespace
    {
        constexpr int     kQueueWaitMax = 600;  // seconds to wait for RaceMenu / its queue
        std::mutex        g_lock;
        bool              g_pending = false;    // the save was asked for, waiting for kSaveGame
        std::uint32_t     g_request = 0;        // counts requests (a timeout only acts on its own)
        std::atomic<bool> g_scheduled{ false };  // a save is on its way: one at a time
        bool              g_retried = false;     // the game refused once, asked again (main thread)

        void SaveWhenFree(int a_tries, int a_queueWait);  // below

        using util::After;  // shared: include/Util.h

        // Main thread: asks the game for a normal save.
        void Ask()
        {
            std::uint32_t request;
            {
                std::lock_guard lock(g_lock);
                g_pending = true;
                request = ++g_request;
            }
            const bool ok = Papyrus::CallStatic("Game", "RequestSave", [](const Papyrus::Variable&) {});
            logger::info("CleanSave: save after Clean Everything requested{}", ok ? "" : " - FAILED");
            After(8000, [request]() {  // no save seen
                {
                    std::lock_guard lock(g_lock);
                    if (g_request != request || !g_pending) {
                        return;
                    }
                    g_pending = false;
                }
                if (!std::exchange(g_retried, true)) {  // once more when the game is free again
                    logger::info("CleanSave: the game made no save within 8 s - asking once more");
                    After(2000, []() { SaveWhenFree(20, 0); });
                    return;
                }
                logger::warn("CleanSave: the game made no save after Clean Everything (asked twice; saving not allowed now?) - save yourself");
                g_scheduled = false;
            });
        }

        // Main thread: the save once nothing holds the game (a_tries left, 1 s apart). While RaceMenu or its queue is open it
        // waits without using tries (a_queueWait seconds so far).
        void SaveWhenFree(int a_tries, int a_queueWait)
        {
            auto       ui = RE::UI::GetSingleton();
            const bool raceMenu = RealMenu::Active() || (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) || !Edit::QueueNames().empty() ||
                                  Edit::OpenPending() || RealMenu::PlayerResetting();
            if (raceMenu && a_queueWait < kQueueWaitMax) {
                After(1000, [a_tries, a_queueWait]() { SaveWhenFree(a_tries, a_queueWait + 1); });
                return;
            }
            if (raceMenu || !ui || ui->GameIsPaused() || Teleport::HiddenCopies() > 0) {  // the resets on hidden copies still run
                if (a_tries > 0) {
                    After(1000, [a_tries, a_queueWait]() { SaveWhenFree(a_tries - 1, a_queueWait); });
                } else {
                    logger::warn("CleanSave: the game stayed busy - no save after Clean Everything, save yourself");
                    g_scheduled = false;
                }
                return;
            }
            Ask();
        }
    }

    void Request()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            if (!g_scheduled.exchange(true)) {
                g_retried = false;
                After(500, []() { SaveWhenFree(600, 0); });  // waits while this mod's window / a menu pauses the game
            }
        });
    }

    void OnGameSaved(const std::string& a_name)
    {
        // Game.RequestSave makes a "Save<n>_..." file: an Autosave / Quicksave is the game's own
        const auto file = PathText(PathOf(a_name).filename());
        if (_strnicmp(file.c_str(), "Autosave", 8) == 0 || _strnicmp(file.c_str(), "Quicksave", 9) == 0) {
            return;
        }
        {
            std::lock_guard lock(g_lock);
            if (!std::exchange(g_pending, false) || a_name.empty()) {
                return;  // a save the user made
            }
        }
        logger::info("CleanSave: save after Clean Everything = {}", file);
        g_retried = false;
        g_scheduled = false;
        Logging::NoteUninstallSaved();
        RE::DebugNotification("ShowRaceMenu NPC: all edits removed and game saved");
    }
}
