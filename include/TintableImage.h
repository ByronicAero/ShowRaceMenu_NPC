#pragma once

// TintableImage - a hair tint multiplies the texture, so a black one (lashes) stays black in every colour. Here its pixels get the
// brightness that shows a hair colour as it is. No game code: checked by tests\Tests.cpp.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace TintableImage
{
    // How bright the visible pixels are, 0 .. 1 (RGBA, 8 bit; the more a pixel covers, the more it counts).
    inline double Brightness(std::span<const std::uint8_t> a_rgba)
    {
        double sum = 0.0, weight = 0.0;
        for (std::size_t i = 0; i + 3 < a_rgba.size(); i += 4) {
            const double alpha = a_rgba[i + 3];
            sum += alpha * std::max({ a_rgba[i], a_rgba[i + 1], a_rgba[i + 2] });
            weight += alpha;
        }
        return weight > 0.0 ? sum / weight / 255.0 : 1.0;
    }

    // Too dark to show a colour.
    inline bool TooDark(double a_brightness) { return a_brightness < 0.12; }

    // Black becomes the middle grey (the tint is twice the colour, so that is the colour itself), highlights stay brighter. What is see-through stays.
    inline void Brighten(std::span<std::uint8_t> a_rgba)
    {
        for (std::size_t i = 0; i + 3 < a_rgba.size(); i += 4) {
            const int grey = 128 + std::max({ a_rgba[i], a_rgba[i + 1], a_rgba[i + 2] }) / 2;
            a_rgba[i] = a_rgba[i + 1] = a_rgba[i + 2] = static_cast<std::uint8_t>(std::min(grey, 255));
        }
    }
}
