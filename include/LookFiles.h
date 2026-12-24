#pragma once

// LookFiles - where the looks this mod makes for NPCs live. No game code (checked by tests\Tests.cpp); src\RealMenu.cpp tests
// at the game start whether the game + RaceMenu can read the own folders and then calls UseOwnFolders.
//
// Inside the plugin a look is always named "SRMNPC_<npc>~<n>_<plugin>_<id>". On the drive:
//   own folders:  Data\SKSE\Plugins\CharGen\ShowRaceMenuNPC\<npc>~<n>_<id>.jslot
//                 Data\Textures\CharGen\ShowRaceMenuNPC\<npc>~<n>_<id>.dds, face colour copies in its Temp folder
//                 The plugin is in the .jslot ("srmnpcOwner", older ones "srmnpcMadeFor"). A look without it, or whose short name
//                 another NPC has, keeps <npc>~<n>_<plugin>_<id>. Saves always name the files with the plugin (InSave).
//   originals of the Lazy Follower presets this mod wrote over + the note of a follower's first race (<preset>.race.bak):
//                 Data\SKSE\Plugins\CharGen\ShowRaceMenuNPC\Backup\<file>.bak (before 1.0.19: SRMNPC_<file>.bak next to the preset)
//   before 1.0.17 (and when that test fails): SRMNPC_<...> in the two CharGen\Exported folders.
// RaceMenu puts "...\CharGen\Exported\" in front of every look name, so it gets "..\ShowRaceMenuNPC\<...>".

#include "TextUtil.h"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace LookFiles
{
    namespace fs = std::filesystem;

    inline constexpr std::string_view kPrefix = "SRMNPC_";
    inline constexpr const char*      kOldLooks = "Data/SKSE/Plugins/CharGen/Exported";
    inline constexpr const char*      kOldColours = "Data/Textures/CharGen/Exported";
    inline constexpr const char*      kOldCopies = "Data/Textures/CharGen/Exported/ShowRaceMenuNPC";
    inline constexpr const char*      kNewLooks = "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC";
    inline constexpr const char*      kNewColours = "Data/Textures/CharGen/ShowRaceMenuNPC";
    inline constexpr const char*      kNewCopies = "Data/Textures/CharGen/ShowRaceMenuNPC/Temp";
    inline constexpr const char*      kBackups = "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Backup";  // originals of follower presets
    inline constexpr const char*      kRemoved = "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Backup/Looks";  // looks an older save took away
    inline constexpr std::size_t      kKeepRemoved = 20;
    inline constexpr const char*      kErinPresets = "Data/SKSE/Plugins/ErinRace/Preset";

    // Set once at the game start (UseOwnFolders), before any look is used.
    inline bool                  g_own = false;
    inline std::set<std::string> g_stay;  // looks (names) whose files could not be moved: still in Exported

    // a_name (a file name without its ending) is a look of this mod: not a temporary race / undo look, not Reset NPC's clean
    // preset, not a Lazy Follower's or the user's preset.
    inline bool IsOwn(std::string_view a_name)
    {
        return a_name.size() > kPrefix.size() && a_name.starts_with(kPrefix) && !a_name.starts_with("SRMNPC_Switch_") &&
               !a_name.starts_with("SRMNPC_Undo_") && !a_name.ends_with(" Clean");
    }

    // a_stem ends like an own look's name: "_<plugin>.esp_<6 hex digits>" (.esm / .esl).
    inline bool HasOwnSuffix(std::string_view a_stem)
    {
        if (a_stem.size() < 12) {
            return false;
        }
        const auto id = a_stem.substr(a_stem.size() - 6);
        const auto plugin = util::Lower(std::string(a_stem.substr(a_stem.size() - 11, 5)));
        return id.find_first_not_of("0123456789ABCDEFabcdef") == std::string_view::npos &&
               (plugin == ".esp_" || plugin == ".esm_" || plugin == ".esl_");
    }

    // The NPC's name in a look's name: "Cubbi" of "SRMNPC_Cubbi~2_Cubbi Follower.esp_00080A" (with or without the prefix). Any other
    // name (a Lazy Follower's preset) as it is.
    inline std::string NpcName(std::string_view a_look)
    {
        if (a_look.starts_with(kPrefix)) {
            a_look.remove_prefix(kPrefix.size());
        }
        if (!HasOwnSuffix(a_look)) {
            return std::string(a_look);
        }
        auto name = a_look.substr(0, a_look.find('_'));
        if (const auto version = name.rfind('~'); version != std::string_view::npos && version + 1 < name.size() &&
                                                  name.find_first_not_of("0123456789", version + 1) == std::string_view::npos) {
            name = name.substr(0, version);
        }
        return std::string(name.empty() ? a_look : name);
    }

    // The plugin and the 6 digit ID in a look's name: "Cubbi Follower.esp" + "00080A" of the one above. Both "" when it has none.
    inline std::pair<std::string, std::string> NpcId(std::string_view a_look)
    {
        if (a_look.starts_with(kPrefix)) {
            a_look.remove_prefix(kPrefix.size());
        }
        const auto from = a_look.find('_');
        if (!HasOwnSuffix(a_look) || from + 8 > a_look.size()) {
            return {};
        }
        return { std::string(a_look.substr(from + 1, a_look.size() - from - 8)), std::string(a_look.substr(a_look.size() - 6)) };
    }

    // Looks with a short file name: name -> file name without its ending, and the other way round (lower case).
    inline std::mutex                         g_shortLock;
    inline std::map<std::string, std::string> g_short, g_shortToName;

    // The end of the names of the look whose .jslot text is a_text: "_<plugin>_<id>", "" when it does not say.
    inline std::string OwnerSuffix(std::string_view a_text)
    {
        auto after = [](std::string_view a_in, std::string_view a_key) -> std::string_view {  // what follows "a_key" :
            const auto at = a_in.find("\"" + std::string(a_key) + "\"");
            if (at == std::string_view::npos) {
                return {};
            }
            const auto value = a_in.find_first_not_of(" \t\r\n:", at + a_key.size() + 2);
            return value == std::string_view::npos ? std::string_view{} : a_in.substr(value);
        };
        auto string = [](std::string_view a_value) {
            const auto end = a_value.starts_with('"') ? a_value.find('"', 1) : std::string_view::npos;
            return end == std::string_view::npos ? std::string() : std::string(a_value.substr(1, end - 1));
        };
        std::string plugin, id;
        if (const auto owner = string(after(a_text, "srmnpcOwner")); owner.find('|') != std::string::npos) {
            plugin = owner.substr(0, owner.find('|'));
            id = owner.substr(owner.find('|') + 1);
        } else if (auto made = after(a_text, "srmnpcMadeFor"); made.starts_with('{')) {
            made = made.substr(0, made.find('}'));
            plugin = string(after(made, "file"));
            if (const auto number = after(made, "id"); !number.empty() && number[0] >= '0' && number[0] <= '9') {
                id = std::format("{:06X}", std::strtoul(std::string(number.substr(0, 10)).c_str(), nullptr, 10));
            }
        }
        const auto out = "_" + plugin + "_" + id;
        return HasOwnSuffix(out) ? out : std::string();
    }

    // The look a_name (ending with a_suffix, "_<plugin>_<id>") gets its short file name. False: it keeps the long one.
    inline bool UseShort(const std::string& a_name, const std::string& a_suffix)
    {
        if (!IsOwn(a_name) || !HasOwnSuffix(a_suffix) || a_name.size() <= kPrefix.size() + a_suffix.size() || !a_name.ends_with(a_suffix) ||
            std::ranges::any_of(a_suffix, [](char c) { return static_cast<unsigned char>(c) >= 128; })) {  // not safe in the .jslot (UTF-8)
            return false;
        }
        const auto stem = a_name.substr(kPrefix.size(), a_name.size() - kPrefix.size() - a_suffix.size()) + a_suffix.substr(a_suffix.size() - 7);
        std::lock_guard lock(g_shortLock);
        const auto [it, added] = g_shortToName.try_emplace(util::Lower(stem), a_name);
        if (!added && it->second != a_name) {
            return false;  // another NPC of the same name and ID, from another plugin
        }
        g_short[a_name] = stem;
        return true;
    }

    // ... and the long one again (its files could not be renamed).
    inline void UseLong(const std::string& a_name)
    {
        std::lock_guard lock(g_shortLock);
        if (const auto it = g_short.find(a_name); it != g_short.end()) {
            g_shortToName.erase(util::Lower(it->second));
            g_short.erase(it);
        }
    }

    // Edited Lazy Followers presets with files of their own (UseFollowerFolder): the edit is Followers\<preset>.jslot / .dds / .ini
    // in the own folders, the follower's preset in Exported (Erin preset: ErinRace\Preset) stays the original.
    inline constexpr const char*  kFollowers = "Followers";
    inline std::mutex             g_followerLock;
    inline bool                   g_apart = false;
    inline std::set<std::string>  g_followers, g_followerErins;  // lower case preset names, names of Erin preset files

    // The Lazy Followers preset a_name is edited and has files of its own.
    inline bool IsFollower(const std::string& a_name)
    {
        std::lock_guard lock(g_followerLock);
        return g_apart && g_followers.contains(util::Lower(a_name));
    }

    // The look a_name's files are in the own folders.
    inline bool InOwnFolder(const std::string& a_name) { return g_own && ((IsOwn(a_name) && !g_stay.contains(a_name)) || IsFollower(a_name)); }

    // Its file name without the ending.
    inline std::string Stem(const std::string& a_name)
    {
        if (!InOwnFolder(a_name)) {
            return a_name;
        }
        if (!IsOwn(a_name)) {
            return std::string(kFollowers) + "\\" + a_name;
        }
        std::lock_guard lock(g_shortLock);
        const auto      it = g_short.find(a_name);
        return it != g_short.end() ? it->second : a_name.substr(kPrefix.size());
    }

    // The .jslot / .dds of any look or preset name.
    inline fs::path Jslot(const std::string& a_name) { return fs::path(InOwnFolder(a_name) ? kNewLooks : kOldLooks) / PathOf(Stem(a_name) + ".jslot"); }
    inline fs::path Dds(const std::string& a_name) { return fs::path(InOwnFolder(a_name) ? kNewColours : kOldColours) / PathOf(Stem(a_name) + ".dds"); }

    // The name CharGen.LoadCharacterEx gets, and the texture path RaceMenu makes of it.
    inline std::string SkeeName(const std::string& a_name) { return InOwnFolder(a_name) ? "..\\ShowRaceMenuNPC\\" + Stem(a_name) : a_name; }
    inline std::string GameDds(const std::string& a_name) { return "Textures\\CharGen\\Exported\\" + SkeeName(a_name) + ".dds"; }

    // The folder of the one-off face colour copies.
    inline const char* Copies() { return g_own ? kNewCopies : kOldCopies; }

    // A texture path (lower case, '\') is one of those copies.
    inline bool IsCopy(std::string_view a_lowerPath)
    {
        return a_lowerPath.find("\\showracemenunpc\\temp\\") != std::string_view::npos ||
               a_lowerPath.find("\\exported\\showracemenunpc\\") != std::string_view::npos || a_lowerPath.find("\\srmnpc\\") != std::string_view::npos;
    }

    // A texture path (lower case, '\') is a_name's own colours file: the one in use, or the one in RaceMenu's folder. RaceMenu keeps the
    // path it loaded first, so an edited Lazy Follower's old file there still goes on at a head build.
    inline bool IsColoursOf(std::string_view a_lowerPath, const std::string& a_name)
    {
        auto used = util::Lower(Stem(a_name));
        std::ranges::replace(used, '/', '\\');
        return a_lowerPath.ends_with((InOwnFolder(a_name) ? "\\showracemenunpc\\" : "\\exported\\") + used + ".dds") ||
               a_lowerPath.ends_with("\\exported\\" + util::Lower(a_name) + ".dds");
    }

    // "Data/..." with '/', the form files are kept under in a save.
    inline std::string Text(const fs::path& a_path)
    {
        auto text = PathText(a_path);
        std::ranges::replace(text, '\\', '/');
        return text;
    }

    // The look name of a file path in either place ("" if it is no look of this mod). a_ext = its ending in lower case.
    inline std::string NameOf(const std::string& a_path, std::string& a_ext)
    {
        const auto path = PathOf(a_path);
        const auto folder = util::Lower(Text(path.parent_path()));
        const auto stem = PathText(path.stem());
        a_ext = util::Lower(PathText(path.extension()));
        const bool jslot = a_ext == ".jslot", dds = a_ext == ".dds";
        std::string name;
        if ((jslot && folder == util::Lower(kOldLooks)) || (dds && folder == util::Lower(kOldColours))) {
            name = stem;
        } else if (((jslot && folder == util::Lower(kNewLooks)) || (dds && folder == util::Lower(kNewColours))) && !stem.starts_with(kPrefix)) {
            if (HasOwnSuffix(stem)) {
                name = std::string(kPrefix) + stem;
            } else {
                std::lock_guard lock(g_shortLock);
                if (const auto it = g_shortToName.find(util::Lower(stem)); it != g_shortToName.end()) {
                    name = it->second;
                }
            }
        }
        return IsOwn(name) ? name : std::string();
    }

    inline bool IsOwnPath(const std::string& a_path)
    {
        std::string ext;
        return !NameOf(a_path, ext).empty();
    }

    // Where the file a_path (from a save, maybe made before the move) belongs now; other paths unchanged. The oldest saves
    // have "ShowRaceMenu_<...>" names (the files on the drive are renamed at the game start, RealMenu::MigrateSideFiles).
    inline std::string Current(const std::string& a_path)
    {
        constexpr std::string_view oldest = "ShowRaceMenu_";
        auto                       path = PathOf(a_path);
        if (const auto file = PathText(path.filename()); file.starts_with(oldest)) {
            path.replace_filename(PathOf(std::string(kPrefix) + file.substr(oldest.size())));
        }
        std::string ext;
        const auto  name = NameOf(Text(path), ext);
        return name.empty() ? a_path : Text(ext == ".dds" ? Dds(name) : Jslot(name));
    }

    // The path a save keeps the look file a_path under: always the long name (another PC / a deleted file: nothing else tells
    // whose short name it was). Other paths unchanged.
    inline std::string InSave(const std::string& a_path)
    {
        std::string ext;
        const auto  name = NameOf(a_path, ext);
        return name.empty() || !InOwnFolder(name) ? a_path :
                                                    std::string(ext == ".dds" ? kNewColours : kNewLooks) + "/" + name.substr(kPrefix.size()) + ext;
    }

    // The files of a save (path -> bytes), under the paths they belong to now: a look whose .jslot names its owner gets the
    // short name. a_files: paths as the save has them.
    inline std::map<std::string, std::string> FromSave(std::map<std::string, std::string> a_files)
    {
        for (const auto& [path, data] : a_files) {
            std::string ext;
            auto        old = PathOf(path);
            if (const auto file = PathText(old.filename()); file.starts_with("ShowRaceMenu_")) {  // the oldest saves
                old.replace_filename(PathOf(std::string(kPrefix) + file.substr(13)));
            }
            const auto name = g_own ? NameOf(Text(old), ext) : std::string();
            if (!name.empty() && ext == ".jslot") {
                if (const auto owner = OwnerSuffix(data); owner.empty() || !UseShort(name, owner)) {
                    UseLong(name);
                }
            }
        }
        std::map<std::string, std::string> out;
        for (auto& [path, data] : a_files) {
            out[Current(path)] = std::move(data);
        }
        return out;
    }

    // The names of all looks that have a .jslot (a_dds: a .dds) on the drive.
    inline std::vector<std::string> Names(bool a_dds = false)
    {
        std::vector<std::string> out;
        auto                     scan = [&](const char* a_folder, bool a_new) {
            std::error_code ec;
            for (fs::directory_iterator it(a_folder, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code fec;
                std::string     ext;
                const auto      name = it->is_regular_file(fec) ? NameOf(Text(it->path()), ext) : std::string();
                if (!name.empty() && InOwnFolder(name) == a_new) {
                    out.push_back(name);
                }
            }
        };
        scan(a_dds ? kOldColours : kOldLooks, false);
        if (g_own) {
            scan(a_dds ? kNewColours : kNewLooks, true);
        }
        return out;
    }

    // The backup of a_file (a follower's preset file, or "<preset>.race"): in the Backup folder; next to the preset in the old
    // layout, or when that one could not be moved.
    inline fs::path Backup(const fs::path& a_file)
    {
        const auto name = PathText(a_file.filename());
        if (PathText(a_file.parent_path().filename()) == kFollowers) {  // an edit with its own file: the preset itself is the original
            const auto ext = util::Lower(PathText(a_file.extension()));
            return fs::path(ext == ".dds" ? kOldColours : ext == ".ini" ? kErinPresets : kOldLooks) / PathOf(name);
        }
        const auto old = a_file.parent_path() / PathOf((name.starts_with(kPrefix) ? "" : std::string(kPrefix)) + name + ".bak");
        if (!g_own || name.starts_with(kPrefix)) {
            return old;
        }
        const auto      now = fs::path(kBackups) / PathOf(name + ".bak");
        std::error_code ec;
        return !fs::exists(now, ec) && fs::exists(old, ec) ? old : now;
    }

    // The preset files (path as "Data/..." with '/') that have a backup, both places. Not the race notes; not a backup of one
    // of this mod's own looks (older versions made some: "SRMNPC_<x>.bak" of "SRMNPC_<x>").
    inline std::vector<std::string> BackedUp()
    {
        std::set<std::string> out;
        for (const char* folder : { kOldLooks, kOldColours, kErinPresets }) {
            std::error_code ec;
            for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
                const auto      name = PathText(it->path().filename());
                std::error_code fec;
                if (!name.starts_with(kPrefix) || !name.ends_with(".bak") || name.ends_with(".race.bak") || !it->is_regular_file(fec)) {
                    continue;
                }
                const auto file = name.substr(kPrefix.size(), name.size() - kPrefix.size() - 4);
                if (HasOwnSuffix(PathText(PathOf(file).stem()))) {
                    continue;
                }
                if (!fs::exists(fs::path(folder) / PathOf(file), fec) && fs::exists(fs::path(folder) / PathOf(name.substr(0, name.size() - 4)), fec)) {
                    continue;
                }
                out.insert(std::string(folder) + "/" + file);
            }
        }
        std::error_code ec;
        for (fs::directory_iterator it(kBackups, ec), end; g_own && !ec && it != end; it.increment(ec)) {
            const auto name = PathText(it->path().filename());
            if (!name.ends_with(".bak")) {
                continue;
            }
            const auto file = name.substr(0, name.size() - 4);
            const auto ext = util::Lower(PathText(PathOf(file).extension()));
            if (const char* folder = ext == ".jslot" ? kOldLooks : ext == ".dds" ? kOldColours : ext == ".ini" ? kErinPresets : nullptr) {
                out.insert(std::string(folder) + "/" + file);
            }
        }
        return { out.begin(), out.end() };
    }

    // Every set aside look file ("SRMNPC_<file>.later") in all four folders.
    inline std::vector<fs::path> SetAside()
    {
        std::vector<fs::path> out;
        for (const char* folder : { kOldLooks, kOldColours, kNewLooks, kNewColours }) {
            const bool      old = folder == kOldLooks || folder == kOldColours;
            std::error_code ec;
            for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
                const auto name = PathText(it->path().filename());
                if (name.starts_with(kPrefix) && name.ends_with(".later") &&
                    (!old || IsOwn(PathText(PathOf(name.substr(0, name.size() - 6)).stem())))) {
                    out.push_back(it->path());
                }
            }
        }
        return out;
    }

    // A look (.jslot) that is about to be deleted or written over by an older save: a copy goes to the Backup\Looks folder as
    // "<npc>~<n>_<id> <date>.jslot" - a normal RaceMenu preset for the Presets tab. The newest kKeepRemoved stay; a
    // look that is there already only counts as new again. a_file: its file name with or without "SRMNPC_" / ".later".
    // Its face colours file is not kept (large; the preset has the colours). True: a copy was made.
    inline bool KeepRemoved(const fs::path& a_from, std::string a_file)
    {
        if (a_file.ends_with(".later")) {
            a_file.resize(a_file.size() - 6);
        }
        if (a_file.starts_with(kPrefix)) {
            a_file.erase(0, kPrefix.size());
        }
        if (!a_file.ends_with(".jslot")) {
            return false;
        }
        const auto stem = a_file.substr(0, a_file.size() - 6);
        auto       read = [](const fs::path& a_path) {
            std::ifstream in(a_path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), {});
        };
        const auto data = read(a_from);
        if (data.empty()) {
            return false;
        }
        std::error_code ec;
        fs::create_directories(kRemoved, ec);
        std::vector<std::pair<fs::file_time_type, fs::path>> kept;
        for (fs::directory_iterator it(kRemoved, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code fec;
            const auto      name = PathText(it->path().filename());
            if (!name.ends_with(".jslot")) {
                continue;
            }
            if (name.starts_with(stem + " ") && it->file_size(fec) == data.size() && read(it->path()) == data) {
                fs::last_write_time(it->path(), fs::file_time_type::clock::now(), fec);
                return false;
            }
            kept.emplace_back(it->last_write_time(fec), it->path());
        }
        const auto now = std::time(nullptr);
        std::tm    at{};
        localtime_s(&at, &now);
        const auto when = std::format("{:04}-{:02}-{:02} {:02}-{:02}-{:02}", at.tm_year + 1900, at.tm_mon + 1, at.tm_mday, at.tm_hour, at.tm_min, at.tm_sec);
        auto       to = fs::path(kRemoved) / PathOf(std::format("{} {}.jslot", stem, when));
        for (int i = 2; fs::exists(to, ec); ++i) {
            to = fs::path(kRemoved) / PathOf(std::format("{} {} ({}).jslot", stem, when, i));
        }
        {
            std::ofstream out(to, std::ios::binary);
            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            if (!out) {
                return false;
            }
        }
        std::ranges::sort(kept);  // oldest first
        for (std::size_t i = 0; i < kept.size() && kept.size() - i >= kKeepRemoved; ++i) {
            fs::remove(kept[i].second, ec);
        }
        return true;
    }

    // One file to its new place: renamed, else copied + deleted. False: it is still where it was.
    inline bool Move(const fs::path& a_from, const fs::path& a_to)
    {
        std::error_code ec;
        fs::create_directories(a_to.parent_path(), ec);
        if (fs::exists(a_to, ec)) {
            return false;  // never over another file
        }
        ec.clear();
        fs::rename(a_from, a_to, ec);
        if (!ec) {
            return true;
        }
        ec.clear();
        if (!fs::copy_file(a_from, a_to, ec) || ec) {
            std::error_code gone;
            fs::remove(a_to, gone);
            return false;
        }
        fs::remove(a_from, ec);
        return true;
    }

    // Own folders: the looks with short names are found (their .jslot tells whose they are), the ones with long names renamed:
    // .dds first, both files or none.
    inline void ShortenNames(const std::function<void(const std::string&, bool)>& a_log)
    {
        std::vector<std::pair<std::string, std::string>> longs;  // look name, its owner
        std::error_code                                  ec;
        for (fs::directory_iterator it(kNewLooks, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code fec;
            const auto      stem = PathText(it->path().stem());
            if (!it->is_regular_file(fec) || util::Lower(PathText(it->path().extension())) != ".jslot" || stem.starts_with(kPrefix)) {
                continue;
            }
            std::ifstream in(it->path(), std::ios::binary);
            const auto    owner = OwnerSuffix(std::string(std::istreambuf_iterator<char>(in), {}));
            if (HasOwnSuffix(stem)) {
                if (!owner.empty()) {
                    longs.emplace_back(std::string(kPrefix) + stem, owner);
                }
            } else if (owner.empty() || stem.size() < 8 || util::Lower(stem.substr(stem.size() - 7)) != util::Lower(owner.substr(owner.size() - 7)) ||
                       !UseShort(std::string(kPrefix) + stem.substr(0, stem.size() - 7) + owner, owner)) {
                a_log(stem, false);  // whose look it is can't be told
            }
        }
        for (const auto& [name, owner] : longs) {
            const auto jslot = Jslot(name), colours = Dds(name);
            if (!UseShort(name, owner)) {
                continue;
            }
            const auto toJslot = Jslot(name), toColours = Dds(name);
            const bool hasColours = fs::exists(colours, ec);
            bool       ok = !hasColours || Move(colours, toColours);
            if (ok && !Move(jslot, toJslot)) {
                ok = false;
                if (hasColours) {
                    Move(toColours, colours);
                }
            }
            if (!ok) {
                UseLong(name);
            }
            a_log(name, ok);
        }
    }

    // The own folders are used from now on; looks still in Exported are moved there, .dds first: both files or none. A look
    // that can't be moved is used where it is. a_log(name, moved) per look.
    inline void UseOwnFolders(const std::function<void(const std::string&, bool)>& a_log)
    {
        g_own = false;
        g_stay.clear();
        {
            std::lock_guard lock(g_shortLock);
            g_short.clear();
            g_shortToName.clear();
        }
        std::set<std::string> names;
        for (const bool dds : { false, true }) {
            for (auto& name : Names(dds)) {
                names.insert(std::move(name));
            }
        }
        // the backups first: they are told from an own look's leftovers by what is next to them
        std::vector<fs::path> presets;
        for (const auto& path : BackedUp()) {
            presets.push_back(PathOf(path));
        }
        std::error_code notes;
        for (fs::directory_iterator it(kOldLooks, notes), end; !notes && it != end; it.increment(notes)) {
            if (const auto file = PathText(it->path().filename()); file.starts_with(kPrefix) && file.ends_with(".race.bak")) {
                presets.push_back(fs::path(kOldLooks) / PathOf(file.substr(kPrefix.size(), file.size() - kPrefix.size() - 4)));
            }
        }
        for (const auto& file : presets) {
            const auto name = PathText(file.filename());
            const auto old = file.parent_path() / PathOf(std::string(kPrefix) + name + ".bak");
            a_log(name + ".bak", Move(old, fs::path(kBackups) / PathOf(name + ".bak")));
        }
        for (const auto& name : names) {
            const auto jslot = Jslot(name), colours = Dds(name);
            const auto stem = name.substr(kPrefix.size());
            const auto toJslot = fs::path(kNewLooks) / PathOf(stem + ".jslot"), toColours = fs::path(kNewColours) / PathOf(stem + ".dds");
            std::error_code ec;
            const bool      hasJslot = fs::exists(jslot, ec), hasColours = fs::exists(colours, ec);
            bool            ok = !hasColours || Move(colours, toColours);
            if (ok && hasJslot && !Move(jslot, toJslot)) {
                ok = false;
                if (hasColours) {
                    Move(toColours, colours);
                }
            }
            if (!ok) {
                g_stay.insert(name);
            }
            a_log(name, ok);
        }
        g_own = true;
        ShortenNames(a_log);
        // the old copies' folder: only this mod's one-off copies are in it
        std::error_code       ec;
        std::vector<fs::path> copies;
        for (fs::directory_iterator it(kOldCopies, ec), end; !ec && it != end; it.increment(ec)) {
            if (const auto file = PathText(it->path().filename()); file.starts_with(kPrefix) && file.ends_with(".dds")) {
                copies.push_back(it->path());
            }
        }
        for (const auto& file : copies) {
            fs::remove(file, ec);
        }
        fs::remove(kOldCopies, ec);  // only when empty
    }

    // The own file of an edit of a_file (a preset's .jslot / .dds or an Erin preset's .ini).
    inline fs::path FollowerFile(const fs::path& a_file)
    {
        const bool dds = util::Lower(PathText(a_file.extension())) == ".dds";
        return fs::path(dds ? kNewColours : kNewLooks) / kFollowers / a_file.filename();
    }

    // The Erin preset file (with its ending) that counts: the edited one, else the original.
    inline fs::path ErinPreset(const std::string& a_file)
    {
        const auto      original = fs::path(kErinPresets) / PathOf(a_file);
        std::lock_guard lock(g_followerLock);
        return g_apart && g_followerErins.contains(util::Lower(a_file)) ? FollowerFile(original) : original;
    }

    // a_from copied to a_to; true when a_to has the same bytes then.
    inline bool CopyWhole(const fs::path& a_from, const fs::path& a_to)
    {
        std::error_code ec;
        fs::create_directories(a_to.parent_path(), ec);
        ec.clear();
        fs::copy_file(a_from, a_to, fs::copy_options::overwrite_existing, ec);
        const auto read = [](const fs::path& a_path) {
            std::ifstream in(a_path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), {});
        };
        return !ec && read(a_from) == read(a_to);
    }

    // Before the first write to a follower's preset: the edit gets its own files, copies of the preset. True: Jslot / Dds give them.
    inline bool BeginFollower(const std::string& a_name)
    {
        if (!g_apart || a_name.empty() || IsOwn(a_name) || IsFollower(a_name)) {
            return g_apart && IsFollower(a_name);
        }
        std::error_code ec;
        const auto      jslot = Jslot(a_name), dds = Dds(a_name);
        if (!CopyWhole(jslot, FollowerFile(jslot)) || (fs::exists(dds, ec) && !CopyWhole(dds, FollowerFile(dds)))) {
            fs::remove(FollowerFile(jslot), ec);
            return false;
        }
        fs::create_directories(FollowerFile(dds).parent_path(), ec);  // the face colours can come first now
        std::lock_guard lock(g_followerLock);
        g_followers.insert(util::Lower(a_name));
        return true;
    }

    // The same for an Erin preset file.
    inline bool BeginFollowerErin(const std::string& a_file)
    {
        const auto original = fs::path(kErinPresets) / PathOf(a_file);
        if (!g_apart || ErinPreset(a_file) != original) {
            return g_apart;
        }
        if (!CopyWhole(original, FollowerFile(original))) {
            return false;
        }
        std::lock_guard lock(g_followerLock);
        g_followerErins.insert(util::Lower(a_file));
        return true;
    }

    // The edits of a preset / an Erin preset file ("" = none) deleted: the originals count again. True if there were any.
    inline bool EndFollower(const std::string& a_name, const std::string& a_erin)
    {
        bool            had = false;
        std::error_code ec;
        std::lock_guard lock(g_followerLock);
        if (!a_name.empty() && g_followers.erase(util::Lower(a_name)) > 0) {
            had = true;
            fs::remove(FollowerFile(PathOf(a_name + ".jslot")), ec);
            fs::remove(FollowerFile(PathOf(a_name + ".dds")), ec);
        }
        if (!a_erin.empty() && g_followerErins.erase(util::Lower(a_erin)) > 0) {
            had = true;
            fs::remove(FollowerFile(PathOf(a_erin)), ec);
        }
        return had;
    }

    // At the game start, when Lazy Followers NG asks for edited looks (own folders in use): edits written over the presets by an
    // earlier version move to their own files, the originals come back from the backups. a_log(preset file, moved).
    inline void UseFollowerFolder(const std::function<void(const std::string&, bool)>& a_log)
    {
        if (!g_own) {
            return;
        }
        std::error_code ec;
        const auto      read = [](const fs::path& a_path) {
            std::ifstream in(a_path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), {});
        };
        for (const auto& path : BackedUp()) {
            const auto file = PathOf(path), backup = Backup(file), own = FollowerFile(file);
            const bool back = fs::exists(file, ec) && read(file) == read(backup);  // the last start got this far
            if (fs::exists(file, ec) && !back && !CopyWhole(file, own)) {
                a_log(path, false);
                continue;
            }
            if (const auto dds = fs::path(kOldColours) / PathOf(PathText(file.stem()) + ".dds");
                util::Lower(PathText(file.extension())) == ".jslot" && fs::exists(dds, ec) && !fs::exists(Backup(dds), ec) && !fs::exists(FollowerFile(dds), ec)) {
                CopyWhole(dds, FollowerFile(dds));  // face colours that were never edited
            }
            const bool ok = back || CopyWhole(backup, file);
            if (ok) {
                fs::remove(backup, ec);
            }
            a_log(path, ok);
        }
        std::lock_guard lock(g_followerLock);
        g_apart = true;
        g_followers.clear();
        g_followerErins.clear();
        for (fs::directory_iterator it(fs::path(kNewLooks) / kFollowers, ec), end; !ec && it != end; it.increment(ec)) {
            const auto ext = util::Lower(PathText(it->path().extension()));
            if (ext == ".jslot") {
                g_followers.insert(util::Lower(PathText(it->path().stem())));
            } else if (ext == ".ini") {
                g_followerErins.insert(util::Lower(PathText(it->path().filename())));
            }
        }
    }
}
