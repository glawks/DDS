// SPDX-License-Identifier: GPL-3.0-or-later
//
// A map of the floor round Ratchet: what can be walked to from where he stands, in squares of one unit.
// It spreads from his square to the next ones, so it stays on his storey, a few squares each tick. With it
// comes the way the Runaway Vendor flees. No game memory here, so it can be tested alone.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "ground.h"

namespace dds {

inline constexpr int kMapSide = 48;  // Squares along and across,
inline constexpr int kMapCells = kMapSide * kMapSide;
inline constexpr int kMapEachTick = 64;    // spread from this many a tick.
inline constexpr float kMapStep = 1.8f;    // The most from the floor of one to that of the next.
inline constexpr float kMapWide = 0.8f;    // Free this far round the middle of one,
inline constexpr float kMapHigh = 2.2f;    // and this high.
inline constexpr float kMapEye = 1.0f;     // Of the lines that look for walls between two.
inline constexpr float kMapFlat = 0.7f;    // The least a floor's normal points up.
inline constexpr int kMapDirections[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};

struct MapPoint {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// The map. Triangle has `corners`, `normal` and `type`, as OpenRAC's openrac_collision_triangle.
template <class Triangle>
class FloorMap {
public:
    bool done() const { return m_done; }
    int reached() const { return static_cast<int>(m_open.size()); }
    const MapPoint& middle() const { return m_middle; }

    // Starts anew round `at`, a place on the floor, with the triangles there: the first `level` of `count`
    // are the level's, the rest crates' and doors'. Keeps its memory from one to the next.
    void begin(const MapPoint& at, const Triangle* faces, int count, int level) {
        m_middle = at;
        m_left = std::floor(at.x) - kMapSide / 2;
        m_low = std::floor(at.y) - kMapSide / 2;
        m_faces.assign(faces, faces + count);
        m_level = level;
        m_seen.assign(static_cast<std::size_t>(count), 0);
        m_look = 0;
        m_cells.fill({});
        m_open.clear();
        m_open.reserve(kMapCells);
        m_next = 0;
        m_done = false;
        sort();
        // His own square counts even with no room in it, as by a wall.
        const int cell = cell_at(at.x, at.y);
        m_cells[static_cast<std::size_t>(cell)] = {at.z, 0, kOpen};
        float z = at.z;
        int type = 0;

        if (floor(cell, z, type)) {
            m_cells[static_cast<std::size_t>(cell)].z = z;
        }

        m_open.push_back(cell);
    }

    // Spreads from up to `most` squares. `allow(type)` says which ground may be walked on. True at the end.
    template <class Allow>
    bool step(int most, Allow allow) {
        for (; !m_done && most > 0; --most) {
            if (m_next >= m_open.size()) {
                m_done = true;
                break;
            }

            spread(m_open[m_next++], allow);
        }

        return m_done;
    }

    // -1 outside.
    int cell_at(float x, float y) const {
        const float across = std::floor(x - m_left);
        const float along = std::floor(y - m_low);
        return across >= 0 && along >= 0 && across < kMapSide && along < kMapSide
                   ? static_cast<int>(along) * kMapSide + static_cast<int>(across)
                   : -1;
    }

    bool open(int cell) const { return m_cells[static_cast<std::size_t>(cell)].what == kOpen; }

    // Whether one can go from the square straight to its neighbour in this direction.
    bool linked(int cell, int direction) const {
        return (m_cells[static_cast<std::size_t>(cell)].links >> direction & 1) != 0;
    }

    static int neighbour(int cell, int direction) {
        const int x = cell % kMapSide + kMapDirections[direction][0];
        const int y = cell / kMapSide + kMapDirections[direction][1];
        return x >= 0 && y >= 0 && x < kMapSide && y < kMapSide ? y * kMapSide + x : -1;
    }

    static bool border(int cell) {
        const int x = cell % kMapSide, y = cell / kMapSide;
        return x == 0 || y == 0 || x == kMapSide - 1 || y == kMapSide - 1;
    }

    MapPoint point(int cell) const {
        return {m_left + static_cast<float>(cell % kMapSide) + 0.5f,
                m_low + static_cast<float>(cell / kMapSide) + 0.5f, m_cells[static_cast<std::size_t>(cell)].z};
    }

    // The open square nearest to a place, at most two off and on its storey: one may stand where there is
    // no room in the middle. -1 for none. `may(point)`: whether that one is to be thought of.
    int nearest(const MapPoint& at) const { return nearest(at, [](const MapPoint&) { return true; }); }

    template <class May>
    int nearest(const MapPoint& at, May may) const {
        int best = -1;
        float least = 2.9f * 2.9f;

        for (int y = -2; y <= 2; ++y) {
            for (int x = -2; x <= 2; ++x) {
                const int cell = cell_at(at.x + static_cast<float>(x), at.y + static_cast<float>(y));

                if (cell < 0 || !open(cell)) {
                    continue;
                }

                const MapPoint there = point(cell);
                const float away = (there.x - at.x) * (there.x - at.x) + (there.y - at.y) * (there.y - at.y);

                if (away < least && std::fabs(there.z - at.z) <= 2.0f * kMapStep && may(there)) {
                    least = away;
                    best = cell;
                }
            }
        }

        return best;
    }

    // Whether the straight line between two squares keeps to squares that lead to each other.
    bool straight(int from, int to) const {
        const int dx = to % kMapSide - from % kMapSide, dy = to / kMapSide - from / kMapSide;
        const int steps = std::max(std::abs(dx), std::abs(dy));
        int cell = from;

        for (int i = 1; i <= steps; ++i) {
            const auto part = [&](int whole) {
                return static_cast<int>(std::lround(static_cast<double>(whole) * i / steps));
            };
            const int next = (from / kMapSide + part(dy)) * kMapSide + from % kMapSide + part(dx);
            int direction = 0;

            while (direction < 8 && neighbour(cell, direction) != next) {
                ++direction;
            }

            if (direction == 8 || !linked(cell, direction)) {
                return false;
            }

            cell = next;
        }

        return true;
    }

private:
    enum What : std::uint8_t { kUnknown, kOpen, kShut };

    struct Cell {
        float z = 0.0f;
        std::uint8_t links = 0;
        What what = kUnknown;
    };

    // Puts each triangle in the squares its bounds meet, so that a look at one square meets only a few.
    void sort() {
        m_starts.fill(0);
        const auto each = [&](const Triangle& face, auto&& use) {
            const auto& c = face.corners;
            const auto bound = [](float value) { return static_cast<int>(std::clamp(value, -1.0f, 1e4f)); };
            const int x0 = std::max(0, bound(std::floor(std::min({c[0][0], c[1][0], c[2][0]}) - m_left - 0.01f)));
            const int x1 = std::min(kMapSide - 1, bound(std::floor(std::max({c[0][0], c[1][0], c[2][0]}) - m_left + 0.01f)));
            const int y0 = std::max(0, bound(std::floor(std::min({c[0][1], c[1][1], c[2][1]}) - m_low - 0.01f)));
            const int y1 = std::min(kMapSide - 1, bound(std::floor(std::max({c[0][1], c[1][1], c[2][1]}) - m_low + 0.01f)));

            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    use(static_cast<std::size_t>(y * kMapSide + x));
                }
            }
        };

        for (const Triangle& face : m_faces) {
            each(face, [&](std::size_t cell) { ++m_starts[cell + 1]; });
        }

        for (std::size_t i = 1; i < m_starts.size(); ++i) {
            m_starts[i] += m_starts[i - 1];
        }

        m_sorted.resize(m_starts.back());
        auto put = m_starts;

        for (std::size_t i = 0; i < m_faces.size(); ++i) {
            each(m_faces[i], [&](std::size_t cell) { m_sorted[put[cell]++] = static_cast<std::uint32_t>(i); });
        }
    }

    // The floor in the middle of a square, within a step of `z`.
    bool floor(int cell, float& z, int& type) const {
        const MapPoint at = point(cell);
        const float from[3] = {at.x, at.y, z + kMapStep};
        const float to[3] = {at.x, at.y, z - kMapStep};
        const Triangle* first = nullptr;
        float least = 2.0f;

        for (std::uint32_t i = m_starts[static_cast<std::size_t>(cell)];
             i < m_starts[static_cast<std::size_t>(cell) + 1]; ++i) {
            if (m_sorted[i] >= static_cast<std::uint32_t>(m_level)) {
                continue;
            }

            const Triangle& face = m_faces[m_sorted[i]];
            const float t = meets(face.corners, from, to);

            if (t >= 0.0f && t < least) {
                least = t;
                first = &face;
            }
        }

        if (first == nullptr || std::fabs(first->normal[2]) < kMapFlat) {
            return false;
        }

        z = from[2] + least * (to[2] - from[2]);
        type = static_cast<int>(first->type & 0xFFu);
        return true;
    }

    // The triangles in and next to a square, each once, the level's first, in m_near. How many are the level's.
    int gather(int cell) {
        m_near.clear();
        m_late.clear();
        ++m_look;

        for (int y = std::max(0, cell / kMapSide - 1); y <= std::min(kMapSide - 1, cell / kMapSide + 1); ++y) {
            for (int x = std::max(0, cell % kMapSide - 1); x <= std::min(kMapSide - 1, cell % kMapSide + 1); ++x) {
                const auto at = static_cast<std::size_t>(y * kMapSide + x);

                for (std::uint32_t i = m_starts[at]; i < m_starts[at + 1]; ++i) {
                    const std::uint32_t face = m_sorted[i];

                    if (m_seen[face] != m_look) {
                        m_seen[face] = m_look;
                        (face < static_cast<std::uint32_t>(m_level) ? m_near : m_late).push_back(m_faces[face]);
                    }
                }
            }
        }

        const int level = static_cast<int>(m_near.size());
        m_near.insert(m_near.end(), m_late.begin(), m_late.end());
        return level;
    }

    template <class Allow>
    void spread(int cell, Allow& allow) {
        const MapPoint here = point(cell);

        for (int direction = 0; direction < 8; ++direction) {
            const int next = neighbour(cell, direction);

            if (next < 0 || linked(cell, direction) || m_cells[static_cast<std::size_t>(next)].what == kShut) {
                continue;
            }

            Cell& other = m_cells[static_cast<std::size_t>(next)];
            float z = here.z;
            int type = 0;
            bool fresh = false;

            if (other.what == kOpen) {
                z = other.z;

                if (std::fabs(z - here.z) > kMapStep) {
                    continue;
                }
            } else {
                // None at this height: perhaps it is reached from elsewhere.
                if (!floor(next, z, type)) {
                    continue;
                }

                if (!allow(type)) {
                    other.what = kShut;
                    continue;
                }

                const int level = gather(next);
                const MapPoint middle = point(next);
                const float at[3] = {middle.x, middle.y, z};

                if (!room_for(m_near.data(), static_cast<int>(m_near.size()), level, at, kMapWide, kMapHigh, kMapFlat)) {
                    other.what = kShut;
                    continue;
                }

                fresh = true;
            }

            const MapPoint there = point(next);
            const float a[3] = {here.x, here.y, here.z + kMapEye};
            const float b[3] = {there.x, there.y, z + kMapEye};

            if (wall(cell, next, a, b)) {
                continue;
            }

            if (fresh) {
                other = {z, 0, kOpen};
                m_open.push_back(next);
            }

            m_cells[static_cast<std::size_t>(cell)].links |= static_cast<std::uint8_t>(1 << direction);
            other.links |= static_cast<std::uint8_t>(1 << (direction + 4) % 8);
        }
    }

    // Between the middles of two squares side by side or corner to corner: what stands there is in one of
    // the four round that line.
    bool wall(int from, int to, const float a[3], const float b[3]) const {
        const int x[2] = {from % kMapSide, to % kMapSide}, y[2] = {from / kMapSide, to / kMapSide};

        for (int row = std::min(y[0], y[1]); row <= std::max(y[0], y[1]); ++row) {
            for (int column = std::min(x[0], x[1]); column <= std::max(x[0], x[1]); ++column) {
                const auto at = static_cast<std::size_t>(row * kMapSide + column);

                for (std::uint32_t i = m_starts[at]; i < m_starts[at + 1]; ++i) {
                    if (meets(m_faces[m_sorted[i]].corners, a, b) >= 0.0f) {
                        return true;
                    }
                }
            }
        }

        return false;
    }

    MapPoint m_middle;
    float m_left = 0.0f;
    float m_low = 0.0f;
    std::vector<Triangle> m_faces, m_near, m_late;
    int m_level = 0;
    std::vector<std::uint32_t> m_seen;
    std::uint32_t m_look = 0;
    std::array<std::uint32_t, kMapCells + 1> m_starts{};
    std::vector<std::uint32_t> m_sorted;
    std::array<Cell, kMapCells> m_cells{};
    std::vector<int> m_open;
    std::size_t m_next = 0;
    bool m_done = false;
};

// ---- Ways through it ----

inline constexpr float kNoWay = 1e9f;

// How far each square is to walk from one, and from which neighbour it is reached.
class Walks {
public:
    float to(int cell) const { return m_away[static_cast<std::size_t>(cell)]; }
    int before(int cell) const { return m_before[static_cast<std::size_t>(cell)]; }

    // `may(cell, away)`: whether to go into a square, reached after that much of a walk.
    template <class Map, class May>
    void from(const Map& map, int start, float most, May may) {
        m_away.fill(kNoWay);
        m_before.fill(-1);
        m_heap.clear();
        m_heap.reserve(kMapCells * 8);
        m_away[static_cast<std::size_t>(start)] = 0.0f;
        m_heap.push_back({0.0f, start});

        while (!m_heap.empty()) {
            std::pop_heap(m_heap.begin(), m_heap.end());
            const Step now = m_heap.back();
            m_heap.pop_back();

            if (now.away > to(now.cell)) {
                continue;
            }

            for (int direction = 0; direction < 8; ++direction) {
                if (!map.linked(now.cell, direction)) {
                    continue;
                }

                const int next = Map::neighbour(now.cell, direction);
                const float away = now.away + (direction % 2 == 0 ? 1.0f : 1.41421356f);

                if (away < to(next) && away <= most && may(next, away)) {
                    m_away[static_cast<std::size_t>(next)] = away;
                    m_before[static_cast<std::size_t>(next)] = now.cell;
                    m_heap.push_back({away, next});
                    std::push_heap(m_heap.begin(), m_heap.end());
                }
            }
        }
    }

private:
    struct Step {
        float away;
        int cell;
        bool operator<(const Step& other) const { return away > other.away; }
    };

    std::array<float, kMapCells> m_away{};
    std::array<int, kMapCells> m_before{};
    std::vector<Step> m_heap;
};

// On the way from a square back to where `walks` is from: the farthest square that one can go straight to, no
// more than `most` squares on.
template <class Map>
int next_corner(const Map& map, const Walks& walks, int cell, int most) {
    int best = cell;

    for (int next = walks.before(cell); next >= 0 && most > 0; next = walks.before(next), --most) {
        if (map.straight(cell, next)) {
            best = next;
        }
    }

    return best;
}

inline constexpr int kCornersMost = 6;
inline constexpr float kBeyond = 8.0f;      // A way on is looked for this far past the end of a flight,
inline constexpr int kBeyondEnough = 40;    // and this many squares are plenty.
inline constexpr float kWorthOfWayOut = 14.0f;  // What plenty is worth, in units farther from him.
inline constexpr int kEndsLooked = 32;      // At most this many ends are compared.

// Where a flight goes: the corners after its start, its end last.
struct Flight {
    std::array<MapPoint, kCornersMost> corners{};
    int count = 0;
};

class Flights {
public:
    enum class Way { Found, Cornered, OffMap };

    // The way for one at `self` to flee from Ratchet at `hero`, `least` to `most` units: only where it is
    // before him, far from him to walk to, and not into a dead end if there is anything better. `side`, 0 to
    // 1, picks which ends are looked at.
    template <class Map>
    Way choose(const Map& map, const MapPoint& self, const MapPoint& hero, float least, float most, float side,
                Flight& out) {
        out.count = 0;
        const int start = map.nearest(self);
        const int his = map.nearest(hero);

        if (start < 0 || his < 0) {
            return Way::OffMap;
        }

        m_his.from(map, his, kNoWay, [](int, float) { return true; });
        m_own.from(map, start, most, [&](int cell, float away) { return away < m_his.to(cell); });
        m_ends.clear();
        m_ends.reserve(kMapCells);

        for (int cell = 0; cell < kMapCells; ++cell) {
            if (m_own.to(cell) >= least && m_own.to(cell) < kNoWay) {
                m_ends.push_back(cell);
            }
        }

        if (m_ends.empty()) {
            return Way::Cornered;
        }

        const int looks = std::min(kEndsLooked, static_cast<int>(m_ends.size()));
        int end = -1;
        float best = -kNoWay;

        for (int i = 0; i < looks; ++i) {
            const float part = (static_cast<float>(i) + std::clamp(side, 0.0f, 0.99f)) / static_cast<float>(looks);
            const int cell = m_ends[static_cast<std::size_t>(part * static_cast<float>(m_ends.size()))];
            const float worth = m_his.to(cell)
                                + kWorthOfWayOut * static_cast<float>(beyond(map, cell)) / kBeyondEnough;

            if (worth > best) {
                best = worth;
                end = cell;
            }
        }

        corners(map, end, out);
        return Way::Found;
    }

private:
    // How many squares lie on from here, farther from him, up to plenty. Past the edge of the map there may
    // be anything: that counts as a way on.
    template <class Map>
    int beyond(const Map& map, int end) {
        ++m_mark;
        m_round.clear();
        m_round.reserve(kMapCells);
        m_round.push_back({end, 0});
        m_marks[static_cast<std::size_t>(end)] = m_mark;
        int count = 0;

        for (std::size_t i = 0; i < m_round.size() && count < kBeyondEnough; ++i) {
            const auto [cell, steps] = m_round[i];

            if (Map::border(cell)) {
                return kBeyondEnough;
            }

            if (steps >= static_cast<int>(kBeyond)) {
                continue;
            }

            for (int direction = 0; direction < 8; ++direction) {
                const int next = map.linked(cell, direction) ? Map::neighbour(cell, direction) : -1;

                if (next >= 0 && m_marks[static_cast<std::size_t>(next)] != m_mark
                    && m_his.to(next) > m_his.to(end)) {
                    m_marks[static_cast<std::size_t>(next)] = m_mark;
                    m_round.push_back({next, steps + 1});
                    ++count;
                }
            }
        }

        return std::min(count, kBeyondEnough);
    }

    // From square to square back to the start, then as few straight pieces as do.
    template <class Map>
    void corners(const Map& map, int end, Flight& out) {
        m_path.clear();
        m_path.reserve(kMapCells);

        for (int cell = end; cell >= 0; cell = m_own.before(cell)) {
            m_path.push_back(cell);
        }

        std::reverse(m_path.begin(), m_path.end());

        for (std::size_t at = 0; at + 1 < m_path.size() && out.count < kCornersMost;) {
            std::size_t next = m_path.size() - 1;

            while (next > at + 1 && !map.straight(m_path[at], m_path[next])) {
                --next;
            }

            out.corners[static_cast<std::size_t>(out.count++)] = map.point(m_path[next]);
            at = next;
        }
    }

    struct Round {
        int cell;
        int steps;
    };

    Walks m_his, m_own;
    std::vector<int> m_ends, m_path;
    std::vector<Round> m_round;
    std::array<std::uint32_t, kMapCells> m_marks{};
    std::uint32_t m_mark = 0;
};

}  // namespace dds
