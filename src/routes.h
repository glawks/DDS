// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which enemies of a wave can be led round walls to Ratchet, and when one is. Their own code goes straight at
// him and stops at the first wall. The mod does not move them: it changes the place they walk to, in their own
// data, to the next corner of the way, and their own code takes them there with its own steps, speed and looks.
// No game memory here, so it can be tested alone.
//
// Where each keeps that place is from reading rac2-decomp's update functions.

#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace dds {

struct Steer {
    int oclass;
    std::array<std::uint32_t, 2> goals;  // Places in its data it walks to, 0 for none.
    int state = -1;                      // The state in which it walks there, -1 for its own,
    int behavior = -1;                   // with this behavior.
    int after = -1;                      // And the state it goes on in, -1 to stay.
    int seq = -1;                        // The animation for it, where that state starts none of its own.
    std::array<std::uint32_t, 3> holds{};  // s32s in its data: frames that must not run out meanwhile; 0 for none,
    std::uint32_t ends = 0;              // and the one of them that is ended with it.
};

inline constexpr int kHeldFrames = 30;

inline constexpr Steer kSteers[] = {
    // Swamp Beast (mutant_swamp_beast_update): its home, to which it walks with nobody in sight, and where it runs as it
    // chases. Its update sets the second to Ratchet's place after it has moved, so what is put there counts at its next.
    {2466, {0x200, 0x2E0}},
    // Brute (ranged_enemy_update_l02): walks back to its place, as in the charge; then aims.
    {2501, {0x340, 0}, 6, 2, 10},
    // Chickenbot (chickenbot_state_machine_update): its alert walk about, at the pace and in the animation of its chase;
    // then chases.
    {2638, {0x2F0, 0}, 5, 2, 9},
    // Crawler (UpdateTaboraChaseEnemyAI): circles him, from one point to the next. Its delay, its wandering, for which it
    // does not attack, and its alarm.
    {2502, {0x3F0, 0}, 7, 1, -1, 9, {0x440, 0x44C, 0x48C}, 0x44C},
};

inline const Steer* steer(int oclass) {
    for (const Steer& one : kSteers) {
        if (one.oclass == oclass) {
            return &one;
        }
    }

    return nullptr;
}

// Whether one doing this walks where it is led: not as it bites, is thrown by a hit, dies or comes up.
inline bool may_lead(int oclass, int state, int behavior) {
    switch (oclass) {
        case 2466:
            return behavior == 3 && state <= 2;
        case 2501:
            // On its feet and not hitting (14), coming by a path of its own (16 on) or hit.
            return (behavior == 1 || behavior == 2) && state >= 1 && state <= 15 && state != 14;
        case 2638:
            return (behavior == 1 || behavior == 2) && state >= 1 && state <= 9;
        case 2502:
            // Not as it digs itself in or spits.
            return (state == 6 && behavior < 2) || state == 7 || (state == 8 && behavior == 0);
        default:
            return false;
    }
}

inline constexpr double kNoNearer = 2.0;     // Seconds without coming nearer to him until it is led,
inline constexpr float kFights = 6.0f;       // unless it is this near him, where it fights.
inline constexpr float kLetGo = 10.0f;       // One that came no nearer is led up to here; one that had a wall in its way until that is past.
inline constexpr double kAskMost = 2.0;      // For a way at most this long,
inline constexpr double kLedStill = 4.0;     // and along it without getting on no longer than this.
inline constexpr double kOnItsOwn = 1.0;     // Then it goes by itself for so long,
inline constexpr double kGaveUp = 8.0;       // or this, when leading it came to nothing.

// One enemy: by itself, waiting for a way, or led.
class Follow {
public:
    enum class Phase { Own, Asks, Led };

    Phase phase() const { return m_phase; }
    bool led() const { return m_phase == Phase::Led; }
    bool wants() const { return m_phase != Phase::Own; }
    bool stuck() const { return m_still >= kNoNearer && m_last > kFights; }
    double time() const { return m_time; }

    // Once a tick while it may be led. `away`: how far he is.
    void step(double seconds, float away) {
        m_time += seconds;
        m_last = away;
        m_wait = m_wait > seconds ? m_wait - seconds : 0.0;

        // He runs, or it stands: either way it does not come.
        if (away < m_least - 0.5f) {
            m_least = away;
            m_still = 0.0;
        } else {
            m_still += seconds;
        }

        if (m_phase == Phase::Asks && m_time >= kAskMost) {
            end(kGaveUp);
        }
    }

    // By itself: whether to look at its line to him now.
    bool looks() const { return m_phase == Phase::Own && m_wait <= 0.0 && m_last > kFights; }

    void ask(bool wall) {
        m_wall = wall;
        enter(Phase::Asks);
    }

    // A way was found.
    void lead(float left) {
        m_left = left;
        m_gets = 0.0;
        enter(Phase::Led);
    }

    // Led on, with so much left of the way, and the line to him clear or not, `seconds` after the last time. False
    // when it goes by itself again: it is there, or got no farther.
    bool on(double seconds, float left, bool clear) {
        if (clear && (m_wall || m_last <= kLetGo)) {
            end(kOnItsOwn);
            return false;
        }

        if (left < m_left - 1.0f) {
            m_left = left;
            m_gets = 0.0;
            return true;
        }

        m_gets += seconds;

        if (m_gets >= kLedStill) {
            end(kGaveUp);
            return false;
        }

        return true;
    }

    void end(double wait) {
        m_gave_up = wait >= kGaveUp;
        m_wait = wait;
        m_still = 0.0;
        m_least = 1e9f;
        enter(Phase::Own);
    }

    bool gave_up() const { return m_gave_up; }

private:
    void enter(Phase phase) {
        m_phase = phase;
        m_time = 0.0;
    }

    Phase m_phase = Phase::Own;
    double m_time = 0.0;    // In this phase.
    double m_wait = 1.0;    // Until the next look.
    double m_still = 0.0;   // Since it last came nearer than
    float m_least = 1e9f;   // this.
    float m_last = 0.0f;
    float m_left = 0.0f;    // The least left of the way,
    double m_gets = 0.0;    // and for how long it has been that.
    bool m_wall = false;
    bool m_gave_up = false;
};

// ---- From the side ----

inline constexpr float kSideOff = 8.0f;      // This far to his side,
inline constexpr float kSideNear = 10.0f;    // for one between here
inline constexpr float kSideFar = 24.0f;     // and here,
inline constexpr float kSideKeep = 5.0f;     // that stays this far from him on the way, as one walks,
inline constexpr float kSideThere = 2.5f;    // until it is this near that place,
inline constexpr double kSideMost = 6.0;     // or for so long.
inline constexpr double kSideAgain = 4.0;    // One at a time, and so long from one to the next.
inline constexpr int kSideTier = 1;          // From this difficulty on: Harder.
inline constexpr float kSides[] = {1.4f, 1.1f, 1.7f};  // So far off the line from him to it.

// The square of the map to one side of Ratchet for an enemy to come from, -1 for none. `walks` is from his square;
// `side` 1 or -1 is tried first.
template <class Map, class Walks, class Point>
int side_cell(const Map& map, const Walks& walks, const Point& him, const Point& self, float side) {
    const float line = std::atan2(self.y - him.y, self.x - him.x);

    for (const float first : {side, -side}) {
        for (const float off : kSides) {
            const float turn = line + first * off;
            const int cell = map.cell_at(him.x + kSideOff * std::cos(turn), him.y + kSideOff * std::sin(turn));

            // In his sight, more or less: no long way round from him.
            if (cell >= 0 && map.open(cell) && walks.to(cell) <= 1.5f * kSideOff) {
                return cell;
            }
        }
    }

    return -1;
}

}  // namespace dds
