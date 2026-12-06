// main - ShowRaceMenu NPC's entry point and SKSE message handling.

#include "Addr.h"
#include "AutoSave.h"
#include "Edit.h"
#include "HairPos.h"
#include "Inventory.h"
#include "Hotkey.h"
#include "Logging.h"
#include "Menu.h"
#include "Probe.h"
#include "RaceSwitch.h"
#include "RealMenu.h"
#include "SkinTrace.h"
#include "Status.h"

namespace
{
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
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>((skseDir / "ShowRaceMenuNPC.log").string(), true);
        // 0.4.169: warnings / errors also go to the Logging page's "Plugin status" list (Status)
        auto log = std::make_shared<spdlog::logger>("global", spdlog::sinks_init_list{ std::move(sink), Status::Sink() });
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
            Menu::Register();
            Hotkey::Start();
            break;
        case SKSE::MessagingInterface::kPostPostLoad:
            RaceSwitch::InitErin();  // 0.4.132: the Erin race registered its listener at kPostLoad
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            Status::ScanAddons();  // 0.4.233: unknown RaceMenu add-on DLLs -> Plugin status warnings
            Edit::Install();
            Probe::Install();
            RealMenu::Install();
            RealMenu::FillMissingMorphs();  // 0.5.33: face sliders on replacer head parts without their .tri
            Inventory::Install();  // 0.4.279: after RealMenu::Install (its trampoline)
            RaceSwitch::Install();  // 0.4.119: each race + sex keeps its look while RaceMenu is open
            SkinTrace::Install();  // 0.4.85: skin data log (her 3D loads after a session)
            HairPos::Install();
            Logging::Install();  // 0.4.91: scan on entering a cell
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            HairPos::Reset();
            RealMenu::OwnLooksGameLoading();  // 0.4.98
            break;
        case SKSE::MessagingInterface::kNewGame:
            HairPos::Reset();
            RealMenu::OwnLooksGameLoading();  // 0.4.98
            RaceSwitch::NewGame();  // 0.4.227: option 'Keep Modified NPC into a New Save'
            break;
        case SKSE::MessagingInterface::kSaveGame:
            RealMenu::GuardTintTypes("game saving");  // 0.4.89: before the save is written (pale face after load)
            SkinTrace::LogPlayer("game saving");  // 0.4.86: what this save keeps of her colours
            if (a_message->data && a_message->dataLen) {  // 0.5.40: Auto Save's own saves (the save's file name)
                const auto* name = static_cast<const char*>(a_message->data);
                AutoSave::OnGameSaved(std::string(name, strnlen(name, a_message->dataLen)));
            }
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            SkinTrace::LogPlayer("at load (before RaceMenu's reload)");  // 0.4.90: what the save brought
            RealMenu::GuardTintTypes("at load");  // 0.4.90: before RaceMenu.psc's OnGameReload -> LoadDefaults, if it runs later
            SkinTrace::PlayerAfterLoad();  // 0.4.86
            Logging::RescanSoon(2000);  // 0.4.91: Logging page lists for this save
            RealMenu::OwnLooksAfterLoad();  // 0.4.189: own looks the 3D-loaded event missed
            if (RaceSwitch::LoadedOldSave()) {
                RealMenu::RescueOldSaveRaces();  // 0.4.172: a save from before 0.4.171 - followers' race back to their preset's
            }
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
    RaceSwitch::InstallSave();  // 0.4.130: kept race / sex looks in the co-save
    return true;
}
