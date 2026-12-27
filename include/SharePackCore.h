#pragma once

// SharePackCore - Export / Import of edited NPCs: the pack's list. No game code (checked by tests\Tests.cpp); src\SharePack.cpp
// does the rest.
//
// A pack is a folder, Data\SKSE\Plugins\ShowRaceMenuNPC\Shared\<pack>\: pack.json (which NPCs, which files), one .jslot per NPC, a
// .dds for the face colours that may be shared, and "Needed mods.txt". It can be a mod of its own in a mod manager.
// An imported look belongs to its pack: with the pack gone (its mod turned off) it is set aside, with the pack back it is used
// again (FollowPacks). An edit made here on top of it is no longer the pack's.
// Packs come from other people: every name and size in one is checked before it is used.

#include "LookFiles.h"

#include <nlohmann/json.hpp>

#include <optional>

namespace SharePack
{
    namespace fs = std::filesystem;

    inline constexpr const char*    kShared = "Data/SKSE/Plugins/ShowRaceMenuNPC/Shared";
    inline constexpr const char*    kList = "pack.json";
    inline constexpr const char*    kFromPack = "srmnpcFromPack";  // look file: the folder name of the pack it was imported from
    inline constexpr const char*    kOff = "Data/SKSE/Plugins/CharGen/ShowRaceMenuNPC/Backup/Packs off";  // looks whose pack is gone
    inline constexpr std::uintmax_t kMaxFile = 128u << 20;  // one file of a pack
    inline constexpr std::size_t    kMaxNpcs = 5000;

    // Where an NPC's face colours come from at the import.
    enum class Colours
    {
        kFile,  // the .dds in the pack
        kFace,  // the NPC's own face file of whoever imports it (the colours were never edited)
        kDraw,  // that file with the edited colours drawn on it (the original is another mod's picture: not in the pack)
    };

    struct Npc
    {
        std::string name;      // shown in the list
        std::string owner;     // "_<plugin>_<id>"
        std::string look;      // file names in the pack
        std::string dds;       // "" unless kFile
        std::string madeWith;  // the last plugin that changed the NPC where it was exported
        Colours     colours = Colours::kFace;
    };

    struct Pack
    {
        std::string      name;
        std::vector<Npc> npcs;
    };

    // a_text as a file / folder name: only plain letters, digits, space, - _ ( ) and dots inside it. "" when nothing is left.
    inline std::string SafeName(std::string_view a_text)
    {
        std::string out;
        for (const char c : a_text) {
            const auto u = static_cast<unsigned char>(c);
            if ((u < 128 && std::isalnum(u)) || c == ' ' || c == '-' || c == '_' || c == '(' || c == ')' || c == '.') {
                out += c;
            }
        }
        while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
            out.pop_back();
        }
        out.erase(0, out.find_first_not_of(" ."));
        if (out.size() > 60) {
            out.resize(60);
            while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
                out.pop_back();
            }
        }
        const auto stem = util::Lower(out.substr(0, out.find('.')));  // names Windows keeps for itself
        for (const char* taken : { "con", "prn", "aux", "nul" }) {
            if (stem == taken) {
                return {};
            }
        }
        return stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && std::isdigit(static_cast<unsigned char>(stem[3])) ? std::string() : out;
    }

    // A file name of a pack that is safe to open: no folders, one of the two endings.
    inline bool FileOk(const std::string& a_name, std::string_view a_ending)
    {
        return a_name.size() > a_ending.size() && SafeName(a_name) == a_name && a_name.find("..") == std::string::npos &&
               util::Lower(a_name).ends_with(a_ending);
    }

    // The FaceGen colours file a_path names: its plugin and the NPC's ID in it. None for any other file (a pack's text is not trusted).
    inline std::optional<std::pair<std::string, std::uint32_t>> FaceTintOf(const std::string& a_path)
    {
        constexpr std::string_view kFolder = "textures\\actors\\character\\facegendata\\facetint\\";
        auto                       low = util::Lower(a_path);
        std::ranges::replace(low, '/', '\\');
        if (!low.starts_with(kFolder) || low.find("..") != std::string::npos) {
            return std::nullopt;
        }
        const auto cut = low.find('\\', kFolder.size());
        const auto file = cut != std::string::npos ? low.substr(cut + 1) : std::string();
        if (cut == kFolder.size() || file.size() != 12 || !file.ends_with(".dds") || file.find_first_not_of("0123456789abcdef") != 8) {
            return std::nullopt;
        }
        return std::pair{ a_path.substr(kFolder.size(), cut - kFolder.size()), static_cast<std::uint32_t>(std::stoul(file.substr(0, 8), nullptr, 16)) };
    }

    // The face file the colours of a look were edited on: another NPC's when its preset was put on, else a_own (the NPC's).
    inline std::string EditedFace(const nlohmann::ordered_json& a_look, const std::string& a_own)
    {
        if (a_look.is_object() && a_look.contains("srmnpcBakedTint") && a_look["srmnpcBakedTint"].is_object()) {
            const auto& baked = a_look["srmnpcBakedTint"];
            if (baked.contains("file") && baked["file"].is_string() && FaceTintOf(baked["file"].get<std::string>())) {
                return baked["file"].get<std::string>();
            }
        }
        return a_own;
    }

    inline const char* Text(Colours a_colours) { return a_colours == Colours::kFile ? "file" : a_colours == Colours::kDraw ? "draw" : "face"; }

    // Text of any code page as JSON takes it (UTF-8): kept when it is UTF-8, else converted from the Windows code page.
    inline std::string Utf8(const std::string& a_text)
    {
        if (a_text.empty() || ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0) > 0) {
            return a_text;
        }
        const int    n = ::MultiByteToWideChar(CP_ACP, 0, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0);
        std::wstring wide(static_cast<std::size_t>((std::max)(n, 0)), L'\0');
        ::MultiByteToWideChar(CP_ACP, 0, a_text.data(), static_cast<int>(a_text.size()), wide.data(), n);
        const int   m = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), n, nullptr, 0, nullptr, nullptr);
        std::string out(static_cast<std::size_t>((std::max)(m, 0)), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), n, out.data(), m, nullptr, nullptr);
        return out;
    }

    // pack.json of a_pack.
    inline std::string ListText(const Pack& a_pack)
    {
        auto npcs = nlohmann::ordered_json::array();
        for (const auto& n : a_pack.npcs) {
            nlohmann::ordered_json e{ { "name", Utf8(n.name) }, { "npc", Utf8(n.owner) }, { "look", n.look }, { "colours", Text(n.colours) },
                { "madeWith", Utf8(n.madeWith) } };
            if (n.colours == Colours::kFile) {
                e["dds"] = n.dds;
            }
            npcs.push_back(std::move(e));
        }
        return nlohmann::ordered_json{ { "format", 1 }, { "name", Utf8(a_pack.name) }, { "npcs", std::move(npcs) } }.dump(2);
    }

    // Read back; NPCs with anything unusable in their entry are left out. None: not a pack, or made by a newer format.
    inline std::optional<Pack> ReadList(const std::string& a_text)
    {
        const auto root = nlohmann::json::parse(a_text, nullptr, false);
        auto       text = [](const nlohmann::json& a_in, const char* a_key) {
            return a_in.contains(a_key) && a_in[a_key].is_string() ? a_in[a_key].get<std::string>() : std::string();
        };
        if (!root.is_object() || !root.contains("format") || !root["format"].is_number_integer() || root["format"].get<int>() != 1 ||
            !root.contains("npcs") || !root["npcs"].is_array()) {
            return std::nullopt;
        }
        Pack pack{ text(root, "name"), {} };
        for (const auto& e : root["npcs"]) {
            if (!e.is_object() || pack.npcs.size() >= kMaxNpcs) {
                continue;
            }
            Npc        n{ text(e, "name"), text(e, "npc"), text(e, "look"), {}, text(e, "madeWith"), Colours::kFace };
            const auto colours = text(e, "colours");
            if (colours == "file") {
                n.colours = Colours::kFile;
                n.dds = text(e, "dds");
            } else if (colours == "draw") {
                n.colours = Colours::kDraw;
            }
            if (n.owner.starts_with('_') && LookFiles::HasOwnSuffix(n.owner) && FileOk(n.look, ".jslot") &&
                (n.colours != Colours::kFile || FileOk(n.dds, ".dds"))) {
                pack.npcs.push_back(std::move(n));
            }
        }
        return pack;
    }

    // The plugins a look needs (names as in the look): head parts, skin texture, race, the NPC's own plugin and a_madeWith.
    // The game's own files are left out.
    inline std::set<std::string> NeededMods(const nlohmann::ordered_json& a_look, const std::string& a_owner, const std::string& a_madeWith)
    {
        std::map<std::string, std::string> mods;  // lower case -> name
        auto                               add = [&](std::string a_name) {
            a_name = a_name.substr(0, a_name.find('|'));
            const auto low = util::Lower(a_name);
            if (low.size() < 5 || (!low.ends_with(".esp") && !low.ends_with(".esm") && !low.ends_with(".esl"))) {
                return;
            }
            for (const char* own : { "skyrim.esm", "update.esm", "dawnguard.esm", "hearthfires.esm", "dragonborn.esm" }) {
                if (low == own) {
                    return;
                }
            }
            mods.try_emplace(low, a_name);
        };
        auto text = [&](const nlohmann::ordered_json& a_in, const char* a_key) {
            if (a_in.is_object() && a_in.contains(a_key) && a_in[a_key].is_string()) {
                add(a_in[a_key].get<std::string>());
            }
        };
        if (a_look.is_object()) {
            if (a_look.contains("headParts") && a_look["headParts"].is_array()) {
                for (const auto& part : a_look["headParts"]) {
                    text(part, "formIdentifier");
                }
            }
            if (a_look.contains("actor")) {
                text(a_look["actor"], "headTexture");
            }
            if (a_look.contains("srmnpcSexRace")) {
                text(a_look["srmnpcSexRace"], "race");
            }
        }
        if (LookFiles::HasOwnSuffix(a_owner) && a_owner.size() > 8) {
            add(a_owner.substr(1, a_owner.size() - 8));
        }
        add(a_madeWith);
        std::set<std::string> out;
        for (const auto& [low, name] : mods) {
            out.insert(name);
        }
        return out;
    }

    // The bytes of a file of the pack in a_folder ("" = not there / too big).
    inline std::string Read(const fs::path& a_folder, const std::string& a_name)
    {
        std::error_code ec;
        const auto      file = a_folder / PathOf(a_name);
        if (const auto size = fs::file_size(file, ec); ec || size > kMaxFile) {
            return {};
        }
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }

    // The pack a look (.jslot text) was imported from, "" = none.
    inline std::string PackOf(const std::string& a_text)
    {
        if (a_text.find(kFromPack) == std::string::npos) {
            return {};
        }
        const auto root = nlohmann::json::parse(a_text, nullptr, false);
        return root.is_object() && root.contains(kFromPack) && root[kFromPack].is_string() ? root[kFromPack].get<std::string>() : std::string();
    }

    // At the game start, before the looks are listed: imported looks whose pack is gone are set aside, the ones whose pack is back
    // return - unless the NPC was reset (a_reset(owner): then they are deleted) or has another look by now.
    // a_log(file name, true = in use again / false = set aside).
    inline void FollowPacks(const std::function<bool(const std::string&)>& a_reset, const std::function<void(const std::string&, bool)>& a_log)
    {
        struct Look
        {
            std::string stem, owner, pack;
        };
        auto looksIn = [](const char* a_folder) {
            std::vector<Look> out;
            std::error_code   ec;
            for (fs::directory_iterator it(a_folder, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code fc;
                if (!it->is_regular_file(fc) || util::Lower(PathText(it->path().extension())) != ".jslot") {
                    continue;
                }
                std::ifstream     in(it->path(), std::ios::binary);
                const std::string text(std::istreambuf_iterator<char>(in), {});
                out.push_back({ PathText(it->path().stem()), util::Lower(LookFiles::OwnerSuffix(text)), PackOf(text) });
            }
            return out;
        };
        auto here = [](const std::string& a_pack) {
            std::error_code ec;
            return SafeName(a_pack) == a_pack && fs::exists(fs::path(kShared) / PathOf(a_pack) / kList, ec);
        };
        // both files or none, the colours first
        auto move = [](const std::string& a_stem, const fs::path& a_fromLook, const fs::path& a_fromDds, const fs::path& a_toLook, const fs::path& a_toDds) {
            const auto look = PathOf(a_stem + ".jslot"), dds = PathOf(a_stem + ".dds");
            if (!LookFiles::Move(a_fromDds / dds, a_toDds / dds)) {
                return false;
            }
            if (!LookFiles::Move(a_fromLook / look, a_toLook / look)) {
                LookFiles::Move(a_toDds / dds, a_fromDds / dds);
                return false;
            }
            return true;
        };
        std::set<std::string> used;  // NPCs that have a look
        std::error_code       ec;
        for (const auto& look : looksIn(LookFiles::kNewLooks)) {
            if (look.pack.empty() || here(look.pack)) {
                used.insert(look.owner);
                continue;
            }
            for (const char* ending : { ".jslot", ".dds" }) {  // an older one set aside under the same name
                fs::remove(fs::path(kOff) / PathOf(look.stem + ending), ec);
            }
            if (move(look.stem, LookFiles::kNewLooks, LookFiles::kNewColours, kOff, kOff)) {
                a_log(look.stem, false);
            } else {
                used.insert(look.owner);
            }
        }
        for (const auto& look : looksIn(kOff)) {
            if (!look.owner.empty() && a_reset(look.owner)) {
                for (const char* ending : { ".jslot", ".dds" }) {
                    fs::remove(fs::path(kOff) / PathOf(look.stem + ending), ec);
                }
            } else if (here(look.pack) && !used.contains(look.owner) && move(look.stem, kOff, kOff, LookFiles::kNewLooks, LookFiles::kNewColours)) {
                used.insert(look.owner);
                a_log(look.stem, true);
            }
        }
    }
}
