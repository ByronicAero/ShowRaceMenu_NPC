// Status - 0.4.169 (user: show which parts of the mod are switched off, so users can see and report it): an spdlog
// sink next to the log file keeps every warning / error the plugin logs in memory, one row per distinct text (with a
// count and the time of the first one). The Logging page shows them under "Plugin status". Nothing is written anywhere.
// Mods(): the mods this plugin has its own handling for and whether each is installed (same page).

#include "Status.h"

#include "SkseLog.h"

#include <spdlog/sinks/base_sink.h>

#include <Windows.h>

#include <TlHelp32.h>

namespace Status
{
    namespace
    {
        constexpr std::size_t kMaxRows = 200;  // a runaway warning can't grow the list without end

        std::mutex       g_lock;
        std::vector<Row> g_rows;

        std::mutex               g_addonLock;
        std::vector<std::string> g_addons;      // unknown RaceMenu add-on DLLs (file names)

        // DLLs that use RaceSexMenu and are handled (or checked and not needed for NPCs), lower case.
        constexpr std::array<std::string_view, 11> kKnownAddons{ "skee64.dll", "showracemenunpc.dll", "muerinrace.dll",
            "fuck-race.dll", "fuck.dll", "hairpositioner.dll", "lazyfollowersng.dll",
            "showracemenu-ng.dll",  // player-only race change fixes (skills / level), not needed for NPCs (handoff 2026-11-20)
            "skeecosaveloadcrashfix.dll",
            "lifecast.dll",  // paused during an NPC session (AddOns.cpp)
            "mudynamicnormalmap.dll" };  // makes its maps per actor; its face map is kept (RealMenu.cpp DynamicNormalOf)

        using util::Lower;  // shared: include/Util.h

        // The sink: warnings and errors only.
        class WarningSink : public spdlog::sinks::base_sink<std::mutex>
        {
        protected:
            void sink_it_(const spdlog::details::log_msg& a_msg) override
            {
                if (a_msg.level < spdlog::level::warn) {
                    return;
                }
                std::string text(a_msg.payload.data(), a_msg.payload.size());
                const auto  tt = std::chrono::system_clock::to_time_t(a_msg.time);
                std::tm     tm{};
                localtime_s(&tm, &tt);
                const auto      when = std::format("{:02}:{:02}:{:02}", tm.tm_hour, tm.tm_min, tm.tm_sec);
                std::lock_guard lock(g_lock);
                for (auto& row : g_rows) {
                    if (row.text == text) {
                        ++row.count;
                        return;
                    }
                }
                if (g_rows.size() < kMaxRows) {
                    g_rows.push_back({ std::move(text), when, a_msg.level >= spdlog::level::err, 1 });
                }
            }
            void flush_() override {}
        };
    }

    std::shared_ptr<spdlog::sinks::sink> Sink()
    {
        static auto sink = std::make_shared<WarningSink>();
        return sink;
    }

    std::vector<Row> Rows()
    {
        std::lock_guard lock(g_lock);
        return g_rows;
    }

    std::size_t Clear(std::string_view a_part)
    {
        std::lock_guard lock(g_lock);
        return std::erase_if(g_rows, [a_part](const Row& a_row) { return a_row.text.find(a_part) != std::string::npos; });
    }

    void ScanAddons()
    {
        std::thread([]() {
            std::vector<std::string> found;
            int                      checked = 0;
            const auto               snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
            if (snap == INVALID_HANDLE_VALUE) {
                logger::info("Status: RaceMenu add-on check skipped (no module list)");
                return;
            }
            MODULEENTRY32W entry{};
            entry.dwSize = sizeof(entry);
            for (BOOL ok = Module32FirstW(snap, &entry); ok; ok = Module32NextW(snap, &entry)) {
                const std::filesystem::path path(entry.szExePath);
                const auto                  folder = Lower(PathText(path.parent_path()));
                if (!folder.ends_with("skse\\plugins")) {
                    continue;  // only SKSE plugins (MO2: the real mod folder ends the same way)
                }
                const auto name = Lower(PathText(path.filename()));
                ++checked;
                if (std::ranges::find(kKnownAddons, name) != kKnownAddons.end()) {
                    continue;
                }
                std::ifstream in(path, std::ios::binary);
                const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (bytes.find("RaceSexMenu") == std::string::npos) {
                    continue;
                }
                // a
                // real RaceMenu add-on also talks to RaceMenu itself - its movie (RSM_ callbacks), CharGen presets or skee's
                // interfaces (NiOverride / BodyMorph / SKEE); a DLL that only names the menu is not one (no false alarm)
                constexpr std::array<std::string_view, 5> kRaceMenuUse{ "RSM_", "CharGen", "NiOverride", "BodyMorph", "SKEE" };
                if (std::ranges::none_of(kRaceMenuUse, [&](std::string_view a_mark) { return bytes.find(a_mark) != std::string::npos; })) {
                    continue;
                }
                found.push_back(PathText(path.filename()));
                logger::warn("Status: {} works with RaceMenu itself and this plugin has no handling for it - with RaceMenu open on an NPC it may change you instead of it (tell the ShowRaceMenu NPC author)",
                    PathText(path.filename()));
            }
            CloseHandle(snap);
            logger::info("Status: RaceMenu add-on check - {} SKSE plugin(s) looked at, {} unknown one(s) using RaceMenu", checked, found.size());
            std::lock_guard lock(g_addonLock);
            g_addons = std::move(found);
        }).detach();
    }

    void ExplainSilentRaceMenu()
    {
        // skse64.log sits next to this plugin's own log (main.cpp SetupLog pins the same folder)
        const auto dir = logger::log_directory();
        if (!dir) {
            return;
        }
        const auto     file = dir->parent_path().parent_path() / "Skyrim Special Edition" / "SKSE" / "skse64.log";
        std::ifstream  in(file);
        const auto     r = ReadSkseStart(in);
        const char*    who = "RaceMenu (skee64.dll) didn't answer, so its parts of this mod are off";
        if (!in.is_open() || !r.readable) {
            logger::warn("{} - skse64.log (My Games\\Skyrim Special Edition\\SKSE) could not be read to tell why", who);  // no full path: it holds the Windows user name
        } else if (!r.skeeListed) {
            logger::warn("{}: skse64.log doesn't list skee64.dll - is RaceMenu installed and enabled?", who);
        } else if (!r.skeeLoaded) {
            logger::warn("{}: SKSE didn't load it - skse64.log says '{}'. Install the RaceMenu made for this Skyrim version.", who, r.skeeLine);
        } else if (!r.skeeGotStart && !r.stoppedAt.empty()) {
            logger::warn("{}: SKSE's start-up message stopped at {} and never reached RaceMenu. Update or remove {}, or set "
                         "bEnableEarlyRegistration=1 under [Features] in skee64.ini, then restart the game.",
                who, r.stoppedAt, r.stoppedAt);
        } else {
            logger::warn("{}: skse64.log shows RaceMenu loaded and started - reason unknown. Please send ShowRaceMenuNPC.log and skse64.log.", who);
        }
    }

    bool EnhancerSwitchesRace()
    {
        static std::chrono::steady_clock::time_point next{};
        static bool                                  now = false;
        const auto                                   time = std::chrono::steady_clock::now();
        if (time < next) {
            return now;
        }
        next = time + std::chrono::seconds(1);
        // Without ShowRaceMenu NG it offers the switch only in a new game's character creation
        static const bool installed = GetModuleHandleW(L"FUCK-RACE.dll") && GetModuleHandleW(L"ShowRaceMenu-NG.dll");
        if (!installed) {
            return now;
        }
        // The first file that has the key counts. It writes only what differs from its defaults, and all three are on there.
        const auto on = [](std::initializer_list<const char*> a_files, const char* a_section, const char* a_key) {
            for (const auto* file : a_files) {
                std::ifstream     in(file, std::ios::binary);
                const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (const auto value = util::IniSwitch(text, a_section, a_key)) {
                    return *value;
                }
            }
            return true;
        };
        const auto widget = [&](const char* a_key) {
            return on({ "Data/FUCKs/FUCK-RACE/settings_user.ini", "Data/FUCKs/FUCK-RACE/settings.ini" }, "Widget", a_key);
        };
        const bool was = now;
        now = widget("ReplacePresets") && widget("MatchRaceSex") && on({ "Data/SKSE/Plugins/ShowRaceMenu-NG.ini" }, "General", "bEnabled");
        if (now != was) {
            logger::info("Status: RaceMenu Enhancer's own race / sex switch for presets is {}", now ? "on - Auto Correct Apply Preset greyed out" : "off");
        }
        return now;
    }

    std::vector<std::string> UnknownAddons()
    {
        std::lock_guard lock(g_addonLock);
        return g_addons;
    }

    std::vector<Mod> Mods()
    {
        // a DLL (loaded) or a plugin (in the load order); each handling only acts when its mod is there
        struct Check
        {
            Mod            mod;
            const wchar_t* dll;
            const char*    plugin;
        };
        static const Check kChecks[] = {
            { { "RaceMenu (skee64)", "the menu itself: presets, overlays, body sliders and transforms" }, L"skee64.dll", nullptr },
            { { "UBE 2.0", "keeps the UBE face texture right on race changes and resets (no white face)" }, nullptr, "UBE_AllRace.esp" },
            { { "ErinRace", "Erin skin and eyes when switching to Erin, plus Erin head parts" }, L"MuErinRace.dll", nullptr },
            { { "High Poly Head", "head part swaps and preset head parts work with High Poly Head" }, nullptr, "High Poly Head.esm" },
            { { "Lazy Followers NG", "its Lazy Followers preset is saved and reset (Reset NPC)" }, L"LazyFollowersNG.dll", nullptr },
            { { "Mu Skeleton Editor", "MuSE bone settings are taken off and put back on race changes" }, L"MuSkeletonEditor.dll", nullptr },
            { { "Mu Dynamic NormalMap", "its normal maps stay on faces and bodies when you edit an NPC" }, L"MuDynamicNormalMap.dll", nullptr },
            { { "Hair Positioner", "works on the NPC, and moved hair stays in place after loading a save" }, L"HairPositioner.dll", nullptr },
            { { "The New Gentleman", "each NPC keeps its own size and addon, also per race and sex" }, L"TheNewGentleman.dll", nullptr },
            { { "RaceMenu Enhancer + FLICK", "camera and idle buttons work on the NPC" }, L"FUCK.dll", nullptr },
            { { "Lifecast", "stays closed while you edit an NPC (it can only edit you) - you get the normal RaceMenu there" }, L"Lifecast.dll", nullptr },
            // Any patcher works (its changes are adopted); SkyPatcher is named here because it is the common one
            { { "SkyPatcher", "looks SkyPatcher gives NPCs count as their original look" }, L"SkyPatcher.dll", nullptr },
        };
        std::vector<Mod> out;
        auto             data = RE::TESDataHandler::GetSingleton();
        for (const auto& c : kChecks) {
            Mod m = c.mod;
            m.found = c.dll ? GetModuleHandleW(c.dll) != nullptr : (data && data->LookupModByName(c.plugin) != nullptr);
            out.push_back(m);
        }
        return out;
    }
}
