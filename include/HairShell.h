#pragma once

// HairShell - a hair made for a normal head, for a head of another size: how far the skin is from the middle of the skull in every
// direction, on both heads. Each point of the hair keeps its direction and its distance to the skin. Hair hanging below the jaw keeps its
// own shape. Everything in the head bone's space. No game code: checked by tests\Tests.cpp and Tools\hair_fit.

#include "BorrowFace.h"

#include <numeric>

namespace HairShell
{
    using BorrowFace::Point;
    using BorrowFace::Points;
    using BorrowFace::Triangle;

    constexpr std::size_t kRound = 72;  // steps around the head
    constexpr std::size_t kHigh = 36;   // steps from straight down to straight up
    using Grid = std::array<float, kRound * kHigh>;

    // The value of a_grid in a direction (a unit vector), between its steps.
    inline float At(const Grid& a_grid, const Point& a_way)
    {
        constexpr float kPi = 3.14159265f;
        const float     high = (std::asin(std::clamp(a_way[2], -1.0f, 1.0f)) / kPi + 0.5f) * kHigh - 0.5f;
        float           round = std::atan2(a_way[1], a_way[0]) / (2.0f * kPi);
        round = (round < 0.0f ? round + 1.0f : round) * kRound - 0.5f;
        const int   h = static_cast<int>(std::floor(high)), r = static_cast<int>(std::floor(round));
        const float fh = high - static_cast<float>(h), fr = round - static_cast<float>(r);
        const auto  get = [&](int a_h, int a_r) {
            return a_grid[static_cast<std::size_t>(std::clamp(a_h, 0, static_cast<int>(kHigh) - 1)) * kRound + static_cast<std::size_t>((a_r + static_cast<int>(kRound)) % static_cast<int>(kRound))];
        };
        return (get(h, r) * (1 - fr) + get(h, r + 1) * fr) * (1 - fh) + (get(h + 1, r) * (1 - fr) + get(h + 1, r + 1) * fr) * fh;
    }

    // Each step = a_fn(the 9 steps around it).
    template <class Fn>
    Grid Around(const Grid& a_grid, Fn&& a_fn)
    {
        Grid out;
        for (int h = 0; h < static_cast<int>(kHigh); ++h) {
            for (int r = 0; r < static_cast<int>(kRound); ++r) {
                std::array<float, 9> near9;
                std::size_t          n = 0;
                for (int dh = -1; dh <= 1; ++dh) {
                    for (int dr = -1; dr <= 1; ++dr) {
                        near9[n++] = a_grid[static_cast<std::size_t>(std::clamp(h + dh, 0, static_cast<int>(kHigh) - 1)) * kRound +
                                            static_cast<std::size_t>((r + dr + static_cast<int>(kRound)) % static_cast<int>(kRound))];
                    }
                }
                const std::size_t at = static_cast<std::size_t>(h) * kRound + static_cast<std::size_t>(r);
                out[at] = a_fn(a_grid[at], near9);
            }
        }
        return out;
    }

    struct Skull
    {
        Point middle{};
        Grid  skin{};  // distance from the middle
    };

    // a_eyes: the height of the eyes. None: not a head.
    inline std::optional<Skull> SkullOf(const Points& a_points, const std::vector<Triangle>& a_triangles, float a_eyes)
    {
        float front = -FLT_MAX, back = FLT_MAX;
        for (const auto& p : a_points) {
            if (p[2] > a_eyes) {
                front = std::max(front, p[1]);
                back = std::min(back, p[1]);
            }
        }
        if (!(front - back > 4.0f) || front - back > 100.0f) {
            return std::nullopt;
        }
        Skull           out;
        constexpr float kPi = 3.14159265f;
        constexpr int   kSplit = 6;  // each triangle is looked at in this many steps a side
        out.middle = { 0.0f, (front + back) * 0.5f, a_eyes };
        for (const auto& t : a_triangles) {
            if (t[0] >= a_points.size() || t[1] >= a_points.size() || t[2] >= a_points.size()) {
                continue;
            }
            const auto &a = a_points[t[0]], &b = a_points[t[1]], &c = a_points[t[2]];
            for (int i = 0; i <= kSplit; ++i) {
                for (int j = 0; i + j <= kSplit; ++j) {
                    const float u = static_cast<float>(i) / kSplit, v = static_cast<float>(j) / kSplit;
                    Point       p;
                    for (int k = 0; k < 3; ++k) {
                        p[k] = a[k] * (1 - u - v) + b[k] * u + c[k] * v - out.middle[k];
                    }
                    const float away = std::sqrt(BorrowFace::Square(p));
                    if (away < 0.01f || !std::isfinite(away)) {
                        continue;
                    }
                    const auto h = std::min(kHigh - 1, static_cast<std::size_t>((std::asin(std::clamp(p[2] / away, -1.0f, 1.0f)) / kPi + 0.5f) * kHigh));
                    float      r = std::atan2(p[1], p[0]) / (2.0f * kPi);
                    r = r < 0.0f ? r + 1.0f : r;
                    auto& skin = out.skin[h * kRound + std::min(kRound - 1, static_cast<std::size_t>(r * kRound))];
                    skin = std::max(skin, away);
                }
            }
        }
        for (int time = 0; time < 12; ++time) {  // steps no triangle was seen in
            out.skin = Around(out.skin, [](float a_own, const auto& a_near) { return a_own > 0.0f ? a_own : *std::max_element(a_near.begin(), a_near.end()); });
        }
        for (int time = 0; time < 2; ++time) {
            out.skin = Around(out.skin, [](float, const auto& a_near) { return std::accumulate(a_near.begin(), a_near.end(), 0.0f) / 9.0f; });
        }
        if (std::any_of(out.skin.begin(), out.skin.end(), [](float a_v) { return !(a_v > 0.0f); })) {
            return std::nullopt;
        }
        return out;
    }

    // From the head a hair was made for to another one.
    struct Fit
    {
        Skull from;
        Point middle{};     // of the other head
        Grid  skin{};       // the other head's
        float apart = 0.0f;  // how far the two scalps are apart on average

        Point operator()(const Point& a_p) const
        {
            Point way;
            for (int i = 0; i < 3; ++i) {
                way[i] = a_p[i] - from.middle[i];
            }
            const float away = std::sqrt(BorrowFace::Square(way));
            const float low = way[2];
            if (away < 0.01f || !std::isfinite(away)) {
                return a_p;
            }
            for (auto& w : way) {
                w /= away;
            }
            const float was = At(from.skin, way), is = At(skin, way);
            const float now = away < was ? away * is / was : away - was + is;
            float       share = std::clamp((low + 9.0f) / 6.0f, 0.0f, 1.0f);  // 9 units under the eyes: nothing of it, 3: all
            share = share * share * (3.0f - 2.0f * share);
            Point out;
            for (int i = 0; i < 3; ++i) {
                out[i] = (middle[i] + way[i] * now) * share + a_p[i] * (1.0f - share);
            }
            return out;
        }
    };

    inline Fit Between(const Skull& a_from, const Skull& a_to)
    {
        Fit out;
        out.from = a_from;
        out.middle = a_to.middle;
        // How much bigger the scalp is (above the eyes); ears and the like don't count as skull
        std::vector<float> more;
        for (std::size_t at = kRound * (kHigh / 2 + 3); at < a_from.skin.size(); ++at) {
            more.push_back(a_to.skin[at] / a_from.skin[at]);
        }
        std::nth_element(more.begin(), more.begin() + static_cast<std::ptrdiff_t>(more.size() / 2), more.end());
        const float usual = more[more.size() / 2];
        for (std::size_t at = 0; at < out.skin.size(); ++at) {
            out.skin[at] = a_from.skin[at] * std::clamp(a_to.skin[at] / a_from.skin[at], usual * 0.8f, usual * 1.2f);
        }
        constexpr float kPi = 3.14159265f;
        double          sum = 0.0, all = 0.0;
        for (std::size_t h = kHigh / 2 + 3; h < kHigh; ++h) {
            const float up = ((static_cast<float>(h) + 0.5f) / kHigh - 0.5f) * kPi;
            for (std::size_t r = 0; r < kRound; ++r) {
                const float round = (static_cast<float>(r) + 0.5f) / kRound * 2.0f * kPi;
                const Point way{ std::cos(up) * std::cos(round), std::cos(up) * std::sin(round), std::sin(up) };
                Point       a, b;
                for (int i = 0; i < 3; ++i) {
                    a[i] = out.from.middle[i] + way[i] * out.from.skin[h * kRound + r];
                    b[i] = out.middle[i] + way[i] * out.skin[h * kRound + r];
                }
                sum += std::sqrt(BorrowFace::Apart(a, b)) * std::cos(up);
                all += std::cos(up);
            }
        }
        out.apart = static_cast<float>(sum / all);
        return out;
    }

    constexpr float kOtherSize = 1.0f;  // units apart: below it a normal hair sits fine as it is
}
