#pragma once

// TriMove - one movement of a .tri file added to the points of a face. No game code: checked by tests\Tests.cpp.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace TriMove
{
    // a_points: x, y, z of each point. a_moves: as in the file, three 16 bit numbers for each point. a_scale: the file's scale of this
    // movement times how far the slider goes (negative: back). Returns the largest step of one number; 0 and nothing done: sizes differ.
    inline float Add(std::span<float> a_points, const std::vector<char>& a_moves, float a_scale)
    {
        if (a_moves.size() != a_points.size() * sizeof(std::int16_t)) {
            return 0.0f;
        }
        float most = 0.0f;
        for (std::size_t i = 0; i < a_points.size(); ++i) {
            std::int16_t move = 0;
            std::memcpy(&move, a_moves.data() + i * sizeof(move), sizeof(move));
            const float step = static_cast<float>(move) * a_scale;
            a_points[i] += step;
            most = std::max(most, std::abs(step));
        }
        return most;
    }
}
