// AutoSave - 0.5.40 (user 2026-12-05: edits are only kept for good once the game is saved - each save keeps its own NPC
// looks; picked "after Done only"). Logging page option "Auto Save after Done", off by default (Hotkey::Option::kAutoSave).
// Taken from the 0.5.8-0.5.34 Auto Save (removed in 0.5.35, kept in Source\Old\AutoSave 0.5.8) without its "before"
// backup save:
//  - RealMenu::End calls SessionClosed. Done after an edit on an NPC -> 2 s later, once this mod's Done work is over
//    (RealMenu::Active false, nothing pauses the game, the look's face tint .dds readable; checked every 1 s, 20 s at
//    most) a normal game save (Papyrus Game.RequestSave). Leave or Done with no edit -> no save.
//  - The save is the game's own ("Save<n>_..."): listed under the character, with its picture. SKSE's kSaveGame message
//    gives its file name; this mod keeps the names of its own saves (settings file "ui" autoSaveAfter, the same list as
//    0.5.8's After saves) and deletes its oldest (.ess + .skse) when a 4th is made. Saves made by you are never touched.
//  - A game Autosave / Quicksave is never taken for ours (0.5.18). No save seen within 8 s: a warning, nothing else.
//  - 0.5.9 (user: Plugin Status warnings 'the game stayed busy' x3 + one 'made no save within 8 s', log 2026-12-06): (a) the
//    .dds wait counted SRMNPC_Switch_ / SRMNPC_Undo_ / Clean files (never have a .dds) -> every save waited 10 s first;
//    now own look files only (RealMenu::IsOwnLookFile). (b) the RaceMenu queue opened the next NPC within the 20 s ->
//    gave up; now it waits while RaceMenu / a session is open or the queue still has actors (10 min at most), and makes
//    ONE save for every NPC edited meanwhile. (c) a save the game refused (8 s, none seen) is asked for once more.

// 0.5.11 (user): SaveForUninstall - Uninstall Mod's save after its "Done" (kept as the user's, not in the last-3 list).

#include "AutoSave.h"

#include "Edit.h"
#include "Hotkey.h"
#include "Logging.h"
#include "Papyrus.h"
#include "RealMenu.h"

namespace AutoSave
{
    namespace
    {
        constexpr std::size_t kKeep = 3;
        constexpr const char* kListId = "autoSaveAfter";  // settings "ui" key (0.5.8 name kept: its old saves still count)

        std::mutex        g_lock;
        bool              g_pending = false;      // a save this mod asked for, waiting for kSaveGame
        std::uint32_t     g_request = 0;          // counts requests (a timeout only acts on its own request)
        std::string       g_who;                  // the NPC(s) the save is for (log), main thread
        std::atomic<bool> g_scheduled{ false };   // 0.5.9: a save is on its way (waiting / requested) - one at a time
        bool              g_retried = false;      // 0.5.9: the game refused once, asked again (main thread)
        std::atomic<bool> g_forUninstall{ false };  // 0.5.11: the save on its way is Uninstall Mod's (kept, not in the list)
        constexpr int     kQueueWaitMax = 600;    // 0.5.9: seconds to wait for RaceMenu / its queue (10 min)

        void SaveWhenFree(int a_tries, int a_queueWait);  // below

        // a_fn on the main thread after a_ms.
        void After(int a_ms, std::function<void()> a_fn)
        {
            std::thread([a_ms, fn = std::move(a_fn)]() mutable {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddTask(std::move(fn));
            }).detach();
        }

        // This mod's save names, oldest first ('|' between them in the settings file).
        std::vector<std::string> ReadList()
        {
            std::vector<std::string> out;
            std::stringstream        ss(Hotkey::GetText(kListId));
            for (std::string name; std::getline(ss, name, '|');) {
                if (!name.empty()) {
                    out.push_back(name);
                }
            }
            return out;
        }

        // The game's save folder: My Games\Skyrim Special Edition\ + sLocalSavePath (Saves\ by default; MO2 profile saves too).
        std::filesystem::path SaveFolder()
        {
            auto        dir = logger::log_directory();  // ...\My Games\Skyrim Special Edition\SKSE
            std::string local = "Saves\\";
            if (auto ini = RE::INISettingCollection::GetSingleton()) {
                if (auto s = ini->GetSetting("sLocalSavePath:General"); s && s->GetType() == RE::Setting::Type::kString && s->data.s && *s->data.s) {
                    local = s->data.s;
                }
            }
            return dir ? dir->parent_path() / local : std::filesystem::path();
        }

        // Deletes this mod's save a_name (.ess + its SKSE co-save .skse).
        void DeleteSave(const std::string& a_name)
        {
            const auto folder = SaveFolder();
            if (folder.empty()) {
                return;
            }
            for (const char* ext : { ".ess", ".skse" }) {
                std::error_code ec;
                const auto      file = folder / (a_name + ext);
                if (std::filesystem::remove(file, ec)) {
                    logger::info("AutoSave: old save {} deleted", PathText(file.filename()));
                } else if (ec) {
                    logger::warn("AutoSave: could not delete {} ({})", PathText(file), ec.message());
                }
            }
        }

        // a_name joins the list; beyond kKeep the oldest of this mod's saves are deleted.
        void Remember(const std::string& a_name)
        {
            auto list = ReadList();
            std::erase(list, a_name);
            list.push_back(a_name);
            while (list.size() > kKeep) {
                DeleteSave(list.front());
                list.erase(list.begin());
            }
            std::string text;
            for (const auto& n : list) {
                text += (text.empty() ? "" : "|") + n;
            }
            Hotkey::SetText(kListId, text);
        }

        // Main thread: asks the game for a normal save.
        void RequestSave()
        {
            std::uint32_t request;
            {
                std::lock_guard lock(g_lock);
                g_pending = true;
                request = ++g_request;
            }
            const bool ok = Papyrus::CallStatic("Game", "RequestSave", [](const Papyrus::Variable&) {});
            logger::info("AutoSave: save after Done on {} requested{}", g_who, ok ? "" : " - FAILED");
            After(8000, [request]() {  // no save seen
                {
                    std::lock_guard lock(g_lock);
                    if (g_request != request || !g_pending) {
                        return;
                    }
                    g_pending = false;
                }
                if (!std::exchange(g_retried, true)) {  // 0.5.9: once more when the game is free again
                    logger::info("AutoSave: the game made no save within 8 s - asking once more");
                    After(2000, []() { SaveWhenFree(20, 0); });
                    return;
                }
                logger::warn("AutoSave: the game made no save after Done on {} (asked twice; saving not allowed now?) - save yourself", g_who);
                g_who.clear();
                g_retried = false;
                g_forUninstall = false;  // 0.5.11
                g_scheduled = false;
            });
        }

        // 0.5.12: an own look .jslot whose face tint .dds is not readable yet (skee writes it after Done; MO2 can show it
        // seconds later) - a save now would keep the look without its .dds.
        bool LookFilesPending()
        {
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator("Data/SKSE/Plugins/CharGen/Exported", ec)) {
                const auto name = PathText(entry.path().filename());
                // 0.5.9: own looks only (Switch / Undo / Clean files never have a .dds)
                if (!name.starts_with("SRMNPC_") || entry.path().extension() != ".jslot" || !RealMenu::IsOwnLookFile(name)) {
                    continue;
                }
                std::ifstream dds("Data/Textures/CharGen/Exported/" + PathText(entry.path().stem()) + ".dds", std::ios::binary);
                if (!dds) {
                    return true;
                }
            }
            return false;
        }

        // Main thread: the save once the session's Done work is over (a_tries left, 1 s apart). 0.5.9: while RaceMenu / a
        // session is open or its queue has actors left it waits without using tries (a_queueWait seconds so far).
        void SaveWhenFree(int a_tries, int a_queueWait)
        {
            auto       ui = RE::UI::GetSingleton();
            const bool raceMenu = RealMenu::Active() || (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) || !Edit::QueueNames().empty() ||
                                  Edit::OpenPending();
            if (raceMenu && a_queueWait < kQueueWaitMax) {
                After(1000, [a_tries, a_queueWait]() { SaveWhenFree(a_tries, a_queueWait + 1); });
                return;
            }
            const bool busy = raceMenu || !ui || ui->GameIsPaused() || (a_tries > 10 && !g_forUninstall && LookFilesPending());  // up to 10 s for the look's .dds (0.5.11: not for Uninstall Mod)
            if (busy) {
                if (a_tries > 0) {
                    After(1000, [a_tries, a_queueWait]() { SaveWhenFree(a_tries - 1, a_queueWait); });
                } else {
                    logger::warn("AutoSave: the game stayed busy (menu / RaceMenu work) - no save after Done on {}", g_who);
                    g_who.clear();
                    g_retried = false;
                    g_forUninstall = false;  // 0.5.11
                    g_scheduled = false;
                }
                return;
            }
            RequestSave();
        }
    }

    bool Enabled() { return Hotkey::GetOption(Hotkey::Option::kAutoSave); }

    void SessionClosed(const std::string& a_who, bool a_edited)
    {
        if (!Enabled()) {
            return;
        }
        if (!a_edited) {
            logger::info("AutoSave: RaceMenu on {} closed without a change (Leave / no edit) - no save", a_who);
            return;
        }
        // 0.5.9: one save for every NPC edited before it is made (RaceMenu queue)
        if (g_who.find(a_who) == std::string::npos) {
            g_who += (g_who.empty() ? "" : ", ") + a_who;
        }
        if (!g_scheduled.exchange(true)) {
            g_retried = false;
            After(2000, []() { SaveWhenFree(20, 0); });
        }
    }

    void SaveForUninstall()
    {
        SKSE::GetTaskInterface()->AddTask([]() {
            g_forUninstall = true;
            if (g_who.find("Uninstall Mod") == std::string::npos) {
                g_who += (g_who.empty() ? "" : ", ") + std::string("Uninstall Mod");
            }
            if (!g_scheduled.exchange(true)) {
                g_retried = false;
                After(500, []() { SaveWhenFree(600, 0); });  // waits while this mod's window / a menu pauses the game
            }
        });
    }

    void OnGameSaved(const std::string& a_name)
    {
        // 0.5.18: Game.RequestSave makes a "Save<n>_..." file - an Autosave / Quicksave is the game's, not ours
        const auto file = PathText(std::filesystem::path(a_name).filename());
        if (_strnicmp(file.c_str(), "Autosave", 8) == 0 || _strnicmp(file.c_str(), "Quicksave", 9) == 0) {
            return;
        }
        {
            std::lock_guard lock(g_lock);
            if (!std::exchange(g_pending, false) || a_name.empty()) {
                return;  // a save of yours
            }
        }
        auto name = file;  // file name only, no .ess
        if (name.size() > 4 && _stricmp(name.c_str() + name.size() - 4, ".ess") == 0) {
            name.resize(name.size() - 4);
        }
        logger::info("AutoSave: save after Done on {} = {}", g_who, name);
        g_who.clear();  // 0.5.9: the next Done starts a new save
        g_retried = false;
        g_scheduled = false;
        if (g_forUninstall.exchange(false)) {  // 0.5.11: yours to keep - never deleted by this mod
            Logging::NoteUninstallSaved();
            RE::DebugNotification("ShowRaceMenu NPC: game saved - you can remove the mod now");
            return;
        }
        Remember(name);
        RE::DebugNotification("ShowRaceMenu NPC: game saved (NPC edit kept)");
    }
}
