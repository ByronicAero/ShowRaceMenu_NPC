#pragma once

// FitsHead - the head's points next to a point of a beard or scar, and whether moving such a part brings it closer to the head under it.
// No game code: checked by tests\Tests.cpp.

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace FitsHead
{
    // A head's points sorted into boxes: the nearest ones to a place are found without going through all of them.
    class Near
    {
    public:
        template <std::size_t N>
        using Found = std::array<std::pair<float, std::size_t>, N>;  // squared distance + index, nearest first; FLT_MAX = none

        template <class Points>
        explicit Near(const Points& a_points)
        {
            _points.reserve(a_points.size());
            for (const auto& p : a_points) {
                const bool fine = std::isfinite(p.x + p.y + p.z);
                _points.push_back({ fine ? p.x : 0.0f, fine ? p.y : 0.0f, fine ? p.z : 0.0f });
            }
            if (_points.empty()) {
                return;
            }
            Place high = _points.front();
            _low = high;
            for (const auto& p : _points) {
                for (std::size_t a = 0; a < 3; ++a) {
                    _low[a] = std::min(_low[a], p[a]);
                    high[a] = std::max(high[a], p[a]);
                }
            }
            const float widest = std::max({ high[0] - _low[0], high[1] - _low[1], high[2] - _low[2] });
            _box = std::max(1.0f, widest / 48.0f);
            for (std::size_t a = 0; a < 3; ++a) {
                _count[a] = static_cast<int>((high[a] - _low[a]) / _box) + 1;
            }
            _boxes.resize(static_cast<std::size_t>(_count[0]) * _count[1] * _count[2]);
            for (std::size_t i = 0; i < _points.size(); ++i) {
                const auto b = BoxOf(_points[i]);
                _boxes[Index(b[0], b[1], b[2])].push_back(i);
            }
        }

        // The N points nearest to that place.
        template <std::size_t N>
        Found<N> Nearest(float a_x, float a_y, float a_z) const
        {
            Found<N> best;
            best.fill({ FLT_MAX, 0 });
            if (_points.empty() || !std::isfinite(a_x + a_y + a_z)) {
                return best;
            }
            const Place at{ a_x, a_y, a_z };
            const auto  mid = BoxOf(at);
            const int   last = std::max({ _count[0], _count[1], _count[2] });
            for (int ring = 0; ring <= last; ++ring) {
                for (int x = std::max(0, mid[0] - ring); x <= std::min(_count[0] - 1, mid[0] + ring); ++x) {
                    for (int y = std::max(0, mid[1] - ring); y <= std::min(_count[1] - 1, mid[1] + ring); ++y) {
                        const bool side = std::abs(x - mid[0]) == ring || std::abs(y - mid[1]) == ring;
                        const int  step = side || ring == 0 ? 1 : 2 * ring;  // inside the ring only its two ends are new
                        for (int z = mid[2] - ring; z <= mid[2] + ring; z += step) {
                            if (z < 0 || z >= _count[2]) {
                                continue;
                            }
                            for (const auto i : _boxes[Index(x, y, z)]) {
                                const float dx = _points[i][0] - at[0], dy = _points[i][1] - at[1], dz = _points[i][2] - at[2];
                                if (const float dist = dx * dx + dy * dy + dz * dz; dist < best[N - 1].first) {
                                    best[N - 1] = { dist, i };
                                    std::ranges::sort(best);
                                }
                            }
                        }
                    }
                }
                // Everything in the boxes further out is at least this far away
                const float reach = static_cast<float>(ring) * _box;
                if (best[N - 1].first <= reach * reach) {
                    break;
                }
            }
            return best;
        }

    private:
        using Place = std::array<float, 3>;

        std::array<int, 3> BoxOf(const Place& a_at) const
        {
            std::array<int, 3> out{};
            for (std::size_t a = 0; a < 3; ++a) {
                out[a] = static_cast<int>(std::clamp((a_at[a] - _low[a]) / _box, 0.0f, static_cast<float>(_count[a] - 1)));
            }
            return out;
        }

        std::size_t Index(int a_x, int a_y, int a_z) const { return (static_cast<std::size_t>(a_x) * _count[1] + a_y) * _count[2] + a_z; }

        std::vector<Place>                    _points;
        std::vector<std::vector<std::size_t>> _boxes;
        Place                                 _low{};
        float                                 _box = 1.0f;
        std::array<int, 3>                    _count{ 1, 1, 1 };
    };

    // The points a_from sit closer to the points a_head (on average, to the nearest one) after a_moves than before.
    template <class Points>
    bool Closer(const Points& a_from, const Points& a_moves, const Points& a_head)
    {
        if (a_from.empty() || a_from.size() != a_moves.size() || a_head.empty()) {
            return false;
        }
        const Near head(a_head);
        double     before = 0.0, after = 0.0;
        for (std::size_t i = 0; i < a_from.size(); ++i) {
            const auto& p = a_from[i];
            const auto& m = a_moves[i];
            before += std::sqrt(head.Nearest<1>(p.x, p.y, p.z)[0].first);
            after += std::sqrt(head.Nearest<1>(p.x + m.x, p.y + m.y, p.z + m.z)[0].first);
        }
        return after < before;
    }
}
