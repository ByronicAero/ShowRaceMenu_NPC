// LookPack - see LookPack.h. One background thread does the reading and packing, one file after the other; the smaller file is
// written on the main thread in one go, where the game saves (co-save) and this plugin's other file writes run too.

#include "LookPack.h"

#include "ColourStore.h"
#include "GlobalLooks.h"
#include "LookFiles.h"
#include "RealMenu.h"
#include "Util.h"

#include <winioctl.h>

#include "LookPackCore.h"

#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

namespace LookPack
{
    namespace
    {
        namespace fs = std::filesystem;

        std::mutex              g_lock;  // guards g_queue + g_running
        std::deque<std::string> g_queue;  // look names; "" = the mesh folders, kTemp = the one-off colour copies
        bool                    g_running = false;
        // Not touched before this time (guarded by g_lock): the game reads a new look's colours right after Done, and a file being
        // compressed cannot be opened (Engine Fixes then reports a texture that failed to load)
        using Clock = std::chrono::steady_clock;
        std::map<std::string, Clock::time_point> g_notBefore;
        constexpr auto                           kGameReads = std::chrono::seconds(3);
        constexpr const char*   kTemp = "*temp";
        constexpr const char*   kStored = "*stored";  // the shared folder's files
        constexpr const char*   kClean = "*clean";    // ... and the ones no save needs (ColourStore::Clean)
        // Unused for this long before Clean deletes a stored file. Full Global: at once, nothing new is stored
        int              CleanAge() { return GlobalLooks::On() ? 0 : 30; }
        std::atomic<int> g_cleanDays{ -1 };  // -1 = CleanAge
        std::atomic<int>        g_packing{ 0 };  // .dds being packed / waiting to be written

        // A file's size + time, to see that nobody wrote it since (nullopt: not there).
        std::optional<std::pair<std::uintmax_t, fs::file_time_type>> Stamp(const fs::path& a_file)
        {
            std::error_code ec, tc;
            const auto      size = fs::file_size(a_file, ec);
            const auto      time = fs::last_write_time(a_file, tc);
            return ec || tc ? std::nullopt : std::optional(std::pair(size, time));
        }

        // Background: a look's .dds made smaller (ToBC7). The write is left to the main thread. False: nothing to write.
        bool PackColours(const std::string& a_look)
        {
            const auto file = LookFiles::Dds(a_look);
            // MO2 can hide a file skee just wrote for some seconds
            for (int i = 0; i < 20 && !Stamp(file); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
            const auto        before = Stamp(file);
            std::vector<char> in;
            if (std::ifstream s(file, std::ios::binary); before && s) {
                in.resize(static_cast<std::size_t>(before->first));
                s.read(in.data(), static_cast<std::streamsize>(in.size()));
                if (static_cast<std::size_t>(s.gcount()) != in.size()) {
                    return false;  // still being written
                }
            }
            if (in.empty()) {
                return false;
            }
            const auto  start = std::chrono::steady_clock::now();
            const auto  threads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u);
            auto        out = std::make_shared<std::vector<char>>();
            std::string why;
            if (!ToBC7(in, threads, *out, why)) {
                if (why != "compressed already") {
                    logger::info("LookPack: {}.dds left as it is - {}", a_look, why);
                }
                return false;
            }
            const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            SKSE::GetTaskInterface()->AddTask([file, before, out, a_look, ms, why]() {
                if (Stamp(file) == before) {  // still the same file (not deleted / made again meanwhile)
                    std::ofstream s(file, std::ios::binary | std::ios::trunc);
                    s.write(out->data(), static_cast<std::streamsize>(out->size()));
                    s.close();
                    if (s) {
                        logger::info("LookPack: {}.dds {} KB -> {} KB ({}; {:.0f} ms in the background)", a_look, before->first / 1024,
                            out->size() / 1024, why, ms);
                    } else {
                        logger::warn("LookPack: {}.dds could not be written completely - do that NPC's edit again if its face colours are off", a_look);
                    }
                }
                --g_packing;
                Queue(a_look);  // now its compression on the drive
            });
            return true;
        }

        // Background: Windows' stronger file compression on every a_ext file below a_folder.
        void CompressFolder(const char* a_folder, std::initializer_list<std::string_view> a_ext)
        {
            std::error_code ec;
            std::size_t     done = 0, off = 0;
            for (fs::recursive_directory_iterator it(a_folder, ec), end; !ec && it != end; it.increment(ec)) {
                const auto ext = util::Lower(PathText(it->path().extension()));
                if (std::ranges::find(a_ext, ext) == a_ext.end()) {
                    continue;
                }
                bool now = false;
                if (!CompressStrong(it->path().c_str(), now)) {
                    ++off;
                }
                done += now ? 1 : 0;
            }
            if (done || off) {
                logger::info("LookPack: {} - Windows file compression switched on for {} file(s), not possible for {}", a_folder, done, off);
            }
        }

        // The background thread: ends when the queue is empty.
        void Run()
        {
            ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_LOWEST);
            for (;;) {
                std::string       look;
                Clock::time_point from{};
                {
                    std::lock_guard lock(g_lock);
                    if (g_queue.empty()) {
                        g_running = false;
                        return;
                    }
                    look = std::move(g_queue.front());
                    g_queue.pop_front();
                    if (const auto it = g_notBefore.find(look); it != g_notBefore.end()) {
                        from = it->second;
                        g_notBefore.erase(it);
                    }
                }
                std::this_thread::sleep_until(from);  // in the past: no wait
                if (!look.empty() && look.front() != '*' && RealMenu::Active()) {  // RaceMenu on an NPC reads its look's colours, also when it closes
                    while (RealMenu::Active()) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    }
                    std::this_thread::sleep_for(kGameReads);
                }
                try {
                    if (look.empty()) {
                        CompressFolder("Data/meshes/ShowRaceMenuNPC", { ".nif" });
                        CompressFolder("Data/meshes/actors/character/facegenmorphs/morphs/ShowRaceMenuNPC", { ".tri" });
                        CompressFolder(LookFiles::Copies(), { ".dds" });
                        continue;
                    }
                    if (look == kStored) {
                        CompressFolder(ColourStore::kFolder, { ".dds" });
                        continue;
                    }
                    if (look == kClean) {
                        const int days = g_cleanDays.exchange(-1);
                        ColourStore::Clean(days < 0 ? CleanAge() : days);
                        continue;
                    }
                    if (look == kTemp) {
                        std::this_thread::sleep_for(std::chrono::seconds(2));  // the game reads the new copy first
                        CompressFolder(LookFiles::Copies(), { ".dds" });
                        continue;
                    }
                    ++g_packing;
                    if (PackColours(look)) {
                        continue;  // written + queued again by the main thread
                    }
                    --g_packing;
                    bool now = false;
                    CompressStrong(LookFiles::Dds(look).c_str(), now);
                    if (!GlobalLooks::On() && ColourStore::Keep(LookFiles::Dds(look))) {  // now, not while the game saves
                        QueueStored();
                    }
                    CompressOnDisk(LookFiles::Jslot(look).c_str(), now);
                } catch (const std::exception& e) {
                    logger::warn("LookPack: {} - {}", look, e.what());
                }
            }
        }

        // a_items into the queue (once each), the thread started if it is not running.
        void Add(const std::vector<std::string>& a_items)
        {
            std::lock_guard lock(g_lock);
            for (const auto& item : a_items) {
                if (std::ranges::find(g_queue, item) == g_queue.end()) {
                    g_queue.push_back(item);
                }
            }
            if (!g_queue.empty() && !g_running) {
                g_running = true;
                std::thread(Run).detach();
            }
        }
    }

    void Start()
    {
        auto items = LookFiles::Names(true);
        items.emplace_back();
        items.emplace_back(kStored);
        items.emplace_back(kClean);
        Add(items);
    }

    void Queue(const std::string& a_look)
    {
        if (!a_look.empty()) {
            {
                std::lock_guard lock(g_lock);
                g_notBefore[a_look] = Clock::now() + kGameReads;
            }
            Add({ a_look });
        }
    }

    void QueueCopies() { Add({ kTemp }); }

    void QueueStored() { Add({ kStored }); }

    void CleanNow()
    {
        g_cleanDays = 0;
        Add({ kClean });
    }

    void QueueLooks() { Add(LookFiles::Names(true)); }

}
