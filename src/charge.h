// SPDX-License-Identifier: GPL-3.0-or-later
//
// The special enemies' own moves. The Overpaid Bodyguard rears back and blinks, then charges where Ratchet
// was. The Caffeinated Intern hops in from side to side, jitters on the spot, blinks and darts at him.
// The Runaway Vendor runs from him, and stops for breath.
// When one starts, how it leans and how far it has run. No game memory here, so it can be tested alone.

#pragma once

#include <algorithm>
#include <cmath>

namespace dds {

// Seconds, units and radians.
struct Move {
    const char* name;  // In the log.
    double first;      // From coming to the first one at the earliest,
    double again;      // and from the end of one to the next.
    double near;       // Ratchet is this far off at least,
    double far;        // and at most.
    int hops;          // From side to side first,
    double rest;       // then jittering on the spot: the time to hit it.
    double rear;       // The warning, blinking,
    double lock;       // over the last of which it no longer turns after him.
    double past;       // It runs this far past where he was,
    double speed;      // in units a second,
    double gather;     // once up to speed,
    double reach;      // and hits him this near.
    double recover;
    double back;       // Leans: back,
    double down;       // and into the run.
    bool flees = false;  // It runs from him: no warning, and it hits nobody.
};

inline constexpr Move kCharge{"charge", 1.0, 2.5, 4.0, 16.0, 0, 0.0, 0.75, 0.2, 4.0, 22.0, 0.1, 2.0, 0.5, 0.5, 0.3};
inline constexpr Move kDash{"dash", 1.0, 2.5, 4.0, 16.0, 3, 0.7, 0.5, 0.12, 3.0, 24.0, 0.05, 1.6, 0.5, 0.25, 0.35};

// Short runs with a longer stop after each, so that he catches it on foot.
inline constexpr Move kFlee{"flee", 1.0, 1.5, 0.0, 10.0, 0, 0.0, 0.25, 0.25, 0.0, 13.0, 0.15, 0.0, 0.5, 0.0, 0.25, true};
inline constexpr int kFleeRun = 10;    // Units at most straight on,
inline constexpr float kFleeWay = 12.0f;  // or this many round corners, by the map,
inline constexpr int kFleeLeast = 5;   // and at least: with less room it is cornered, and stays.
// Straight away from him, or this far off it, to one side and the other: never back past him.
inline constexpr double kFleeTurns[] = {0.4, -0.4, 0.0, 0.9, -0.9, 1.4, -1.4};

inline constexpr double kLookAgain = 0.25;  // When the way was not clear.
inline constexpr double kBlink = 0.3;      // From one blink to the next.
inline constexpr int kHop = 4;             // Units in one hop,
inline constexpr double kHopSpeed = 20.0;
inline constexpr double kHopTurn = 0.96;   // this far off the way to him,
inline constexpr double kHopGap = 0.12;    // and the time between two.
inline constexpr double kHopClose = 4.0;   // No more of them this near him.
inline constexpr double kJitter = 0.25;    // How far it turns as it jitters,
inline constexpr double kJitters = 9.0;    // and how often a second.

class Charge {
public:
    enum class Phase { Ready, Gap, Hop, Rest, Rear, Run, Recover };

    // What to do this tick.
    enum class Do { Nothing, AskWay, Aim, Hold, Launch, Move, Land, Stop };

    Charge() : Charge(kCharge) {}
    explicit Charge(const Move& move) : m_move(&move), m_wait(move.first) {}

    const Move& move() const { return *m_move; }
    Phase phase() const { return m_phase; }
    bool busy() const { return m_phase != Phase::Ready; }
    bool hopping() const { return m_phase == Phase::Gap || m_phase == Phase::Hop; }
    int hops() const { return m_hops; }
    double run() const { return m_run; }
    bool struck() const { return m_struck; }
    void strike() { m_struck = true; }

    // Once a tick. `away`: how far Ratchet is. AskWay is answered with start() or wait(), and Launch with
    // launch(), in the same tick. Land is the end of a hop, Stop that of the run.
    Do step(double seconds, double away) {
        m_time += seconds;

        switch (m_phase) {
        case Phase::Ready:
            m_wait -= seconds;
            return m_wait <= 0.0 && away >= m_move->near && away <= m_move->far ? Do::AskWay : Do::Nothing;
        case Phase::Gap:
            if (m_hops >= m_move->hops || away < kHopClose) {
                enter(Phase::Rest);
                return Do::Aim;
            }

            return m_time >= kHopGap ? Do::Launch : Do::Aim;
        case Phase::Hop:
            if (ran(seconds, kHopSpeed)) {
                ++m_hops;
                enter(Phase::Gap);
                return Do::Land;
            }

            return Do::Move;
        case Phase::Rest:
            if (m_time >= m_move->rest) {
                enter(Phase::Rear);
            }

            return Do::Aim;
        case Phase::Rear:
            return m_time >= m_move->rear                  ? Do::Launch
                   : m_time < m_move->rear - m_move->lock ? Do::Aim
                                                          : Do::Hold;
        case Phase::Run:
            if (ran(seconds, m_move->speed)) {
                enter(Phase::Recover);
                return Do::Stop;
            }

            return Do::Move;
        case Phase::Recover:
            if (m_time >= m_move->recover) {
                end();
                return Do::Nothing;
            }

            return Do::Hold;
        }

        return Do::Nothing;
    }

    void wait() { m_wait = kLookAgain; }

    // A tick thrown by a hit: nothing starts, but the time to the next one runs on.
    void thrown(double seconds) { m_wait = busy() ? m_wait : m_wait - seconds; }

    void start() {
        m_hops = 0;
        m_struck = false;
        enter(m_move->hops > 0 ? Phase::Gap : Phase::Rear);
    }

    // Off it goes, for `length` at most: a hop, or the run.
    void launch(double length) {
        m_length = length;
        m_run = 0.0;
        enter(m_phase == Phase::Gap ? Phase::Hop : Phase::Run);
    }

    // Done, or knocked out of it.
    void end() {
        enter(Phase::Ready);
        m_wait = m_move->again;
    }

    // How it leans, in the game's radians: below 0 is back.
    double lean() const {
        const double back = m_move->back;
        const double down = m_move->down;

        switch (m_phase) {
        case Phase::Rear: return -back * smooth(m_time / (m_move->rear * 0.6));
        case Phase::Run: return -back + (back + down) * smooth(m_time / m_move->gather);
        case Phase::Recover: return down * (1.0 - smooth(m_time / m_move->recover));
        default: return 0.0;
        }
    }

    // How far it is turned from where it looks.
    double jitter() const {
        return m_phase == Phase::Rest ? kJitter * std::sin(m_time * kJitters * 6.283185307) : 0.0;
    }

    // White, by turns, while it rears back.
    bool lit() const { return !m_move->flees && m_phase == Phase::Rear && std::fmod(m_time, kBlink) < kBlink / 2.0; }

private:
    void enter(Phase phase) {
        m_phase = phase;
        m_time = 0.0;
    }

    // One more tick of the way; true at its end.
    bool ran(double seconds, double speed) {
        m_run = std::min(m_length, m_run + speed * seconds * std::min(1.0, m_time / m_move->gather));
        return m_run >= m_length;
    }

    static double smooth(double x) {
        const double t = std::clamp(x, 0.0, 1.0);
        return t * t * (3.0 - 2.0 * t);
    }

    const Move* m_move;
    Phase m_phase = Phase::Ready;
    double m_time = 0.0;
    double m_wait;
    double m_length = 0.0;
    double m_run = 0.0;
    int m_hops = 0;
    bool m_struck = false;
};

// The kinds of enemy that can make one, by reading rac2-decomp's update of each.
struct Charger {
    int oclass;
    unsigned levels[2];  // Where its data has the speeds (f32) at which it turns itself back level, 0 for none:
                         // then the mod puts it level again.
    int runs;            // It is kept in this state for the move, to be seen running, -1 for its own;
    int after;           // and goes on with this one.
    float grows;         // Its code keeps it this many times its class's size, 0 when it leaves its size alone.
};

inline constexpr Charger kChargers[] = {
    {2466, {0x354, 0x358}, -1, -1, 0.0f},  // Swamp Beast
    {2501, {0, 0}, 6, 10, 0.0f},           // Brute: as it walks back to its place; then aims.
    {2502, {0x460, 0x464}, -1, -1, 1.7f},  // Spitting Dune Crawler
    {2638, {0, 0}, -1, -1, 0.0f},          // Chickenbot
    {4587, {0, 0}, -1, -1, 0.0f},          // and v2.0
};

inline const Charger* charger(int oclass) {
    for (const Charger& one : kChargers) {
        if (one.oclass == oclass) {
            return &one;
        }
    }

    return nullptr;
}

// Whether one doing this may start a move, and whether it may go on with it: not when it is thrown by a hit
// (none throws it once it has started, but one that kills it), dying, on its way in or under the ground.
struct Stance {
    bool starts = false;
    bool goes = false;
};

inline Stance stance(int oclass, int state, int behavior) {
    switch (oclass) {
        case 2466:
            return {behavior == 3, behavior == 3 || behavior == 4};  // Walks; bites.
        case 2501: {
            // Turns, aims, shoots, pauses, steps aside, loads; not as it hits him.
            const bool fights = behavior == 2 && state != 0 && state < 16;
            return {fights && state >= 9 && state != 14, fights};
        }
        case 2502:
            // Circles him or runs in; also as it spits and wanders. It runs in for a moment only.
            return {state == 7 || (state == 8 && behavior == 0), state >= 6 && state <= 8};
        case 2638:
        case 4587:
            return {behavior == 2 && state == 9, behavior == 2 && state >= 8 && state <= 10};  // Chases; hits.
        default:
            return {};
    }
}

}  // namespace dds
