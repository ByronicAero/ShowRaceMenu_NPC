#pragma once

// BorrowFace - face sliders for a head whose mod made none: each point moves like the points of a normal head at the same place of the
// face. The two heads differ in size and shape, so they are laid over each other first, by places both have: eyes, lips, nose, chin.
// Where the eyes and lips are tells the file a face talks with. No game code: checked by tests\Tests.cpp and Tools\borrow_preview.

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace BorrowFace
{
    using Point = std::array<float, 3>;  // x: left / right, y: front, z: up
    using Points = std::vector<Point>;

    // One movement of a head: how far each point goes.
    struct Move
    {
        std::string name;
        Points      steps;
    };

    struct Head
    {
        Points            points;
        std::vector<Move> talk;  // blinks, sounds
    };

    inline float Square(const Point& a_v) { return a_v[0] * a_v[0] + a_v[1] * a_v[1] + a_v[2] * a_v[2]; }

    inline float Apart(const Point& a_l, const Point& a_r) { return Square({ a_l[0] - a_r[0], a_l[1] - a_r[1], a_l[2] - a_r[2] }); }

    inline bool SameName(std::string_view a_l, std::string_view a_r)
    {
        return std::equal(a_l.begin(), a_l.end(), a_r.begin(), a_r.end(),
            [](char a_x, char a_y) { return std::tolower(static_cast<unsigned char>(a_x)) == std::tolower(static_cast<unsigned char>(a_y)); });
    }

    // The middle of what a_name moves on a_head. None: it has no such movement.
    inline std::optional<Point> MiddleOf(const Head& a_head, std::string_view a_name)
    {
        const auto move = std::find_if(a_head.talk.begin(), a_head.talk.end(), [&](const Move& a_m) { return SameName(a_m.name, a_name); });
        if (move == a_head.talk.end() || move->steps.size() != a_head.points.size()) {
            return std::nullopt;
        }
        double all = 0.0, x = 0.0, y = 0.0, z = 0.0;
        float  most = 0.0f;
        for (const auto& step : move->steps) {
            most = std::max(most, Square(step));
        }
        if (most < 0.0025f) {  // 0.05 units
            return std::nullopt;
        }
        for (std::size_t i = 0; i < move->steps.size(); ++i) {
            const double share = Square(move->steps[i]) > most * 0.1f ? Square(move->steps[i]) : 0.0;
            all += share;
            x += share * a_head.points[i][0];
            y += share * a_head.points[i][1];
            z += share * a_head.points[i][2];
        }
        return Point{ static_cast<float>(x / all), static_cast<float>(y / all), static_cast<float>(z / all) };
    }

    // Places of a face: left eye, right eye, lips, nose, chin. Empty: not found.
    inline std::vector<Point> Places(const Head& a_head)
    {
        const auto left = MiddleOf(a_head, "BlinkLeft");
        const auto right = MiddleOf(a_head, "BlinkRight");
        const auto lips = MiddleOf(a_head, "OohQ");
        if (!left || !right || !lips) {
            return {};
        }
        const float eyes = ((*left)[2] + (*right)[2]) * 0.5f;
        const float between = std::abs((*left)[0] - (*right)[0]);
        if (between < 0.5f || eyes - (*lips)[2] < 0.5f) {
            return {};
        }
        Point nose{ 0.0f, -FLT_MAX, 0.0f }, chin{};
        float lowest = -FLT_MAX;
        for (const auto& p : a_head.points) {
            if (std::abs(p[0] - (*lips)[0]) > between * 0.2f) {
                continue;
            }
            if (p[2] < eyes - (eyes - (*lips)[2]) * 0.2f && p[2] > (*lips)[2] + (eyes - (*lips)[2]) * 0.15f && p[1] > nose[1]) {
                nose = p;
            }
            const float down = p[1] * 0.6f - p[2] * 0.8f;
            if (p[2] < (*lips)[2] && p[2] > (*lips)[2] - (eyes - (*lips)[2]) && p[1] > (*lips)[1] - between && down > lowest) {
                lowest = down;
                chin = p;
            }
        }
        if (nose[1] == -FLT_MAX || lowest == -FLT_MAX) {
            return {};
        }
        nose[0] = chin[0] = (*lips)[0];
        return { *left, *right, *lips, nose, chin };
    }

    // Takes a place of one head to the same place of another.
    struct Over
    {
        Point              scale{ 1.0f, 1.0f, 1.0f }, shift{};
        std::vector<Point> at, rest;  // the known places and what scale + shift leave there

        Point operator()(const Point& a_p) const
        {
            Point out;
            for (int i = 0; i < 3; ++i) {
                out[i] = a_p[i] * scale[i] + shift[i];
            }
            float all = 0.0f;
            Point add{};
            for (std::size_t k = 0; k < at.size(); ++k) {
                const float share = 1.0f / (Apart(a_p, at[k]) + 1.0f);
                all += share;
                for (int i = 0; i < 3; ++i) {
                    add[i] += rest[k][i] * share;
                }
            }
            all += 0.05f;  // far away: nothing of it
            for (int i = 0; i < 3; ++i) {
                out[i] += add[i] / all;
            }
            return out;
        }
    };

    // From a_from's places to a_to's (Places of both). None: not two faces like that.
    inline std::optional<Over> Lay(const std::vector<Point>& a_from, const std::vector<Point>& a_to)
    {
        if (a_from.size() != 5 || a_to.size() != 5) {
            return std::nullopt;
        }
        Over        out;
        const float wide = std::abs(a_to[0][0] - a_to[1][0]) / std::abs(a_from[0][0] - a_from[1][0]);
        const float high = ((a_to[0][2] + a_to[1][2]) * 0.5f - a_to[4][2]) / ((a_from[0][2] + a_from[1][2]) * 0.5f - a_from[4][2]);
        if (!(wide > 0.2f && wide < 5.0f && high > 0.2f && high < 5.0f)) {
            return std::nullopt;
        }
        out.scale = { wide, std::sqrt(wide * high), high };
        for (int i = 0; i < 3; ++i) {
            for (int k = 0; k < 5; ++k) {
                out.shift[i] += (a_to[k][i] - a_from[k][i] * out.scale[i]) / 5.0f;
            }
        }
        for (int k = 0; k < 5; ++k) {
            Point rest;
            for (int i = 0; i < 3; ++i) {
                rest[i] = a_to[k][i] - (a_from[k][i] * out.scale[i] + out.shift[i]);
            }
            out.at.push_back(a_from[k]);
            out.rest.push_back(rest);
        }
        return out;
    }

    // For each point of the new part the points of the normal one it moves with, and how much of each.
    struct Ties
    {
        static constexpr std::size_t kNear = 6;

        std::vector<std::array<std::pair<std::uint32_t, float>, kNear>> nearest;
        Point                                                           scale{ 1.0f, 1.0f, 1.0f };  // the new head's size against the normal one's
        float                                                           mean = 0.0f;                // how far the parts are apart once laid over
    };

    inline Ties Tie(const Points& a_part, const Points& a_normal, const Over& a_over)
    {
        Ties out;
        out.nearest.resize(a_part.size());
        for (int i = 0; i < 3; ++i) {
            out.scale[i] = 1.0f / a_over.scale[i];
        }
        double sum = 0.0;
        for (std::size_t v = 0; v < a_part.size(); ++v) {
            const auto                                              place = a_over(a_part[v]);
            std::array<std::pair<float, std::uint32_t>, Ties::kNear> best;
            best.fill({ FLT_MAX, 0 });
            for (std::size_t k = 0; k < a_normal.size(); ++k) {
                // Depth counts less: a flat face's nose belongs to a nose that sticks out
                const float x = place[0] - a_normal[k][0], y = (place[1] - a_normal[k][1]) * 0.5f, z = place[2] - a_normal[k][2];
                if (const float apart = x * x + y * y + z * z; apart < best.back().first) {
                    best.back() = { apart, static_cast<std::uint32_t>(k) };
                    std::sort(best.begin(), best.end());
                }
            }
            sum += std::sqrt(best[0].first);
            float       all = 0.0f;
            const float reach = std::max(best.back().first, 0.01f) * 1.05f;  // the farthest one counts next to nothing: no edges
            for (std::size_t s = 0; s < best.size(); ++s) {
                const float share = best[s].first == FLT_MAX ? 0.0f : (reach - best[s].first) / (best[s].first + 0.02f);
                out.nearest[v][s] = { best[s].second, share };
                all += share;
            }
            for (auto& tie : out.nearest[v]) {
                tie.second = all > 0.0f ? tie.second / all : 0.0f;
            }
        }
        out.mean = a_part.empty() ? 0.0f : static_cast<float>(sum / static_cast<double>(a_part.size()));
        return out;
    }

    using Triangle = std::array<std::uint32_t, 3>;

    // Which points of a part are next to each other. Points at one place (the seams of its texture) are one.
    struct Skin
    {
        std::vector<std::uint32_t>              one;        // point -> its number among the different places
        std::vector<std::vector<std::uint32_t>> neighbours;  // by that number

        Skin(const Points& a_points, const std::vector<Triangle>& a_triangles)
        {
            std::map<std::array<int, 3>, std::uint32_t> places;
            for (const auto& p : a_points) {
                const std::array<int, 3> key{ static_cast<int>(std::lround(p[0] * 500.0f)), static_cast<int>(std::lround(p[1] * 500.0f)),
                    static_cast<int>(std::lround(p[2] * 500.0f)) };
                one.push_back(places.try_emplace(key, static_cast<std::uint32_t>(places.size())).first->second);
            }
            neighbours.resize(places.size());
            for (const auto& t : a_triangles) {
                for (int i = 0; i < 3; ++i) {
                    const auto a = t[i], b = t[(i + 1) % 3];
                    if (a < one.size() && b < one.size() && one[a] != one[b]) {
                        neighbours[one[a]].push_back(one[b]);
                        neighbours[one[b]].push_back(one[a]);
                    }
                }
            }
            for (auto& n : neighbours) {
                std::sort(n.begin(), n.end());
                n.erase(std::unique(n.begin(), n.end()), n.end());
            }
        }

        // A movement without creases: neighbours move alike.
        void Smooth(Points& a_steps, int a_times) const
        {
            Points           now(neighbours.size(), Point{});
            std::vector<int> count(neighbours.size(), 0);
            for (std::size_t v = 0; v < a_steps.size() && v < one.size(); ++v) {
                ++count[one[v]];
                for (int i = 0; i < 3; ++i) {
                    now[one[v]][i] += a_steps[v][i];
                }
            }
            for (std::size_t p = 0; p < now.size(); ++p) {
                for (auto& x : now[p]) {
                    x /= static_cast<float>(std::max(count[p], 1));
                }
            }
            for (int time = 0; time < a_times; ++time) {
                auto next = now;
                for (std::size_t p = 0; p < now.size(); ++p) {
                    if (neighbours[p].empty()) {
                        continue;
                    }
                    Point sum{};
                    for (const auto n : neighbours[p]) {
                        for (int i = 0; i < 3; ++i) {
                            sum[i] += now[n][i];
                        }
                    }
                    for (int i = 0; i < 3; ++i) {
                        next[p][i] = now[p][i] * 0.4f + sum[i] / static_cast<float>(neighbours[p].size()) * 0.6f;
                    }
                }
                now = std::move(next);
            }
            for (std::size_t v = 0; v < a_steps.size() && v < one.size(); ++v) {
                a_steps[v] = now[one[v]];
            }
        }
    };

    // a_steps, a movement of the normal part, for the new one.
    inline Points Carry(const Points& a_steps, const Ties& a_ties)
    {
        Points out(a_ties.nearest.size(), Point{});
        for (std::size_t v = 0; v < out.size(); ++v) {
            for (const auto& [k, share] : a_ties.nearest[v]) {
                if (k < a_steps.size()) {
                    for (int i = 0; i < 3; ++i) {
                        out[v][i] += a_steps[k][i] * share * a_ties.scale[i];
                    }
                }
            }
        }
        return out;
    }
}
