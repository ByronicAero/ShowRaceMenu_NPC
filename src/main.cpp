// main - ShowRaceMenu NPC's entry point and SKSE message handling.

#include "Addr.h"
#include "CleanSave.h"
#include "Edit.h"
#include "FaceShading.h"
#include "HairPos.h"
#include "JointFix.h"
#include "MoveCheck.h"
#include "Inventory.h"
#include "Hotkey.h"
#include "Logging.h"
#include "LookGuard.h"
#include "RaceMenuOverlayOptions.h"
#include "Menu.h"
#include "LookPack.h"
#include "PluginLooks.h"
#include "Probe.h"
#include "RaceList.h"
#include "RaceSwitch.h"
#include "RealMenu.h"
#include "Skee.h"
#include "SkinTrace.h"
#include "Status.h"

namespace
{
    // The log file name as text spdlog can open. path::string() threw at start when the Documents path has letters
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
        // Warnings / errors also go to the Logging page's "Plugin status" list (Status)
        sinks.push_back(Status::Sink());
        auto log = std::make_shared<spdlog::logger>("global", sinks.begin(), sinks.end());
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        log->set_pattern("[%H:%M:%S.%e] [%l] %v");
        spdlog::set_default_logger(std::move(log));
    }

    // kPostLoad = SMF page (every plugin is loaded then) + hotkey reader, kDataLoaded = events + hooks, load / new game = HairPos reset.
    // Save / after load = the player's skin line (SkinTrace).
    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        switch (a_message->type) {
        case SKSE::MessagingInterface::kPostLoad:
            SafeStep("Menu::Register", [] { Menu::Register(); });
            SafeStep("Hotkey::Start", [] { Hotkey::Start(); });
            SafeStep("RaceMenuOverlayOptions::Start", [] { RaceMenuOverlayOptions::Start(); });  // the settings are read, nothing has paints yet
            SafeStep("RealMenu::ListenToLazyFollowers", [] { RealMenu::ListenToLazyFollowers(); });  // it asks for edited looks
            SafeStep("RealMenu::InstallMorphListHook", [] { RealMenu::InstallMorphListHook(); });  // before skee's LoadMods (kDataLoaded)
            SafeStep("Skee::InstallSculptSpeedup", [] { Skee::InstallSculptSpeedup(); });
            SafeStep("Skee::InstallSculptGuard", [] { Skee::InstallSculptGuard(); });
            SafeStep("FaceShading::Install", [] { FaceShading::Install(); });
            break;
        case SKSE::MessagingInterface::kPostPostLoad:
            SafeStep("RaceSwitch::InitErin", [] { RaceSwitch::InitErin(); });  // the Erin race registered its listener at kPostLoad
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            SafeStep("Status::ScanAddons", [] { Status::ScanAddons(); });  // unknown RaceMenu add-on DLLs -> Plugin status warnings
            SafeStep("LookGuard::Startup", [] { LookGuard::Startup(); });  // saved looks a crash interrupted - before any goes on
            SafeStep("Edit::Install", [] { Edit::Install(); });
            SafeStep("Probe::Install", [] { Probe::Install(); });
            SafeStep("RaceList::Install", [] { RaceList::Install(); });
            SafeStep("RealMenu::Install", [] { RealMenu::Install(); });
            SafeStep("RealMenu::FillMissingMorphs", [] { RealMenu::FillMissingMorphs(); });  // face sliders on replacer head parts without their .tri
            SafeStep("RealMenu::FillMissingMeshes", [] { RealMenu::FillMissingMeshes(); });  // head parts whose mesh is not installed (Chooey's Eudora)
            SafeStep("RealMenu::FindPlayerMeshes", [] { RealMenu::FindPlayerMeshes(); });  // a replacer's preset on the player, after a save load
            SafeStep("Inventory::Install", [] { Inventory::Install(); });  // after RealMenu::Install (its trampoline)
            SafeStep("RaceSwitch::Install", [] { RaceSwitch::Install(); });  // each race + sex keeps its look while RaceMenu is open
            SafeStep("RaceSwitch::DeleteLeftoverFiles", [] { RaceSwitch::DeleteLeftoverFiles(); });  // temporary looks a game closed with RaceMenu open left behind
            SafeStep("SkinTrace::Install", [] { SkinTrace::Install(); });  // skin data log (her 3D loads after a session)
            SafeStep("HairPos::Install", [] { HairPos::Install(); });
            SafeStep("MoveCheck::Install", [] { MoveCheck::Install(); });  // a crash of the game as RaceMenu opens on an NPC
            SafeStep("JointFix::Start", [] { JointFix::Start(); });  // a bird race's feet and Mu Joint Fix
            SafeStep("Logging::Install", [] { Logging::Install(); });  // scan on entering a cell
            SafeStep("LookPack::Start", [] { LookPack::Start(); });  // smaller look / mesh files (background)
            SafeStep("PluginLooks::Start", [] { PluginLooks::Start(); });  // NPC Addon column (background read)
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            SafeStep("RaceSwitch::PlayerBonesForget", [] { RaceSwitch::PlayerBonesForget(); });  // the loaded character has its own
            SafeStep("JointFix::GameLoading", [] { JointFix::GameLoading(); });
            SafeStep("LookGuard::GameLoading", [] { LookGuard::GameLoading(Hotkey::SafeModeHeld()); });  // before OwnLooksGameLoading
            SafeStep("HairPos::Reset", [] { HairPos::Reset(); });
            SafeStep("RealMenu::OwnLooksGameLoading", [] { RealMenu::OwnLooksGameLoading(); });
            break;
        case SKSE::MessagingInterface::kNewGame:
            SafeStep("RaceSwitch::PlayerBonesForget", [] { RaceSwitch::PlayerBonesForget(); });
            SafeStep("LookGuard::GameLoading", [] { LookGuard::GameLoading(false); });
            SafeStep("HairPos::Reset", [] { HairPos::Reset(); });
            SafeStep("RealMenu::OwnLooksGameLoading", [] { RealMenu::OwnLooksGameLoading(); });
            SafeStep("RealMenu::GameIsLoaded", [] { RealMenu::GameIsLoaded(); });
            SafeStep("RaceSwitch::NewGame", [] { RaceSwitch::NewGame(); });  // option 'Keep Modified NPC into a New Save'
            break;
        case SKSE::MessagingInterface::kSaveGame:
            SafeStep("RaceSwitch::PlayerBonesBack", [] { RaceSwitch::PlayerBonesBack("game saving"); });  // only while RaceMenu is open on an NPC
            SafeStep("RealMenu::GuardTintTypes", [&] { RealMenu::GuardTintTypes("game saving"); });  // before the save is written (pale face after load)
            SafeStep("RealMenu::LooksOutOfSave", [] { RealMenu::LooksOutOfSave(); });  // nothing of the NPCs' looks in the save
            SafeStep("SkinTrace::LogPlayer", [&] { SkinTrace::LogPlayer("game saving"); });  // what this save keeps of her colours
            if (a_message->data && a_message->dataLen) {  // Clean Everything's save (the save's file name)
                const auto* name = static_cast<const char*>(a_message->data);
                SafeStep("CleanSave::OnGameSaved", [&] { CleanSave::OnGameSaved(std::string(name, strnlen(name, a_message->dataLen))); });
            }
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            if (LookGuard::SafeLoad() && a_message->data) {  // data = the load worked; the message once the game is on screen
                std::thread([]() {
                    std::this_thread::sleep_for(std::chrono::seconds(3));
                    SKSE::GetTaskInterface()->AddTask([]() { RE::DebugNotification("ShowRaceMenu NPC: Forced Safe Mode is on until you load again"); });
                }).detach();
            }
            SafeStep("RealMenu::GameIsLoaded", [] { RealMenu::GameIsLoaded(); });
            // What the save brought. 0.5.61 (crash 2026-12-10 14:03:48 in this line's face-tint read): no 3D read here -
            // the player's face material still holds the previous game's freed tint texture
            SafeStep("SkinTrace::LogPlayer", [&] { SkinTrace::LogPlayer("at load (before RaceMenu's reload)", false); });
            SafeStep("RealMenu::GuardTintTypes", [&] { RealMenu::GuardTintTypes("at load"); });  // before RaceMenu.psc's OnGameReload -> LoadDefaults, if it runs later
            SafeStep("RealMenu::PlayerColoursAtLoad", [] { RealMenu::PlayerColoursAtLoad(); });  // after the guard: it reads the same copy
            SafeStep("SkinTrace::PlayerAfterLoad", [] { SkinTrace::PlayerAfterLoad(); });
            SafeStep("Logging::RescanSoon", [&] { Logging::RescanSoon(2000); });  // Logging page lists for this save
            SafeStep("RealMenu::OwnLooksAfterLoad", [] { RealMenu::OwnLooksAfterLoad(); });  // own looks the 3D-loaded event missed
            SafeStep("RealMenu::PlayerLookAfterLoad", [] { RealMenu::PlayerLookAfterLoad(); });  // a replacer's preset on the player
            SafeStep("HairPos::AfterLoad", [] { HairPos::AfterLoad(); });  // a save made while Hair Positioner was on an NPC -> the player's values back
            SafeStep("RealMenu::CleanOlderSave", [] { RealMenu::CleanOlderSave(); });  // edits a save of the normal version has in it
            SafeStep("RealMenu::RescueOldSaveRaces", [] { RealMenu::RescueOldSaveRaces(); });  // followers' race as their preset has it now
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
    Addr::Init();  // game addresses for this build (1.6.1170 as written, other 1.6 builds via the Address Library)
    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
        logger::error("Could not register SKSE message listener");
        return false;
    }
    SafeStep("RaceSwitch::InstallSave", [] { RaceSwitch::InstallSave(); });  // co-save (preset files; 0.5.14 no race / sex looks)
    SafeStep("RealMenu::ReserveMeshFiles", [] { RealMenu::ReserveMeshFiles(); });
    SafeStep("RealMenu::CopyBsaMorphInis", [] { RealMenu::CopyBsaMorphInis(); });  // BSA-only morph lists -> Meshes\ShowRaceMenuNPC\morphs.ini before skee reads them
    return true;
}
