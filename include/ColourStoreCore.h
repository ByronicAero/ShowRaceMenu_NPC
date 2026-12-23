#pragma once

// ColourStoreCore - the parts of the face colour store that need no game: the number a file is kept under, which of them a
// save's .skse names, and which stored files nothing needs any more. Checked by tests\Tests.cpp.

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace ColourStore
{
    namespace fs = std::filesystem;

    constexpr std::uint32_t kReferenceRecord = 'PREF';  // in the co-save: path (length, bytes), content number, size

    // The number of a file's contents: every byte counts.
    inline std::uint64_t ContentId(const char* a_data, std::size_t a_size)
    {
        constexpr std::uint64_t k1 = 0x9E3779B185EBCA87ull, k2 = 0xC2B2AE3D27D4EB4Full;
        std::uint64_t           h = k1 ^ (a_size * k2);
        const auto              mix = [&h](std::uint64_t a_word) {
            a_word *= k2;
            a_word = (a_word << 31) | (a_word >> 33);
            h ^= a_word * k1;
            h = ((h << 27) | (h >> 37)) * k1 + 0x85EBCA77C2B2AE63ull;
        };
        std::size_t i = 0;
        for (; i + 8 <= a_size; i += 8) {
            std::uint64_t word = 0;
            std::memcpy(&word, a_data + i, 8);
            mix(word);
        }
        std::uint64_t rest = 0;
        if (i < a_size) {
            std::memcpy(&rest, a_data + i, a_size - i);
            mix(rest);
        }
        h ^= h >> 33;
        h *= k2;
        h ^= h >> 29;
        return h ? h : 1;  // 0 = none
    }

    // How a save folder (its path in lower case) is named in saves.json: a number, because the path holds the Windows user name. A name
    // that is one already stays as it is.
    inline std::string FolderKey(const std::string& a_folder)
    {
        return a_folder.find_first_of("\\/:") == std::string::npos ? a_folder : std::format("{:016x}", ContentId(a_folder.data(), a_folder.size()));
    }

    // A stored file's name.
    inline std::string FileName(std::uint64_t a_id) { return std::format("{:016x}.dds", a_id); }

    // The content number in a stored file's name (0: not one).
    inline std::uint64_t IdOfName(const std::string& a_name)
    {
        if (a_name.size() != 20 || !a_name.ends_with(".dds") || a_name.find_first_not_of("0123456789abcdef") != 16) {
            return 0;
        }
        return std::strtoull(a_name.substr(0, 16).c_str(), nullptr, 16);
    }

    // The content numbers the save file a_skse names in a_plugin's part, added to a_out. False: the file is not as expected
    // (being written, another format) - then nothing may be deleted. Only the record heads are read.
    inline bool IdsInSave(const fs::path& a_skse, std::uint32_t a_plugin, std::set<std::uint64_t>& a_out)
    {
        std::error_code ec;
        const auto      size = fs::file_size(a_skse, ec);
        std::ifstream   in(a_skse, std::ios::binary);
        const auto      read = [&in](auto& a_value) { return static_cast<bool>(in.read(reinterpret_cast<char*>(&a_value), sizeof(a_value))); };
        std::uint32_t   head[5]{};  // 'SKSE' as written, format, SKSE version, game version, parts
        if (ec || !in || !read(head) || std::memcmp(head, "SKSE", 4) != 0 || head[1] != 1) {
            return false;
        }
        for (std::uint32_t p = 0; p < head[4]; ++p) {
            std::uint32_t part[3]{};  // plugin, records, length
            if (!read(part)) {
                return false;
            }
            const auto end = static_cast<std::uint64_t>(in.tellg()) + part[2];
            if (end > size) {
                return false;
            }
            for (std::uint32_t r = 0; part[0] == a_plugin && r < part[1]; ++r) {
                std::uint32_t record[3]{};  // type, version, length
                if (!read(record)) {
                    return false;
                }
                const auto next = static_cast<std::uint64_t>(in.tellg()) + record[2];
                if (next > end) {
                    return false;
                }
                if (record[0] == kReferenceRecord) {
                    std::uint32_t length = 0;
                    std::uint64_t id = 0;
                    if (!read(length) || length > record[2] || !in.seekg(length, std::ios::cur) || !read(id)) {
                        return false;
                    }
                    a_out.insert(id);
                }
                in.seekg(static_cast<std::streamoff>(next));
            }
            in.seekg(static_cast<std::streamoff>(end));
        }
        return static_cast<bool>(in);
    }

    // The same for every .skse in a_folder. a_saves = how many there are.
    inline bool IdsInFolder(const fs::path& a_folder, std::uint32_t a_plugin, std::set<std::uint64_t>& a_out, std::size_t& a_saves)
    {
        std::error_code ec;
        a_saves = 0;
        for (fs::directory_iterator it(a_folder, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() == L".skse") {
                ++a_saves;
                if (!IdsInSave(it->path(), a_plugin, a_out)) {
                    return false;
                }
            }
        }
        return !ec;
    }

    // Stored files in a_store that a_used does not name and that nobody used for a_age: deleted. Returns their number.
    inline std::size_t DeleteUnused(const fs::path& a_store, const std::set<std::uint64_t>& a_used, std::chrono::hours a_age)
    {
        std::error_code       ec;
        std::vector<fs::path> gone;
        for (fs::directory_iterator it(a_store, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code fec;
            const auto      id = IdOfName(it->path().filename().string());
            const auto      time = fs::last_write_time(it->path(), fec);
            if (id != 0 && !fec && !a_used.contains(id) && fs::file_time_type::clock::now() - time >= a_age) {
                gone.push_back(it->path());
            }
        }
        std::size_t count = 0;
        for (const auto& file : gone) {
            count += fs::remove(file, ec) ? 1 : 0;
        }
        return count;
    }
}
