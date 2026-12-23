#pragma once

// EyeMatch - how a saved eye placement goes onto an eye mesh: the mesh it was measured on takes it point by point (SameMesh),
// any other one a smooth move per eye (Fit). No game code (checked by tests\Tests.cpp).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace EyeMatch
{
    using Point = std::array<float, 3>;

    // a_verts is the mesh the points were measured on, vertex for vertex: the same count, and each eye has the same form once
    // both are centred. The eyes may sit elsewhere or be a bit bigger / smaller (face sliders): then each vertex takes its own
    // point. The nearest point would be a neighbour's, whose other move bends the eyeball.
    inline bool SameMesh(const std::vector<Point>& a_points, const std::vector<Point>& a_verts)
    {
        if (a_points.empty() || a_points.size() != a_verts.size()) {
            return false;
        }
        std::array<Point, 2>       midP{}, midV{};  // left / right eye
        std::array<std::size_t, 2> count{};
        for (std::size_t i = 0; i < a_points.size(); ++i) {
            const std::size_t eye = a_points[i][0] < 0.0f ? 0 : 1;
            ++count[eye];
            for (std::size_t k = 0; k < 3; ++k) {
                midP[eye][k] += a_points[i][k];
                midV[eye][k] += a_verts[i][k];
            }
        }
        double off = 0.0, size = 0.0;
        for (std::size_t i = 0; i < a_points.size(); ++i) {
            const std::size_t eye = a_points[i][0] < 0.0f ? 0 : 1;
            for (std::size_t k = 0; k < 3; ++k) {
                const double p = a_points[i][k] - midP[eye][k] / static_cast<float>(count[eye]);
                const double v = a_verts[i][k] - midV[eye][k] / static_cast<float>(count[eye]);
                off += (p - v) * (p - v);
                size += p * p;
            }
        }
        return off < 0.25 * size;  // on average less than half the eye's own size away
    }

    // The saved moves of one eye as one smooth field: move = a base move + a slope per axis (least squares over its points).
    // Another eye mesh has no point of its own; a single point's move jumps from vertex to vertex once a face slider moved
    // the eyes and bends the eyeball, this one can only shift / tilt / stretch it as a whole.
    struct Field
    {
        std::array<double, 3>                mid{}, low{}, high{};  // centre + box of the saved points
        std::array<std::array<double, 3>, 4> k{};                   // slopes for x, y, z, then the base move
        bool                                 set = false;

        // The move for a_at; outside the box (+ 1 unit) the slope stops growing. Zero further than 5 units from the box.
        Point At(const Point& a_at) const
        {
            Point out{};
            if (!set) {
                return out;
            }
            std::array<double, 3> v{};
            for (std::size_t i = 0; i < 3; ++i) {
                if (a_at[i] < low[i] - 5.0 || a_at[i] > high[i] + 5.0) {
                    return out;
                }
                v[i] = std::clamp<double>(a_at[i], low[i] - 1.0, high[i] + 1.0) - mid[i];
            }
            for (std::size_t m = 0; m < 3; ++m) {
                out[m] = static_cast<float>(v[0] * k[0][m] + v[1] * k[1][m] + v[2] * k[2][m] + k[3][m]);
            }
            return out;
        }
    };

    // The fields of the left (x < 0) and right eye. a_points / a_moves: same length.
    inline std::array<Field, 2> Fit(const std::vector<Point>& a_points, const std::vector<Point>& a_moves)
    {
        std::array<Field, 2> out{};
        for (std::size_t eye = 0; eye < 2; ++eye) {
            auto&       f = out[eye];
            std::size_t n = 0;
            for (const auto& p : a_points) {
                if ((p[0] < 0.0f ? 0u : 1u) != eye) {
                    continue;
                }
                for (std::size_t i = 0; i < 3; ++i) {
                    f.mid[i] += p[i];
                    f.low[i] = n ? std::min<double>(f.low[i], p[i]) : p[i];
                    f.high[i] = n ? std::max<double>(f.high[i], p[i]) : p[i];
                }
                ++n;
            }
            if (!n) {
                continue;
            }
            for (auto& m : f.mid) {
                m /= static_cast<double>(n);
            }
            std::array<std::array<double, 7>, 4> a{};  // normal equations: 4 unknowns, 3 right sides
            for (std::size_t p = 0; p < a_points.size() && p < a_moves.size(); ++p) {
                if ((a_points[p][0] < 0.0f ? 0u : 1u) != eye) {
                    continue;
                }
                const std::array<double, 4> v{ a_points[p][0] - f.mid[0], a_points[p][1] - f.mid[1], a_points[p][2] - f.mid[2], 1.0 };
                for (std::size_t i = 0; i < 4; ++i) {
                    for (std::size_t j = 0; j < 4; ++j) {
                        a[i][j] += v[i] * v[j];
                    }
                    for (std::size_t m = 0; m < 3; ++m) {
                        a[i][4 + m] += v[i] * a_moves[p][m];
                    }
                }
            }
            for (std::size_t i = 0; i < 3; ++i) {
                a[i][i] += 0.01 * static_cast<double>(n);  // a flat / tiny eye: no wild slopes, always solvable
            }
            for (std::size_t c = 0; c < 4; ++c) {
                std::size_t best = c;
                for (std::size_t i = c + 1; i < 4; ++i) {
                    if (std::abs(a[i][c]) > std::abs(a[best][c])) {
                        best = i;
                    }
                }
                std::swap(a[c], a[best]);
                for (std::size_t i = 0; i < 4; ++i) {
                    if (i == c) {
                        continue;
                    }
                    const double by = a[i][c] / a[c][c];
                    for (std::size_t j = c; j < 7; ++j) {
                        a[i][j] -= by * a[c][j];
                    }
                }
            }
            for (std::size_t i = 0; i < 4; ++i) {
                for (std::size_t m = 0; m < 3; ++m) {
                    f.k[i][m] = a[i][4 + m] / a[i][i];
                }
            }
            f.set = true;
        }
        // only one eye was measured: the other one is left as it is
        return out;
    }
}
