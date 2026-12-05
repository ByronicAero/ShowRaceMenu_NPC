// AutoSave - 0.5.8 (user: "Auto Save with a backup system, in case something messes up"; picked: game saves, keep 3).
// Logging page option "Auto Save (backup saves)", off by default (Hotkey::Option::kAutoSave):
//  - Before: called where this mod opens RaceMenu (RealMenu::Open on an NPC; the Show RaceMenu hotkey / Open RaceMenu on
//    yourself) - a game save, then the menu opens once the save started (+1 s; 8 s at most).
//  - After: RaceMenu closed after such a Before -> once this mod's Done work is over (RealMenu::Active false, nothing
//    pauses the game; checked every 1 s, 20 s at most) another game save.
//  - 0.5.9 (user screenshots: the 0.5.8 saves 'SRMNPC_Before_1' were only under Show All Saves and had no picture): the
//    save is the game's own (Papyrus Game.RequestSave): its usual name Save<n>_<character id>_..., so the Load menu
//    lists it under the character, with its picture. SKSE's kSaveGame message gives the file name; this mod keeps the
//    names of its own Before / After saves (settings file "ui" autoSaveBefore / autoSaveAfter) and deletes its own
//    oldest one (.ess + .skse) when a 4th is made - the last 3 of each are kept. Saves made by you are never touched.
//    A notification says which backup was made. RaceMenu opened another way (console showracemenu) gets none.

#include "AutoSave.h"

#include "Hotkey.h"
#include "Papyrus.h"
#include "RealMenu.h"

namespace AutoSave
{
    namespace
    {
        constexpr std::size_t kKeep = 3;

        enum class Kind
        {
            kNone,
            kBefore,
            kAfter
        };

        std::mutex             g_lock;
        Kind                   g_pending = Kind::kNone;  // the save this mod asked for and waits to see (kSaveGame)
        std::function<void()>  g_then;                   // Before: opens RaceMenu once its save started
        std::uint32_t          g_request = 0;            // counts requests (a timeout only acts on its own request)
        std::atomic<bool>      g_afterDue{ false };      // a Before was made: the After save is due when RaceMenu closes

        // a_fn on the main thread after a_ms.
        void After(int a_ms, std::function<void()> a_fn)
        {
            std::thread([a_ms, fn = std::move(a_fn)]() mutable {
                std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
                SKSE::GetTaskInterface()->AddTask(std::move(fn));
            }).detach();
        }

        // The settings key for a_kind's list of save names.
        const char* ListId(Kind a_kind) { return a_kind == Kind::kBefore ? "autoSaveBefore" : "autoSaveAfter"; }

        // a_kind's save names, oldest first ('|' between them in the settings file).
        std::vector<std::string> ReadList(Kind a_kind)
        {
            std::vector<std::string> out;
            std::stringstream        ss(Hotkey::GetText(ListId(a_kind)));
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
                    logger::info("AutoSave: old backup {} deleted", file.filename().string());
                } else if (ec) {
                    logger::warn("AutoSave: could not delete {} ({})", file.string(), ec.message());
                }
            }
        }

        // a_name joins a_kind's list; beyond kKeep the oldest of this mod's saves are deleted.
        void Remember(Kind a_kind, const std::string& a_name)
        {
            auto list = ReadList(a_kind);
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
            Hotkey::SetText(ListId(a_kind), text);
        }

        // Main thread: asks the game for a normal save; a_then (main thread) runs once it started (or after 8 s).
        void RequestSave(Kind a_kind, std::function<void()> a_then)
        {
            std::uint32_t request;
            {
                std::lock_guard lock(g_lock);
                g_pending = a_kind;
                g_then = std::move(a_then);
                request = ++g_request;
            }
            const bool ok = Papyrus::CallStatic("Game", "RequestSave", [](const Papyrus::Variable&) {});
            logger::info("AutoSave: {} save requested{}", a_kind == Kind::kBefore ? "backup (before RaceMenu)" : "after RaceMenu", ok ? "" : " - FAILED");
            After(8000, [request]() {  // no save seen: give up waiting
                std::function<void()> then;
                {
                    std::lock_guard lock(g_lock);
                    if (g_request != request || g_pending == Kind::kNone) {
                        return;
                    }
                    g_pending = Kind::kNone;
                    then = std::move(g_then);
                }
                logger::warn("AutoSave: the game made no save within 8 s (saving not allowed now?) - going on without it");
                if (then) {
                    then();
                }
            });
        }

        // Main thread: the After save once the session's work is over (a_tries left, 1 s apart).
        void SaveAfterWhenFree(int a_tries)
        {
            auto       ui = RE::UI::GetSingleton();
            const bool busy = RealMenu::Active() || !ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
            if (busy) {
                if (a_tries > 0) {
                    After(1000, [a_tries]() { SaveAfterWhenFree(a_tries - 1); });
                } else {
                    logger::warn("AutoSave: the game stayed busy (menu / RaceMenu work) - no save after RaceMenu");
                }
                return;
            }
            RequestSave(Kind::kAfter, nullptr);
        }

        // RaceMenu closed: the After save of a session Before started.
        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && !a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME && g_afterDue.exchange(false)) {
                    After(2000, []() { SaveAfterWhenFree(20); });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MenuSink g_sink;
    }

    bool Enabled() { return Hotkey::GetOption(Hotkey::Option::kAutoSave); }

    void Before(const std::string& a_who, std::function<void()> a_then)
    {
        if (!Enabled()) {
            a_then();
            return;
        }
        logger::info("AutoSave: backup before RaceMenu on {}", a_who);
        g_afterDue = true;
        RequestSave(Kind::kBefore, std::move(a_then));
    }

    void OnGameSaved(const std::string& a_name)
    {
        Kind                  kind;
        std::function<void()> then;
        {
            std::lock_guard lock(g_lock);
            kind = std::exchange(g_pending, Kind::kNone);
            then = std::move(g_then);
            g_then = nullptr;
        }
        if (kind == Kind::kNone || a_name.empty()) {
            return;  // a save of yours
        }
        auto name = std::filesystem::path(a_name).filename().string();  // file name only, no .ess
        if (name.size() > 4 && _stricmp(name.c_str() + name.size() - 4, ".ess") == 0) {
            name.resize(name.size() - 4);
        }
        logger::info("AutoSave: {} save = {}", kind == Kind::kBefore ? "backup (before RaceMenu)" : "after RaceMenu", name);
        Remember(kind, name);
        RE::DebugNotification(kind == Kind::kBefore ? "ShowRaceMenu NPC: backup save made (before RaceMenu)" :
                                                      "ShowRaceMenu NPC: save made (after RaceMenu)");
        if (then) {
            After(1000, std::move(then));
        }
    }

    void Install()
    {
        if (auto ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_sink);
        }
    }
}
