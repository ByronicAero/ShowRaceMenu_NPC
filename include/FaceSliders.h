#pragma once

// FaceSliders - which morphs of a chargen tri the game puts on a head for an NPC's face values (NPC_ NAM9 sliders, NAMA types). Checked
// against Skyrim's own NPCs: standard eyes + these morphs = the eyes in their finished heads. No game code (checked by tests\Tests.cpp).

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace FaceSliders
{
    // The morph below 0 and above 0 of each slider, in the game's order.
    inline constexpr std::array<std::pair<const char*, const char*>, 18> kNames{ { { "NoseShort", "NoseLong" }, { "NoseDown", "NoseUp" },
        { "JawUp", "JawDown" }, { "JawNarrow", "JawWide" }, { "JawBack", "JawForward" }, { "CheeksDown", "CheeksUp" }, { "CheeksIn", "CheeksOut" },
        { "EyesMoveDown", "EyesMoveUp" }, { "EyesMoveIn", "EyesMoveOut" }, { "BrowDown", "BrowUp" }, { "BrowIn", "BrowOut" },
        { "BrowBack", "BrowForward" }, { "LipMoveDown", "LipMoveUp" }, { "LipMoveIn", "LipMoveOut" }, { "ChinThin", "ChinWide" },
        { "ChinMoveUp", "ChinMoveDown" }, { "Overbite", "Underbite" }, { "EyesBack", "EyesForward" } } };
    inline constexpr std::array<const char*, 4> kTypes{ "NoseType", "BrowType", "EyesType", "LipType" };

    // Morph name + how much of it. A slider or type nobody set has a huge value: left out.
    inline std::vector<std::pair<std::string, float>> Morphs(const std::array<float, 19>& a_sliders, const std::array<std::uint32_t, 4>& a_types)
    {
        std::vector<std::pair<std::string, float>> out;
        for (std::size_t i = 0; i < kNames.size(); ++i) {
            const float value = a_sliders[i];
            if (value != 0.0f && std::fabs(value) < 100.0f) {  // false for a broken number
                out.emplace_back(value < 0.0f ? kNames[i].first : kNames[i].second, std::fabs(value));
            }
        }
        for (std::size_t i = 0; i < kTypes.size(); ++i) {
            if (a_types[i] < 1000) {
                out.emplace_back(std::format("{}{}", kTypes[i], a_types[i]), 1.0f);
            }
        }
        return out;
    }
}
