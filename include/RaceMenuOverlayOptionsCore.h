#pragma once

// RaceMenuOverlayOptionsCore - the numbers of RaceMenu's paint slots a user picked: as text for the settings file, and which one counts.
// No game code: checked by tests\Tests.cpp.

#include <algorithm>
#include <array>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>

namespace RaceMenuOverlayOptions
{
    inline constexpr std::size_t kParts = 4;     // Body, Hands, Feet, Face
    inline constexpr int         kMost = 127;    // RaceMenu's own limit
    using Numbers = std::array<int, kParts>;
    using Picks = std::array<std::optional<int>, kParts>;  // none: RaceMenu's own number

    // "12 - 6 -" -> the picks. Anything that is no number from 1 to 127 is no pick.
    inline Picks FromText(std::string_view a_text)
    {
        Picks out;
        for (auto& pick : out) {
            a_text.remove_prefix(std::min(a_text.find_first_not_of(' '), a_text.size()));
            const auto word = a_text.substr(0, a_text.find(' '));
            a_text.remove_prefix(word.size());
            int        value = 0;
            const auto end = word.data() + word.size();
            if (const auto read = std::from_chars(word.data(), end, value); !word.empty() && read.ec == std::errc() && read.ptr == end && value >= 1 && value <= kMost) {
                pick = value;
            }
        }
        return out;
    }

    // The picks as text; empty: none.
    inline std::string ToText(const Picks& a_picks)
    {
        if (std::ranges::none_of(a_picks, [](const auto& a_pick) { return a_pick.has_value(); })) {
            return {};
        }
        std::string out;
        for (const auto& pick : a_picks) {
            out += (out.empty() ? "" : " ") + (pick ? std::to_string(*pick) : std::string("-"));
        }
        return out;
    }

    // What counts: the pick, else RaceMenu's own number, which is also the lowest. A part RaceMenu has turned off (0) stays off.
    inline Numbers Wanted(const Picks& a_picks, const Numbers& a_own)
    {
        Numbers out = a_own;
        for (std::size_t i = 0; i < kParts; ++i) {
            if (a_picks[i] && a_own[i] > 0) {
                out[i] = std::max(*a_picks[i], a_own[i]);
            }
        }
        return out;
    }
}
