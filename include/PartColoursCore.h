#pragma once

// PartColours - the own colours of a beard and of eyebrows, and whether skin coloured hair takes the hair colour, as text. No game code: checked by tests\Tests.cpp.

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace PartColours
{
    // 0xRRGGBB in the scale of a hair colour record; none = the hair's colour.
    using Colour = std::optional<std::uint32_t>;

    struct Colours
    {
        Colour beard;
        Colour brows;
        bool   skinHair = false;  // a hair made with the skin's shader shows the hair colour: one was picked for it (PlainHair)

        bool any() const { return beard || brows || skinHair; }
        bool operator==(const Colours&) const = default;
    };

    inline std::string Text(const Colour& a_c) { return a_c ? std::format("{:06X}", *a_c & 0xFFFFFF) : std::string("-"); }

    // Six hex digits; anything else = none.
    inline Colour FromText(std::string_view a_text)
    {
        if (a_text.size() != 6) {
            return std::nullopt;
        }
        std::uint32_t value = 0;
        for (const char c : a_text) {
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (digit < 0) {
                return std::nullopt;
            }
            value = value << 4 | static_cast<std::uint32_t>(digit);
        }
        return value;
    }

    // "beard|brows", with "|hair" after it for skinHair, for the save.
    inline std::string Line(const Colours& a_c) { return Text(a_c.beard) + "|" + Text(a_c.brows) + (a_c.skinHair ? "|hair" : ""); }

    inline Colours FromLine(std::string_view a_line)
    {
        constexpr std::string_view kHair = "|hair";
        const bool                 hair = a_line.ends_with(kHair);
        if (hair) {
            a_line.remove_suffix(kHair.size());
        }
        const auto bar = a_line.find('|');
        return bar == std::string_view::npos ? Colours{} : Colours{ FromText(a_line.substr(0, bar)), FromText(a_line.substr(bar + 1)), hair };
    }
}
