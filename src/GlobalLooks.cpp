// GlobalLooks - the Full Global version (see GlobalLooks.h; what is used of a save: GlobalLooksCore.h).

#include "GlobalLooks.h"

#include "GlobalLooksCore.h"

namespace GlobalLooks
{
    namespace
    {
        constexpr const char* kResetsFile = "Data/SKSE/Plugins/ShowRaceMenuNPC/ResetNPCs.txt";  // one "_<plugin>_<id>" per line

        std::mutex            g_lock;
        bool                  g_read = false;
        std::set<std::string> g_resets;  // lower case
        bool                  g_older = false;
        std::set<std::string> g_other;   // looks the running game was not saved with

        // The list of resets, read once. Caller holds g_lock.
        std::set<std::string>& Resets()
        {
            if (!g_read) {
                g_read = true;
                std::ifstream in(kResetsFile);
                for (std::string line; std::getline(in, line);) {
                    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
                        line.pop_back();
                    }
                    if (LookFiles::HasOwnSuffix(line)) {
                        g_resets.insert(util::Lower(line));
                    }
                }
            }
            return g_resets;
        }

        // Writes the list (no file when it is empty). Caller holds g_lock.
        void Write()
        {
            std::error_code ec;
            if (g_resets.empty()) {
                std::filesystem::remove(kResetsFile, ec);
                return;
            }
            std::filesystem::create_directories(std::filesystem::path(kResetsFile).parent_path(), ec);
            std::ofstream out(kResetsFile, std::ios::trunc);
            for (const auto& owner : g_resets) {
                out << owner << '\n';
            }
            if (!out) {
                logger::warn("GlobalLooks: {} could not be written - a reset NPC can get its edited look back from an older save", kResetsFile);
            }
        }

        // The looks on the drive now.
        std::vector<DriveLook> OnDrive()
        {
            std::vector<DriveLook> out;
            for (const auto& name : LookFiles::Names()) {
                std::ifstream   in(LookFiles::Jslot(name), std::ios::binary);
                DriveLook       look{ name, std::string(std::istreambuf_iterator<char>(in), {}), false };
                std::error_code ec;
                look.complete = look.text.find("\"headParts\"") != std::string::npos && std::filesystem::exists(LookFiles::Dds(name), ec);
                out.push_back(std::move(look));
            }
            return out;
        }
    }

    bool On() { return true; }

    void NoteReset(const std::string& a_owner)
    {
        if (a_owner.empty() || !On()) {
            return;
        }
        std::lock_guard lock(g_lock);
        if (Resets().insert(util::Lower(a_owner)).second) {
            Write();
            logger::info("GlobalLooks: {} was reset - counts in every save", a_owner);
        }
    }

    void NoteDone(const std::string& a_owner)
    {
        std::lock_guard lock(g_lock);
        if (Resets().erase(util::Lower(a_owner)) > 0) {
            Write();
            logger::info("GlobalLooks: {} has a new look - its reset is no longer remembered", a_owner);
        }
    }

    void NoteImported(const std::string& a_name)
    {
        std::lock_guard lock(g_lock);
        g_other.insert(a_name);
    }

    void ForgetResets()
    {
        std::lock_guard lock(g_lock);
        const auto      count = Resets().size();
        g_resets.clear();
        Write();
        if (count > 0) {
            logger::info("GlobalLooks: {} remembered reset(s) forgotten", count);
        }
    }

    void GameStarts()
    {
        std::set<std::string> other;
        if (On()) {
            const auto names = LookFiles::Names();
            other.insert(names.begin(), names.end());
        }
        std::lock_guard lock(g_lock);
        g_other = std::move(other);
        g_older = false;
    }

    std::vector<std::string> SaveLoaded(std::map<std::string, std::string>& a_files, const std::vector<std::string>& a_named,
        std::vector<std::string>& a_skippedNames)
    {
        const auto      drive = OnDrive();
        std::lock_guard lock(g_lock);
        const auto      plan = MakePlan(a_files, a_named, drive, Resets());
        g_older = std::ranges::any_of(a_files, [](const auto& a_file) {
            std::string ext;
            return !NameInSave(a_file.first, ext).empty();
        });
        for (const auto& path : plan.skip) {
            a_files.erase(path);
        }
        std::ranges::copy_if(a_named, std::back_inserter(a_skippedNames), [&](const auto& a_path) { return plan.skip.contains(a_path); });
        g_other = plan.other;
        logger::info("GlobalLooks: Full Global - {} look(s) on the drive are used, {} of them newer than / not in this save; {} file(s) of "
                     "the save not used, {} leftover look(s) go, {} reset(s) remembered",
            drive.size() - plan.aside.size(), plan.other.size(), plan.skip.size(), plan.aside.size(), Resets().size());
        return { plan.aside.begin(), plan.aside.end() };
    }

    bool OlderSave()
    {
        std::lock_guard lock(g_lock);
        return g_older;
    }

    std::vector<std::string> ResetOwners()
    {
        std::lock_guard lock(g_lock);
        return { Resets().begin(), Resets().end() };
    }

    bool WasReset(const std::string& a_name)
    {
        if (!On()) {
            return false;
        }
        std::lock_guard lock(g_lock);
        return WasReset(a_name, Resets());
    }

    bool NeedsBody(const std::string& a_name)
    {
        std::lock_guard lock(g_lock);
        return On() && g_other.contains(a_name);
    }
}
