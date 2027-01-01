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
#include <cstdint>

namespace dds {

struct Steer {
    int oclass;
    std::array<std::uint32_t, 2> goals;  // Places in its data it walks to, 0 for none.
};

inline constexpr Steer kSteers[] = {
    // Swamp Beast (mutant_swamp_beast_update): its home, to which it walks with nobody in sight, and where it runs as it
    // chases. Its update sets the second to Ratchet's place after it has moved, so what is put there counts at its next.
    {2466, {0x200, 0x2E0}},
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

}  // namespace dds
