// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where Ratchet has walked in a level: points about two units apart, and which of them lead straight to each
// other. What he walked can be walked, so they reach past the map of the floor (floor_map.h). Only places
// and links, kept in a file between visits. A door, or another version of the level, may have shut a way since:
// each is looked at again just before it is used (tell). No game memory here, so it can be tested alone.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "floor_map.h"

namespace dds {

inline constexpr int kTrailMost = 2048;      // Points kept in a level,
inline constexpr int kTrailLinks = 6;        // and straight ways on from each.
inline constexpr float kTrailStep = 2.0f;    // From one point to the next,
inline constexpr float kTrailMerge = 1.5f;   // and no second one this near another,
inline constexpr float kTrailLevel = 1.8f;   // or this much over or under it.
inline constexpr float kTrailGap = 12.0f;    // Over a jump or the like: linked if it can be walked and is no longer.
inline constexpr float kTrailReach = 4.0f;   // His trail is his when it is this near him.
inline constexpr float kTrailTold = 0.75f;   // His place is on the floor when it is this near it.

// Ratchet's own states (hero_state.h in rac2-decomp) in which he is on his feet: stands, walks, crouches,
// swings or throws on the ground. In any other, and in one not known, no trail is kept.
inline bool on_foot(int state) {
    return (state >= 0x00 && state <= 0x04) || state == 0x13 || state == 0x15 || (state >= 0x1D && state <= 0x20)
           || state == 0x22 || state == 0x3C || state == 0x3D;
}

struct TrailPoint {
    MapPoint at;
    std::uint32_t used = 0;  // When he was last here, for which goes first; 0 for a free place.
    std::array<std::int16_t, kTrailLinks> links{-1, -1, -1, -1, -1, -1};
    std::array<std::uint8_t, kTrailLinks> fails{};  // On how many visits in a row each was found shut,
    std::uint8_t shut = 0;                          // and which of them were on this one: a bit for each.
};

inline constexpr int kTrailFails = 3;  // A way found shut on this many visits is forgotten.

class Trails {
public:
    enum class Step { None, Went, Broke };  // Nothing new; a point more or come to again; the same with no way from the last.

    int points() const { return m_count; }
    int links() const { return m_links; }
    int last() const { return m_last; }
    const TrailPoint& point(int i) const { return m_points[static_cast<std::size_t>(i)]; }
    int size() const { return static_cast<int>(m_points.size()); }  // Places, free ones too.

    void clear() {
        m_points.clear();
        m_points.reserve(kTrailMost);
        m_count = m_links = 0;
        m_last = -1;
        m_clock = 0;
        m_changed = false;
    }

    // Since it was last kept in a file, or read from one.
    bool changed() const { return m_changed; }
    void kept() { m_changed = false; }

    // The way between two linked points was looked at: shut, or clear. Shut, it is not gone by on this visit. One
    // that could not be seen, for the level loads in parts, is not told.
    void tell(int a, int b, bool shut) {
        for (const auto& [from, to] : {std::array{a, b}, std::array{b, a}}) {
            TrailPoint& one = m_points[static_cast<std::size_t>(from)];
            const auto at = std::find(one.links.begin(), one.links.end(), static_cast<std::int16_t>(to));

            if (at == one.links.end()) {
                return;
            }

            const auto which = static_cast<std::size_t>(at - one.links.begin());
            const auto bit = static_cast<std::uint8_t>(1u << which);

            if (!shut) {
                m_changed |= one.fails[which] != 0;
                one.fails[which] = 0;
                one.shut &= static_cast<std::uint8_t>(~bit);
            } else if ((one.shut & bit) == 0) {
                m_changed = true;
                one.shut |= bit;

                if (++one.fails[which] >= kTrailFails) {
                    unlink(from, to);
                    m_links -= from == a;
                }
            }
        }
    }

    // ---- In a file ----

    static constexpr std::uint16_t kFormat = 1;
    static constexpr std::size_t kHead = 16, kEach = 34;

    // `disc` and `level` say whose it is: another's is not read.
    std::vector<std::uint8_t> encode(int disc, int level) const {
        std::vector<std::uint8_t> out(kHead + kEach * m_points.size());
        std::uint8_t* to = out.data() + kHead;
        const auto put = [&](const auto& value) {
            std::memcpy(to, &value, sizeof value);
            to += sizeof value;
        };

        for (const TrailPoint& one : m_points) {
            put(one.at.x), put(one.at.y), put(one.at.z), put(one.used), put(one.links), put(one.fails);
        }

        const std::uint32_t sum = check(out.data() + kHead, out.size() - kHead);
        to = out.data();
        put(kMagic), put(kFormat), put(static_cast<std::uint8_t>(disc)), put(static_cast<std::uint8_t>(level));
        put(static_cast<std::uint32_t>(m_points.size())), put(sum);
        return out;
    }

    // False, and empty, for anything but a whole one of this disc and level.
    bool decode(const std::uint8_t* data, std::size_t bytes, int disc, int level) {
        clear();

        if (bytes < kHead) {
            return false;
        }

        const std::uint8_t* from = data;
        const auto get = [&](auto& value) {
            std::memcpy(&value, from, sizeof value);
            from += sizeof value;
        };
        std::uint32_t magic = 0, count = 0, sum = 0;
        std::uint16_t format = 0;
        std::uint8_t its_disc = 0, its_level = 0;
        get(magic), get(format), get(its_disc), get(its_level), get(count), get(sum);

        if (magic != kMagic || format != kFormat || its_disc != disc || its_level != level
            || count > static_cast<std::uint32_t>(kTrailMost) || bytes != kHead + kEach * count
            || sum != check(from, bytes - kHead)) {
            return false;
        }

        for (std::uint32_t i = 0; i < count; ++i) {
            TrailPoint one;
            get(one.at.x), get(one.at.y), get(one.at.z), get(one.used), get(one.links), get(one.fails);

            if (!(std::fabs(one.at.x) < 1e5f && std::fabs(one.at.y) < 1e5f && std::fabs(one.at.z) < 1e5f) || one.used == 0) {
                clear();
                return false;
            }

            m_clock = std::max(m_clock, one.used);
            m_points.push_back(one);
        }

        m_count = static_cast<int>(count);
        int ends = 0;

        for (int i = 0; i < size(); ++i) {
            for (std::int16_t& to : m_points[static_cast<std::size_t>(i)].links) {
                if (to < 0 || to >= size() || to == i || !linked(to, i)) {
                    to = -1;
                }

                ends += to >= 0;
            }
        }

        m_links = ends / 2;
        return true;
    }

    // What comes next does not lead on from the last point.
    void part() { m_last = -1; }

    // He stands on his feet on the floor here. `clear(from, to)`: whether one can walk straight between.
    template <class Clear>
    Step walk(const MapPoint& here, Clear clear) {
        if (m_last >= 0 && flat(point(m_last).at, here) < kTrailStep
            && std::fabs(point(m_last).at.z - here.z) < kTrailLevel) {
            return Step::None;
        }

        const int from = m_last;
        int to = nearest(here, kTrailMerge, kTrailLevel);

        if (to < 0) {
            to = add(here, from);
        }

        m_points[static_cast<std::size_t>(to)].used = ++m_clock;
        m_changed = true;
        m_last = to;

        if (from < 0 || from == to) {
            return Step::Went;
        }

        // He just went that way, so it is open.
        if (linked(from, to)) {
            tell(from, to, false);
            return Step::Went;
        }

        if (flat(point(from).at, point(to).at) > kTrailGap || !clear(point(from).at, point(to).at)
            || !link(from, to)) {
            return Step::Broke;
        }

        return Step::Went;
    }

    // The point nearest to a place, no farther than `reach`, and `up` over or under it; -1 for none.
    int nearest(const MapPoint& at, float reach, float up) const {
        int best = -1;
        float least = reach;

        for (int i = 0; i < size(); ++i) {
            const TrailPoint& one = point(i);

            if (one.used != 0 && std::fabs(one.at.z - at.z) <= up && flat(one.at, at) <= least) {
                least = flat(one.at, at);
                best = i;
            }
        }

        return best;
    }

    // The point for where he is: the last he came by, which leads on, or else the nearest.
    int under(const MapPoint& at) const {
        return m_last >= 0 && flat(point(m_last).at, at) <= kTrailReach && std::fabs(point(m_last).at.z - at.z) <= kTrailLevel
                   ? m_last
                   : nearest(at, kTrailReach, kTrailLevel);
    }

    bool linked(int a, int b) const {
        const auto& links = point(a).links;
        return std::find(links.begin(), links.end(), static_cast<std::int16_t>(b)) != links.end();
    }

    static float flat(const MapPoint& a, const MapPoint& b) { return std::hypot(a.x - b.x, a.y - b.y); }

private:
    static constexpr std::uint32_t kMagic = 0x54534444u;  // "DDST"

    // FNV-1a, for a file cut short or spoilt.
    static std::uint32_t check(const std::uint8_t* data, std::size_t bytes) {
        std::uint32_t sum = 2166136261u;

        for (std::size_t i = 0; i < bytes; ++i) {
            sum = (sum ^ data[i]) * 16777619u;
        }

        return sum;
    }

    // In a free place, or in that of the one he was at longest ago.
    int add(const MapPoint& at, int keep) {
        int to = size();

        if (to >= kTrailMost) {
            to = -1;

            for (int i = 0; i < size(); ++i) {
                if (i != keep && (to < 0 || point(i).used < point(to).used)) {
                    to = i;
                }
            }

            if (point(to).used != 0) {
                remove(to);
            }
        } else {
            m_points.emplace_back();
        }

        m_points[static_cast<std::size_t>(to)] = {};
        m_points[static_cast<std::size_t>(to)].at = at;
        ++m_count;
        return to;
    }

    void remove(int i) {
        for (const std::int16_t other : point(i).links) {
            if (other >= 0) {
                unlink(other, i);
                --m_links;
            }
        }

        m_points[static_cast<std::size_t>(i)] = {};
        --m_count;
    }

    void unlink(int from, int to) {
        auto& links = m_points[static_cast<std::size_t>(from)].links;
        std::replace(links.begin(), links.end(), static_cast<std::int16_t>(to), std::int16_t{-1});
    }

    // False when either has no room for one more.
    bool link(int a, int b) {
        auto& one = m_points[static_cast<std::size_t>(a)].links;
        auto& other = m_points[static_cast<std::size_t>(b)].links;
        const auto here = std::find(one.begin(), one.end(), std::int16_t{-1});
        const auto there = std::find(other.begin(), other.end(), std::int16_t{-1});

        if (here == one.end() || there == other.end()) {
            return false;
        }

        *here = static_cast<std::int16_t>(b);
        *there = static_cast<std::int16_t>(a);
        fresh(a, here - one.begin());
        fresh(b, there - other.begin());
        ++m_links;
        return true;
    }

    void fresh(int i, std::ptrdiff_t which) {
        TrailPoint& one = m_points[static_cast<std::size_t>(i)];
        one.fails[static_cast<std::size_t>(which)] = 0;
        one.shut &= static_cast<std::uint8_t>(~(1u << which));
    }

    bool m_changed = false;
    std::vector<TrailPoint> m_points;
    int m_count = 0;
    int m_links = 0;
    int m_last = -1;
    std::uint32_t m_clock = 0;
};

// How far each point is to walk from one, and which comes before it on the way there.
class TrailWalks {
public:
    float to(int i) const { return i < static_cast<int>(m_away.size()) ? m_away[static_cast<std::size_t>(i)] : kNoWay; }
    int before(int i) const { return m_before[static_cast<std::size_t>(i)]; }

    void from(const Trails& trails, int start, float most) {
        m_away.reserve(kTrailMost);
        m_before.reserve(kTrailMost);
        m_heap.reserve(kTrailMost * kTrailLinks);
        m_away.assign(static_cast<std::size_t>(trails.size()), kNoWay);
        m_before.assign(static_cast<std::size_t>(trails.size()), -1);
        m_heap.clear();
        m_away[static_cast<std::size_t>(start)] = 0.0f;
        m_heap.push_back({0.0f, start});

        while (!m_heap.empty()) {
            std::pop_heap(m_heap.begin(), m_heap.end());
            const Step now = m_heap.back();
            m_heap.pop_back();

            if (now.away > to(now.point)) {
                continue;
            }

            const TrailPoint& here = trails.point(now.point);

            for (std::size_t which = 0; which < here.links.size(); ++which) {
                const int next = here.links[which];

                if (next < 0 || (here.shut >> which & 1) != 0) {
                    continue;
                }

                const float away = now.away + Trails::flat(trails.point(now.point).at, trails.point(next).at);

                if (away < to(next) && away <= most) {
                    m_away[static_cast<std::size_t>(next)] = away;
                    m_before[static_cast<std::size_t>(next)] = now.point;
                    m_heap.push_back({away, next});
                    std::push_heap(m_heap.begin(), m_heap.end());
                }
            }
        }
    }

private:
    struct Step {
        float away;
        int point;
        bool operator<(const Step& other) const { return away > other.away; }
    };

    std::vector<float> m_away;
    std::vector<int> m_before;
    std::vector<Step> m_heap;
};

inline constexpr float kBackNear = 15.0f;    // One that comes up behind him starts this far back along his trail,
inline constexpr float kBackFar = 28.0f;     // to this far,
inline constexpr float kBackOff = 12.0f;     // and as the crow flies no nearer than this.
inline constexpr float kRoundFar = 35.0f;    // (one that finds its way round corners, to here)
inline constexpr float kBackTurn = 1.9f;     // Behind: this far off the way the camera looks, or more.
inline constexpr int kBackTier = 1;          // From this difficulty on: Harder.

// Whether a place is behind one at `from` who looks along `ahead` (radians).
inline bool behind(const MapPoint& from, float ahead, const MapPoint& at) {
    const float off = std::remainder(std::atan2(at.y - from.y, at.x - from.x) - ahead, 6.2831853f);
    return std::fabs(off) >= kBackTurn;
}

// A point of his trail behind him for an enemy to come from, -1 for none. `walks` is from where he is, `chance`,
// 0 to 1, picks which. `round`: one that finds its way round corners may come from any side, if he can't see it.
inline int behind_him(const Trails& trails, const TrailWalks& walks, const MapPoint& him, float ahead, float chance,
                      bool round = false) {
    const auto good = [&](int i) {
        return trails.point(i).used != 0 && walks.to(i) >= kBackNear && walks.to(i) <= (round ? kRoundFar : kBackFar)
               && Trails::flat(trails.point(i).at, him) >= kBackOff && (round || behind(him, ahead, trails.point(i).at));
    };
    int count = 0;

    for (int i = 0; i < trails.size(); ++i) {
        count += good(i);
    }

    int left = static_cast<int>(std::clamp(chance, 0.0f, 0.999f) * static_cast<float>(count));

    for (int i = 0; i < trails.size(); ++i) {
        if (good(i) && left-- == 0) {
            return i;
        }
    }

    return -1;
}

}  // namespace dds
