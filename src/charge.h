// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Overpaid Bodyguard's own move: it rears back and blinks, then charges where Ratchet was. When it
// starts, how it leans and how far it has run. No game memory here, so it can be tested alone.

#pragma once

#include <algorithm>
#include <cmath>

namespace dds {

class Charge {
public:
    enum class Phase { Ready, Rear, Run, Recover };

    static constexpr double kFirst = 2.5;     // Seconds from coming to the first one at the earliest,
    static constexpr double kAgain = 6.0;     // and from the end of one to the next.
    static constexpr double kLookAgain = 0.5; // When the way was not clear.
    static constexpr double kRear = 0.9;      // The warning,
    static constexpr double kLock = 0.2;      // over the last of which it no longer turns after him.
    static constexpr double kRecover = 0.7;
    static constexpr double kNear = 6.0;      // Ratchet is this far off at least,
    static constexpr double kFar = 16.0;      // and at most.
    static constexpr double kPast = 4.0;      // It runs this far past where he was,
    static constexpr double kSpeed = 16.0;    // in units a second,
    static constexpr double kGather = 0.15;   // once up to speed.
    static constexpr double kBack = 0.5;      // Leans, in radians: back,
    static constexpr double kDown = 0.3;      // and into the run.
    static constexpr double kBlink = 0.3;     // From one blink to the next.

    // What to do this tick.
    enum class Do { Nothing, AskWay, Aim, Hold, Launch, Move, Stop };

    Phase phase() const { return m_phase; }
    bool busy() const { return m_phase != Phase::Ready; }
    double run() const { return m_run; }
    bool struck() const { return m_struck; }
    void strike() { m_struck = true; }

    // Once a tick. `away`: how far Ratchet is. AskWay is answered with start() or wait(), and Launch with
    // launch(), in the same tick.
    Do step(double seconds, double away) {
        m_time += seconds;

        switch (m_phase) {
        case Phase::Ready:
            m_wait -= seconds;
            return m_wait <= 0.0 && away >= kNear && away <= kFar ? Do::AskWay : Do::Nothing;
        case Phase::Rear:
            return m_time >= kRear ? Do::Launch : m_time < kRear - kLock ? Do::Aim : Do::Hold;
        case Phase::Run:
            m_run = std::min(m_length, m_run + kSpeed * seconds * std::min(1.0, m_time / kGather));

            if (m_run >= m_length) {
                enter(Phase::Recover);
                return Do::Stop;
            }

            return Do::Move;
        case Phase::Recover:
            if (m_time >= kRecover) {
                end();
                return Do::Nothing;
            }

            return Do::Hold;
        }

        return Do::Nothing;
    }

    void wait() { m_wait = kLookAgain; }
    void start() { enter(Phase::Rear); }

    // Off it goes, for `length` at most.
    void launch(double length) {
        m_length = length;
        m_run = 0.0;
        m_struck = false;
        enter(Phase::Run);
    }

    // Done, or knocked out of it.
    void end() {
        enter(Phase::Ready);
        m_wait = kAgain;
    }

    // How it leans, in the game's radians: below 0 is back.
    double lean() const {
        switch (m_phase) {
        case Phase::Ready: return 0.0;
        case Phase::Rear: return -kBack * smooth(m_time / (kRear * 0.6));
        case Phase::Run: return -kBack + (kBack + kDown) * smooth(m_time / kGather);
        case Phase::Recover: return kDown * (1.0 - smooth(m_time / kRecover));
        }

        return 0.0;
    }

    // White, by turns, while it rears back.
    bool lit() const { return m_phase == Phase::Rear && std::fmod(m_time, kBlink) < kBlink / 2.0; }

private:
    void enter(Phase phase) {
        m_phase = phase;
        m_time = 0.0;
    }

    static double smooth(double x) {
        const double t = std::clamp(x, 0.0, 1.0);
        return t * t * (3.0 - 2.0 * t);
    }

    Phase m_phase = Phase::Ready;
    double m_time = 0.0;
    double m_wait = kFirst;
    double m_length = 0.0;
    double m_run = 0.0;
    bool m_struck = false;
};

// The kinds that can charge, by reading rac2-decomp's update of each: in which of its behaviors it is on
// its feet, and where its data has the speeds (f32) at which it turns itself back level.
struct Charger {
    int oclass;
    int walks;
    int bites;
    unsigned levels[2];
};

inline constexpr Charger kChargers[] = {
    {2466, 3, 4, {0x354, 0x358}},  // Swamp Beast
};

inline const Charger* charger(int oclass) {
    for (const Charger& one : kChargers) {
        if (one.oclass == oclass) {
            return &one;
        }
    }

    return nullptr;
}

}  // namespace dds
