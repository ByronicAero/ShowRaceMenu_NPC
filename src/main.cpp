// main - ShowRaceMenu NPC's entry point and SKSE message handling.

#include "Addr.h"
#include "AutoSave.h"
#include "Edit.h"
#include "HairPos.h"
#include "Inventory.h"
#include "Hotkey.h"
#include "Logging.h"
#include "Menu.h"
#include "PluginLooks.h"
#include "Probe.h"
#include "RaceSwitch.h"
#include "RealMenu.h"
#include "SkinTrace.h"
#include "Status.h"

namespace
{
    // True if the text converts to the ANSI code page exactly (spdlog opens its file through the ANSI name).
    bool AnsiExact(const std::wstring& a_text)
    {
        if (a_text.empty() || ::GetACP() == CP_UTF8) {
            return true;  // a UTF-8 code page holds every letter
        }
        BOOL lossy = FALSE;
        const int n = ::WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0,
            nullptr, &lossy);
        return n > 0 && !lossy;
    }

    // 0.5.129: the log file name as text spdlog can open. path::string() threw at start when the Documents path has letters
    // the Windows code page can't hold (e.g. a Japanese user name on an English Windows): then the folder's short (8.3)
    // name, which is plain letters; empty = no log file (the plugin still runs).
    std::string LogFileText(const std::filesystem::path& a_file)
    {
        if (AnsiExact(a_file.native())) {
            return PathText(a_file);
        }
        wchar_t     shortDir[MAX_PATH]{};
        const DWORD n = ::GetShortPathNameW(a_file.parent_path().c_str(), shortDir, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            const auto file = std::filesystem::path(shortDir) / a_file.filename();
            if (AnsiExact(file.native())) {
                return PathText(file);
            }
        }
        return {};
    }

    // Opens Documents/My Games/Skyrim Special Edition/SKSE/ShowRaceMenuNPC.log (new file each launch; 0.4.86: the last
    // launch's log is kept as ShowRaceMenuNPC.old.log - a bad save's game run can be read after the next start).
    void SetupLog()
    {
        auto dir = logger::log_directory();
        if (!dir) {
            return;
        }
        // CommonLib's game-name lookup returns "Skyrim.INI" on some runtimes (1.6.1170), so pin the folder.
        auto skseDir = dir->parent_path().parent_path() / "Skyrim Special Edition" / "SKSE";
        std::error_code ec;
        std::filesystem::create_directories(skseDir, ec);
        if (std::filesystem::exists(skseDir / "ShowRaceMenuNPC.log", ec)) {
            std::filesystem::remove(skseDir / "ShowRaceMenuNPC.old.log", ec);
            std::filesystem::rename(skseDir / "ShowRaceMenuNPC.log", skseDir / "ShowRaceMenuNPC.old.log", ec);
        }
        std::vector<spdlog::sink_ptr> sinks;
        if (const auto file = LogFileText(skseDir / "ShowRaceMenuNPC.log"); !file.empty()) {
            try {
                sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(file, true));
            } catch (const std::exception&) {  // file can't be opened: run without a log file
            }
        }
        // 0.4.169: warnings / errors also go to the Logging page's "Plugin status" list (Status)
        sinks.push_back(Status::Sink());
        auto log = std::make_shared<spdlog::logger>("global", sinks.begin(), sinks.end());
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        log->set_pattern("[%H:%M:%S.%e] [%l] %v");
        spdlog::set_default_logger(std::move(log));
    }

    // kPostLoad = SMF page (every plugin is loaded then) + hotkey reader, kDataLoaded = events + hooks, load / new game = HairPos reset.
    // 0.4.86: save / after load = the player's skin line (SkinTrace).
    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        switch (a_message->type) {
        case SKSE::MessagingInterface::kPostLoad:
            SafeStep("Menu::Register", [] { Menu::Register(); });
            SafeStep("Hotkey::Start", [] { Hotkey::Start(); });
            SafeStep("RealMenu::InstallMorphListHook", [] { RealMenu::InstallMorphListHook(); });  // 0.5.81: before skee's LoadMods (kDataLoaded)
            break;
        case SKSE::MessagingInterface::kPostPostLoad:
            SafeStep("RaceSwitch::InitErin", [] { RaceSwitch::InitErin(); });  // 0.4.132: the Erin race registered its listener at kPostLoad
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            SafeStep("Status::ScanAddons", [] { Status::ScanAddons(); });  // 0.4.233: unknown RaceMenu add-on DLLs -> Plugin status warnings
            SafeStep("Edit::Install", [] { Edit::Install(); });
            SafeStep("Probe::Install", [] { Probe::Install(); });
            SafeStep("RealMenu::Install", [] { RealMenu::Install(); });
            SafeStep("RealMenu::FillMissingMorphs", [] { RealMenu::FillMissingMorphs(); });  // 0.5.33: face sliders on replacer head parts without their .tri
            SafeStep("RealMenu::FillMissingMeshes", [] { RealMenu::FillMissingMeshes(); });  // 0.5.17: head parts whose mesh is not installed (Chooey's Eudora)
            SafeStep("Inventory::Install", [] { Inventory::Install(); });  // 0.4.279: after RealMenu::Install (its trampoline)
            SafeStep("RaceSwitch::Install", [] { RaceSwitch::Install(); });  // 0.4.119: each race + sex keeps its look while RaceMenu is open
            SafeStep("RaceSwitch::DeleteLeftoverFiles", [] { RaceSwitch::DeleteLeftoverFiles(); });  // 0.5.11: temporary looks a game closed with RaceMenu open left behind
            SafeStep("SkinTrace::Install", [] { SkinTrace::Install(); });  // 0.4.85: skin data log (her 3D loads after a session)
            SafeStep("HairPos::Install", [] { HairPos::Install(); });
            SafeStep("Logging::Install", [] { Logging::Install(); });  // 0.4.91: scan on entering a cell
            SafeStep("PluginLooks::Start", [] { PluginLooks::Start(); });  // 0.5.102: NPC Addon column (background read)
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            SafeStep("HairPos::Reset", [] { HairPos::Reset(); });
            SafeStep("RealMenu::OwnLooksGameLoading", [] { RealMenu::OwnLooksGameLoading(); });  // 0.4.98
            break;
        case SKSE::MessagingInterface::kNewGame:
            SafeStep("HairPos::Reset", [] { HairPos::Reset(); });
            SafeStep("RealMenu::OwnLooksGameLoading", [] { RealMenu::OwnLooksGameLoading(); });  // 0.4.98
            SafeStep("RaceSwitch::NewGame", [] { RaceSwitch::NewGame(); });  // 0.4.227: option 'Keep Modified NPC into a New Save'
            break;
        case SKSE::MessagingInterface::kSaveGame:
            SafeStep("RealMenu::GuardTintTypes", [&] { RealMenu::GuardTintTypes("game saving"); });  // 0.4.89: before the save is written (pale face after load)
            SafeStep("SkinTrace::LogPlayer", [&] { SkinTrace::LogPlayer("game saving"); });  // 0.4.86: what this save keeps of her colours
            if (a_message->data && a_message->dataLen) {  // 0.5.40: Auto Save's own saves (the save's file name)
                const auto* name = static_cast<const char*>(a_message->data);
                SafeStep("AutoSave::OnGameSaved", [&] { AutoSave::OnGameSaved(std::string(name, strnlen(name, a_message->dataLen))); });
            }
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            // 0.4.90: what the save brought. 0.5.61 (crash 2026-12-10 14:03:48 in this line's face-tint read): no 3D read here -
            // the player's face material still holds the previous game's freed tint texture
            SafeStep("SkinTrace::LogPlayer", [&] { SkinTrace::LogPlayer("at load (before RaceMenu's reload)", false); });
            SafeStep("RealMenu::GuardTintTypes", [&] { RealMenu::GuardTintTypes("at load"); });  // 0.4.90: before RaceMenu.psc's OnGameReload -> LoadDefaults, if it runs later
            SafeStep("SkinTrace::PlayerAfterLoad", [] { SkinTrace::PlayerAfterLoad(); });  // 0.4.86
            SafeStep("Logging::RescanSoon", [&] { Logging::RescanSoon(2000); });  // 0.4.91: Logging page lists for this save
            SafeStep("RealMenu::OwnLooksAfterLoad", [] { RealMenu::OwnLooksAfterLoad(); });  // 0.4.189: own looks the 3D-loaded event missed
            SafeStep("HairPos::AfterLoad", [] { HairPos::AfterLoad(); });  // 0.5.59: a save made while Hair Positioner was on an NPC -> the player's values back
            SafeStep("RealMenu::RescueOldSaveRaces", [] {  // 0.4.172: a save from before 0.4.171 - followers' race back to their preset's
                if (RaceSwitch::LoadedOldSave()) {
                    RealMenu::RescueOldSaveRaces();
                }
            });
            break;
        default:
            break;
        }
    }
}

// Entry point: SKSE calls this when ShowRaceMenuNPC.dll loads; the rest waits for SKSE's messages.
SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);
    SetupLog();
    logger::info("ShowRaceMenu NPC {} loading", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string("."sv));
    Addr::Init();  // 0.4.169: game addresses for this build (1.6.1170 as written, other 1.6 builds via the Address Library)
    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
        logger::error("Could not register SKSE message listener");
        return false;
    }
    SafeStep("RaceSwitch::InstallSave", [] { RaceSwitch::InstallSave(); });  // 0.4.130: co-save (preset files; 0.5.14 no race / sex looks)
    SafeStep("RealMenu::CopyBsaMorphInis", [] { RealMenu::CopyBsaMorphInis(); });  // 0.5.78 / 0.5.81: BSA-only morph lists -> Meshes\ShowRaceMenuNPC\morphs.ini before skee reads them
    return true;
}
