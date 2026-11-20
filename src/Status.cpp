// Status - 0.4.169 (user: show which parts of the mod are switched off, so users can see and report it): an spdlog
// sink next to the log file keeps every warning / error the plugin logs in memory, one row per distinct text (with a
// count and the time of the first one). The Logging page shows them under "Plugin status". Nothing is written anywhere.
// Mods(): the mods this plugin has its own handling for and whether each is installed (same page).

#include "Status.h"

#include <spdlog/sinks/base_sink.h>

#include <Windows.h>

namespace Status
{
    namespace
    {
        constexpr std::size_t kMaxRows = 200;  // a runaway warning can't grow the list without end

        std::mutex       g_lock;
        std::vector<Row> g_rows;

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
            { { "Hair Positioner", "edits the NPC (patch), lashes follow eye sliders" }, L"HairPositioner.dll", nullptr },
            { { "RaceMenu Enhancer + FLICK", "camera and idle buttons on the NPC" }, L"FUCK.dll", nullptr },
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
