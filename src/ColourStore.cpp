// ColourStore - see ColourStore.h. The save names come from RaceSwitch\SaveRecords.cpp (co-save records); LookPack's background thread
// fills the store and cleans it.

#include "ColourStore.h"

#include "GlobalLooks.h"

#include "ColourStoreCore.h"
#include "LookFiles.h"
#include "Util.h"

#include <DirectXTex.h>

#include <fstream>
#include <map>
#include <mutex>

namespace ColourStore
{
    namespace
    {
        constexpr std::uint32_t kSaveId = 'SRMN';  // this plugin's part of a co-save (RaceSwitch\SaveRecords.cpp)
        constexpr const char*   kFolders = "Data/Textures/CharGen/ShowRaceMenuNPC/Saved/saves.json";  // save folder -> numbers its saves name

        struct Known
        {
            std::uintmax_t     size = 0;
            fs::file_time_type time;
            Ref                ref;
        };
        std::mutex                   g_lock;   // guards g_known
        std::map<std::string, Known> g_known;  // file -> its contents, as of size + time
        std::mutex                   g_write;  // one file into the store at a time

        // A whole file (empty: not readable).
        std::vector<char> Read(const fs::path& a_file)
        {
            std::error_code   ec;
            const auto        size = fs::file_size(a_file, ec);
            std::ifstream     in(a_file, std::ios::binary);
            std::vector<char> out(ec || !in ? 0 : static_cast<std::size_t>(size));
            if (!out.empty() && !in.read(out.data(), static_cast<std::streamsize>(out.size()))) {
                out.clear();
            }
            return out;
        }

        std::mutex g_folders;  // one use of saves.json at a time

        using Folders = std::map<std::string, std::set<std::uint64_t>>;

        // saves.json. False: it is damaged.
        bool ReadFolders(Folders& a_out)
        {
            std::ifstream in(kFolders, std::ios::binary);
            if (!in) {
                return true;  // none yet
            }
            const auto root = nlohmann::json::parse(in, nullptr, false);
            if (!root.is_object()) {
                return false;
            }
            for (const auto& [name, ids] : root.items()) {
                auto& to = a_out[FolderKey(name)];  // the first version wrote the path itself
                for (const auto& id : ids) {
                    if (!id.is_number_unsigned()) {
                        return false;
                    }
                    to.insert(id.get<std::uint64_t>());
                }
            }
            return true;
        }

        bool WriteFolders(const Folders& a_folders)
        {
            std::error_code ec;
            const auto      part = fs::path(std::string(kFolders) + ".part");
            std::ofstream   out(part, std::ios::binary | std::ios::trunc);
            out << nlohmann::json(a_folders).dump();
            out.close();
            if (!out) {
                return false;
            }
            fs::rename(part, kFolders, ec);
            return !ec;
        }
    }

    std::optional<Ref> Of(const fs::path& a_file)
    {
        std::error_code ec, tc;
        const auto      size = fs::file_size(a_file, ec);
        const auto      time = fs::last_write_time(a_file, tc);
        if (ec || tc || size == 0) {
            return std::nullopt;
        }
        const auto key = util::Lower(PathText(a_file));
        {
            std::lock_guard lock(g_lock);
            if (const auto it = g_known.find(key); it != g_known.end() && it->second.size == size && it->second.time == time) {
                return it->second.ref;
            }
        }
        const auto data = Read(a_file);
        if (data.size() != size) {
            return std::nullopt;
        }
        const Ref       ref{ ContentId(data.data(), data.size()), size };
        std::lock_guard lock(g_lock);
        g_known[key] = { size, time, ref };
        return ref;
    }

    std::optional<Ref> Keep(const fs::path& a_file)
    {
        const auto ref = Of(a_file);
        if (!ref) {
            return std::nullopt;
        }
        std::lock_guard lock(g_write);
        std::error_code ec;
        const auto      to = fs::path(kFolder) / FileName(ref->id);
        if (fs::file_size(to, ec) == ref->size && !ec) {
            if (fs::file_time_type::clock::now() - fs::last_write_time(to, ec) > std::chrono::hours(24)) {
                fs::last_write_time(to, fs::file_time_type::clock::now(), ec);  // used (Clean)
            }
            return ref;
        }
        fs::create_directories(kFolder, ec);
        // Under another name first: a half copied file never has a stored file's name
        const auto part = fs::path(kFolder) / (FileName(ref->id) + ".part");
        const auto data = Read(a_file);
        if (data.size() != ref->size || ContentId(data.data(), data.size()) != ref->id) {
            return std::nullopt;  // written to meanwhile
        }
        {
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            out.close();
            if (!out) {
                fs::remove(part, ec);
                return std::nullopt;
            }
        }
        fs::rename(part, to, ec);
        if (ec || fs::file_size(to, ec) != ref->size || ec) {
            logger::warn("ColourStore: {} not stored ({}) - it goes into the save itself", PathText(a_file), ec.message());
            return std::nullopt;
        }
        logger::info("ColourStore: {} stored for saves as {} ({} KB)", PathText(a_file), PathText(to.filename()), ref->size / 1024);
        return ref;
    }

    fs::path Find(const Ref& a_ref)
    {
        std::error_code ec;
        const auto      file = fs::path(kFolder) / FileName(a_ref.id);
        return fs::file_size(file, ec) == a_ref.size && !ec ? file : fs::path{};
    }

    bool WritePlain(const fs::path& a_file, const std::string& a_jslot)
    {
        using namespace DirectX;
        std::uint32_t color = 0xFFC8B4A0;  // a middle skin colour when the look does not say
        try {
            const auto root = nlohmann::json::parse(a_jslot, nullptr, false);
            if (root.is_object() && root.contains("tintInfo") && root["tintInfo"].is_array()) {
                for (const auto& tint : root["tintInfo"]) {
                    if (tint.is_object() && tint.value("index", -1) == 0 && tint.contains("color") && tint["color"].is_number_integer()) {
                        color = static_cast<std::uint32_t>(tint["color"].get<std::int64_t>());
                        break;
                    }
                }
            }
        } catch (const std::exception&) {
        }
        ScratchImage image;
        Blob         file;
        if (FAILED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, 64, 64, 1, 1))) {
            return false;
        }
        for (std::size_t i = 0; i + 3 < image.GetPixelsSize(); i += 4) {
            image.GetPixels()[i] = static_cast<std::uint8_t>(color >> 16);
            image.GetPixels()[i + 1] = static_cast<std::uint8_t>(color >> 8);
            image.GetPixels()[i + 2] = static_cast<std::uint8_t>(color);
            image.GetPixels()[i + 3] = 255;
        }
        if (FAILED(SaveToDDSMemory(*image.GetImage(0, 0, 0), DDS_FLAGS_NONE, file))) {
            return false;
        }
        std::error_code ec;
        fs::create_directories(a_file.parent_path(), ec);
        std::ofstream out(a_file, std::ios::binary | std::ios::trunc);
        out.write(static_cast<const char*>(file.GetBufferPointer()), static_cast<std::streamsize>(file.GetBufferSize()));
        return static_cast<bool>(out);
    }

    void NoteSaved(const std::vector<Ref>& a_refs)
    {
        static std::set<std::uint64_t> noted;  // in this run
        std::lock_guard                lock(g_folders);
        if (std::ranges::all_of(a_refs, [](const Ref& a_r) { return noted.contains(a_r.id); })) {
            return;
        }
        std::string why;
        const auto  saves = util::SaveFolders(why);
        Folders     folders;
        if (saves.empty() || !ReadFolders(folders)) {
            logger::info("ColourStore: this save's face colours not noted for the clean-up ({})", saves.empty() ? why : "saves.json is damaged");
            return;  // Clean deletes nothing then either
        }
        for (const auto& folder : saves) {
            for (const auto& r : a_refs) {
                folders[FolderKey(util::Lower(PathText(folder)))].insert(r.id);
            }
        }
        if (WriteFolders(folders)) {
            for (const auto& r : a_refs) {
                noted.insert(r.id);
            }
        }
    }

    void Clean(int a_days)
    {
        std::error_code ec;
        if (!fs::is_directory(kFolder, ec)) {
            return;
        }
        std::lock_guard         lock(g_folders);
        std::string why;
        const auto  places = util::SaveFolders(why);
        if (places.empty()) {
            logger::info("ColourStore: no saves found ({}) - no stored face colours deleted", why);
            return;
        }
        // Every save folder played with (MO2 profiles can have their own) and what its saves name
        Folders folders;
        if (!ReadFolders(folders)) {
            logger::warn("ColourStore: {} is damaged - no stored face colours deleted", kFolders);
            return;
        }
        std::size_t saves = 0;
        for (const auto& folder : places) {
            std::set<std::uint64_t> now;
            std::size_t             here = 0;
            if (!IdsInFolder(folder, kSaveId, now, here) || here == 0) {
                logger::info("ColourStore: the saves could not all be read (stopped at number {}) - no stored face colours deleted", saves + here);
                return;
            }
            saves += here;
            const auto path = util::Lower(PathText(folder));
            const auto key = FolderKey(path);
            if (path.find("__mo_saves") != std::string::npos) {  // MO2 shows each profile's own saves under this one name: all of them stay
                now.insert(folders[key].begin(), folders[key].end());
            }
            folders[key] = now;
        }
        if (!WriteFolders(folders)) {
            logger::warn("ColourStore: {} not written - no stored face colours deleted", kFolders);
            return;
        }
        std::set<std::uint64_t> used;
        for (const auto& [name, ids] : folders) {
            used.insert(ids.begin(), ids.end());
        }
        // The looks on the drive now: the next save names them (Full Global: no new save names any)
        for (const auto& name : GlobalLooks::On() ? std::vector<std::string>() : LookFiles::Names(true)) {
            if (const auto ref = Of(LookFiles::Dds(name))) {
                used.insert(ref->id);
            }
        }
        const auto gone = DeleteUnused(kFolder, used, std::chrono::hours(24 * a_days));
        logger::info("ColourStore: {} save(s) checked, {} face colour file(s) in use, {} unused one(s) deleted", saves, used.size(), gone);
        if (fs::is_directory(kFolder, ec) && used.empty() && std::ranges::none_of(fs::directory_iterator(kFolder, ec), [](const auto& a_f) {
                return IdOfName(PathText(a_f.path().filename())) != 0;
            })) {
            fs::remove(kFolders, ec);  // nothing stored: no folder either
            fs::remove(kFolder, ec);
        }
    }
}
