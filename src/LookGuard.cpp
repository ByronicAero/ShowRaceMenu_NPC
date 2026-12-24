// LookGuard - saved NPC looks that were going on when the game closed without warning: noted once, held back after a
// second time in a row (LookGuard.h). Files in Data\SKSE\Plugins\ShowRaceMenuNPC: GoingOn.txt while looks go on,
// LookGuard.json = looks caught once ("caught") and held back ("held"). Each look there is "<name>#<hash of its .jslot>".

#include "LookGuard.h"

#include "LookCache.h"

#include "Hotkey.h"

#include <map>
#include <set>

namespace LookGuard
{
    namespace
    {
        constexpr const char* kGoingOnFile = "Data/SKSE/Plugins/ShowRaceMenuNPC/GoingOn.txt";
        constexpr const char* kStateFile = "Data/SKSE/Plugins/ShowRaceMenuNPC/LookGuard.json";

        std::mutex                         g_lock;     // guards everything below
        std::map<std::string, std::string> g_goingOn;  // looks going on right now: name -> key
        std::set<std::string>              g_caught;   // keys of looks going on at the last unexpected close
        std::set<std::string>              g_held;     // keys of looks held back

        std::atomic<bool> g_safeLoad{ false };  // the Safe Mode key was held for the loaded save

        // A look's key: its name + the hash of its .jslot ("#0" when the file can't be read).
        std::string KeyOf(const std::string& a_look, const std::filesystem::path& a_jslot)
        {
            const auto file = LookCache::Read(a_jslot);
            return file->text.empty() ? a_look + "#0" : std::format("{}#{:016X}", a_look, util::Fnv1a64(file->text));
        }

        // The key of the player's preset look: text in the save, not a file.
        std::string PlayerKey(const std::string& a_data) { return std::format("{}#{:016X}", kPlayer, util::Fnv1a64(a_data)); }

        // A key as the Logging page shows it: the look's name without this mod's file prefix and the hash.
        std::string Shown(const std::string& a_key)
        {
            auto name = a_key.substr(0, a_key.rfind('#'));
            return name.starts_with("SRMNPC_") ? name.substr(7) : name;
        }

        // GoingOn.txt = g_goingOn (deleted when empty). Caller holds g_lock.
        void WriteGoingOn()
        {
            std::error_code ec;
            if (g_goingOn.empty()) {
                std::filesystem::remove(kGoingOnFile, ec);
                return;
            }
            std::filesystem::create_directories(std::filesystem::path(kGoingOnFile).parent_path(), ec);
            std::ofstream out(kGoingOnFile, std::ios::trunc);
            for (const auto& [name, key] : g_goingOn) {
                out << key << '\n';
            }
        }

        // LookGuard.json = g_caught + g_held (deleted when both are empty). Caller holds g_lock.
        void WriteState()
        {
            std::error_code ec;
            if (g_caught.empty() && g_held.empty()) {
                std::filesystem::remove(kStateFile, ec);
                return;
            }
            nlohmann::json root;
            root["caught"] = g_caught;
            root["held"] = g_held;
            std::filesystem::create_directories(std::filesystem::path(kStateFile).parent_path(), ec);
            std::ofstream out(kStateFile, std::ios::trunc);
            out << root.dump(2);
        }

        // A normal game exit runs this DLL's static destructors: nothing was interrupted, so GoingOn.txt goes. A crash
        // ends the process without them and leaves the file for the next start.
        struct ExitCleaner
        {
            ~ExitCleaner()
            {
                std::error_code ec;
                std::filesystem::remove(kGoingOnFile, ec);
            }
        } g_exitCleaner;
    }

    void Startup()
    {
        std::lock_guard lock(g_lock);
        try {
            if (std::ifstream in(kStateFile); in) {
                const auto root = nlohmann::json::parse(in, nullptr, false);
                if (root.is_object()) {
                    for (const char* key : { "caught", "held" }) {
                        if (root.contains(key) && root[key].is_array()) {
                            for (const auto& v : root[key]) {
                                if (v.is_string()) {
                                    (std::string_view(key) == "held" ? g_held : g_caught).insert(v.get<std::string>());
                                }
                            }
                        }
                    }
                }
            }
            std::set<std::string> interrupted;
            if (std::ifstream in(kGoingOnFile); in) {
                for (std::string line; std::getline(in, line);) {
                    if (!line.empty() && line.back() == '\r') {
                        line.pop_back();
                    }
                    if (!line.empty()) {
                        interrupted.insert(line);
                    }
                }
            }
            for (const auto& look : interrupted) {
                if (g_caught.erase(look) > 0) {
                    g_held.insert(look);
                    if (Shown(look) == kPlayer) {
                        logger::warn("The preset look of your character is held back: the game closed unexpectedly twice in a row while it was "
                                     "going on. It stays in your save. Allow it again on the Logging page (Options), then load the save again.");
                    } else {
                        logger::warn("Saved look of {} held back: the game closed unexpectedly twice in a row while it was going on. The NPC "
                                     "keeps its plugin look. Allow it again on the Logging page (Options).",
                            Shown(look));
                    }
                } else if (!g_held.contains(look)) {
                    g_caught.insert(look);
                    logger::info("LookGuard: the game closed unexpectedly while the saved look of {} was going on - it goes on again; "
                                 "a second time in a row holds it back",
                        Shown(look));
                }
            }
            for (const auto& look : g_held) {
                if (!interrupted.contains(look)) {
                    logger::warn("Saved look of {} is still held back (Logging page, Options: Allow Again)", Shown(look));
                }
            }
            g_goingOn.clear();
            WriteGoingOn();
            WriteState();
        } catch (const std::exception& e) {
            logger::warn("LookGuard: its files could not be read ({}) - no look is held back this run", e.what());
        }
    }

    bool SafeLoad() { return g_safeLoad; }

    bool SafeMode() { return g_safeLoad || Hotkey::GetOption(Hotkey::Option::kSafetyMode); }

    namespace
    {
        // The look with this key may go on by itself.
        bool MayGoOn(const std::string& a_key)
        {
            if (SafeMode()) {
                logger::info("LookGuard: {} not put on - Safe Mode is on", Shown(a_key));
                return false;
            }
            std::lock_guard lock(g_lock);
            if (g_held.contains(a_key)) {
                logger::info("LookGuard: {} not put on - held back after two unexpected game closes ({})", Shown(a_key), a_key);
                return false;
            }
            return true;
        }

        // The look with this key goes on from now.
        void GoesOn(const std::string& a_look, const std::string& a_key)
        {
            std::lock_guard lock(g_lock);
            if (auto [it, added] = g_goingOn.try_emplace(a_look, a_key); added || it->second != a_key) {
                it->second = a_key;
                WriteGoingOn();
            }
        }
    }

    void GameLoading(bool a_safe)
    {
        g_safeLoad = a_safe;
        if (a_safe) {
            logger::info("LookGuard: the Safe Mode key was held - Safe Mode for this load");
        }
    }

    bool MayPutOn(const std::string& a_look, const std::filesystem::path& a_jslot) { return MayGoOn(KeyOf(a_look, a_jslot)); }

    void Begin(const std::string& a_look, const std::filesystem::path& a_jslot) { GoesOn(a_look, KeyOf(a_look, a_jslot)); }

    bool PlayerMayPutOn(const std::string& a_data) { return MayGoOn(PlayerKey(a_data)); }

    void PlayerBegin(const std::string& a_data) { GoesOn(kPlayer, PlayerKey(a_data)); }

    void Finished(const std::string& a_look, bool a_ok)
    {
        std::lock_guard lock(g_lock);
        const auto      it = g_goingOn.find(a_look);
        if (it == g_goingOn.end()) {
            return;
        }
        const auto key = it->second;
        g_goingOn.erase(it);
        WriteGoingOn();
        if (a_ok && g_caught.erase(key) > 0) {  // it went on fine this time - the earlier close was something else
            logger::info("LookGuard: the saved look of {} went on fine - no longer noted", Shown(key));
            WriteState();
        }
    }

    std::vector<std::string> HeldBack()
    {
        std::lock_guard          lock(g_lock);
        std::vector<std::string> out;
        for (const auto& look : g_held) {
            out.push_back(Shown(look));
        }
        return out;
    }

    bool IsHeldBack(const std::filesystem::path& a_jslot)
    {
        {
            std::lock_guard lock(g_lock);
            if (g_held.empty()) {
                return false;
            }
        }
        const auto key = KeyOf("", a_jslot);  // "#<hash>"
        if (key == "#0") {
            return false;
        }
        std::lock_guard lock(g_lock);
        return std::ranges::any_of(g_held, [&key](const std::string& a_held) { return a_held.ends_with(key); });
    }

    void AllowAll()
    {
        std::lock_guard lock(g_lock);
        logger::info("LookGuard: {} held-back look(s) allowed again - they go on at the NPCs' next load", g_held.size());
        g_held.clear();
        g_caught.clear();
        WriteState();
    }
}
