// Status - 0.4.169 (user: show which parts of the mod are switched off, so users can see and report it): an spdlog
// sink next to the log file keeps every warning / error the plugin logs in memory, one row per distinct text (with a
// count and the time of the first one). The Logging page shows them under "Plugin status". Nothing is written anywhere.
// Mods(): the mods this plugin has its own handling for and whether each is installed (same page).
// 0.4.233: ScanAddons - loaded SKSE DLLs that use RaceSexMenu and are not handled here are warned about.

#include "Status.h"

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

        std::mutex               g_addonLock;   // 0.4.233
        std::vector<std::string> g_addons;      // unknown RaceMenu add-on DLLs (file names)

        // 0.4.233: DLLs that use RaceSexMenu and are handled (or checked and not needed for NPCs), lower case.
        constexpr std::array<std::string_view, 9> kKnownAddons{ "skee64.dll", "showracemenunpc.dll", "muerinrace.dll",
            "fuck-race.dll", "fuck.dll", "hairpositioner.dll", "lazyfollowersng.dll",
            "showracemenu-ng.dll",  // player-only race change fixes (skills / level), not needed for NPCs (handoff 2026-11-20)
            "skeecosaveloadcrashfix.dll" };

        // Lower case copy.
        std::string Lower(std::string a_text)
        {
            for (auto& c : a_text) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return a_text;
        }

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
                // 0.5.60 (user: Dynamic Helmet Hair flagged - it only watches the menu close to re-check the player's hair): a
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
            { { "RaceMenu (skee64)", "the menu itself: presets, overlays, body sliders, transforms (0.4.20 only)" }, L"skee64.dll", nullptr },
            { { "UBE 2.0", "UBE face texture set on race changes / resets (no white face)" }, nullptr, "UBE_AllRace.esp" },
            { { "ErinRace", "Erin skin / eyes on a switch to Erin, Erin runtime head parts" }, L"MuErinRace.dll", nullptr },
            { { "High Poly Head", "head part swaps (old mesh off), preset head parts" }, nullptr, "High Poly Head.esm" },
            { { "Lazy Followers NG", "her preset is saved / reset (Reset Lazy Follower)" }, L"LazyFollowersNG.dll", nullptr },
            { { "Mu Skeleton Editor", "MUSE bone keys taken off / put back on race changes" }, L"MuSkeletonEditor.dll", nullptr },
            // 0.5.38 (user 2026-12-05): Hair Positioner hidden here until its author allows the patched script (HairPos.cpp still runs)
            { { "RaceMenu Enhancer + FLICK", "camera and idle buttons on the NPC" }, L"FUCK.dll", nullptr },
            // 0.5.30 (user: point 3): any patcher works (its changes are adopted); SkyPatcher is named here because it is the common one
            { { "SkyPatcher", "NPC looks it patches (at data load, after a save load, on actor load) count as the NPC's original look" }, L"SkyPatcher.dll", nullptr },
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
