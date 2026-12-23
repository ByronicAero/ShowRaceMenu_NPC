#pragma once

// LookCache - the last few look files (.jslot), read and unpacked once: putting one look on asks for its file about ten times.
// No game code (checked by tests\Tests.cpp). Any thread; a file that was written again since is read again.

#include "TextUtil.h"

#include <nlohmann/json.hpp>

#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>

namespace LookCache
{
    // A look file: its text and what is in it. A file that is not there / not readable: "" and null.
    struct Look
    {
        std::string             text;
        nlohmann::ordered_json root;
    };

    struct Kept
    {
        std::filesystem::path           path;
        std::filesystem::file_time_type time;
        std::uintmax_t                  size = 0;
        std::shared_ptr<const Look>     look;
    };

    inline constexpr std::size_t kKeep = 8;
    inline std::mutex            g_lock;
    inline std::deque<Kept>      g_kept;  // the last used one first

    // The look file a_path. Never null.
    inline std::shared_ptr<const Look> Read(const std::filesystem::path& a_path)
    {
        std::error_code ec, tc;
        const auto      size = std::filesystem::file_size(a_path, ec);
        const auto      time = std::filesystem::last_write_time(a_path, tc);
        const bool      known = !ec && !tc;  // MO2 can hide a new file for a moment: read, but not kept
        if (known) {
            std::lock_guard lock(g_lock);
            for (auto it = g_kept.begin(); it != g_kept.end(); ++it) {
                if (it->path == a_path && it->time == time && it->size == size) {
                    auto kept = *it;
                    g_kept.erase(it);
                    g_kept.push_front(kept);
                    return kept.look;
                }
            }
        }
        auto look = std::make_shared<Look>();
        if (std::ifstream in(a_path, std::ios::binary); in) {
            look->text.assign(std::istreambuf_iterator<char>(in), {});
            look->root = nlohmann::ordered_json::parse(look->text, nullptr, false);
        }
        if (known && look->text.size() == size) {
            std::lock_guard lock(g_lock);
            std::erase_if(g_kept, [&](const Kept& a_kept) { return a_kept.path == a_path; });
            g_kept.push_front({ a_path, time, size, look });
            if (g_kept.size() > kKeep) {
                g_kept.pop_back();
            }
        }
        return look;
    }
}
